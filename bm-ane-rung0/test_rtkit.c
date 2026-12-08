/* Host test for the rung-5 RTKit exchange: (a) the bus-free state
 * machine against a scripted HELLO->EPMAP->STARTEP->AP_PWR sequence,
 * asserting the exact reply words ane_h18_rtkit_step sends; (b) the
 * mailbox driver over a fake postoffice bus that models RX occupancy,
 * pop-on-last-word-read, and TX free slots.
 * Build: make test_rtkit. */
#include <stdio.h>
#include <string.h>
#include "bus.h"
#include "po.h"
#include "rtkit.h"

static int fails;

#define CHECK(cond, ...) do { \
		if (!(cond)) { printf("FAIL: " __VA_ARGS__); fails++; } \
	} while (0)

#define MSG(type, low)	(((u64)(type) << RTK_TYPE_SHIFT) | (low))

/* ---- part a: the state machine alone -------------------------------- */

static void state_machine(void)
{
	struct bmn_rtk st;

	bmn_rtk_init(&st);
	/* Foreign source endpoint: logged, never answered. */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_HELLO, (15 << 16) | 10), 1) == 0 &&
	      st.txq_n == 0, "foreign-ep HELLO got a reply\n");
	/* HELLO range excluding version 12: no reply. */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_HELLO, (15 << 16) | 13), 0) == 0,
	      "HELLO min 13 got a reply\n");
	/* HELLO covering 12 -> HELLO_REPLY, version in bits 31:16 and 15:0. */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_HELLO, (15 << 16) | 10), 0) == 1 &&
	      st.txq[0] == MSG(RTK_HELLO_REPLY, (12 << 16) | 12) && st.hello,
	      "HELLO_REPLY wrong: %#llx\n", (unsigned long long)st.txq[0]);
	/* EPMAP base 0, last=0, bitmap eps {1,2,3,4,8,10,31}: ack with MORE
	 * (bit 0), no STARTEP until the last map. */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_EPMAP, 0x80000516u), 0) == 1 &&
	      st.txq[1] == (MSG(RTK_EPMAP, 0) | 1) && st.txq_n == 2,
	      "EPMAP non-last ack wrong\n");
	CHECK(st.eps[0] == 0x80000516u, "eps[0] = %#x\n", st.eps[0]);
	/* EPMAP base 1 last=1, bitmap eps {32,33}: ack echoes base+last,
	 * then STARTEP for each discovered system ep — base-0's bitmap
	 * 0x80000516 gives {1,2,4,8,0xa} (ep 31 is not a system ep). */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_EPMAP, (1ULL << 32) | (1ULL << 51) | 3),
			  0) == 6,
	      "EPMAP last produced %u replies, want 6\n", st.txq_n - 2);
	CHECK(st.txq[2] == MSG(RTK_EPMAP, (1ULL << 32) | (1ULL << 51)),
	      "EPMAP last ack wrong: %#llx\n", (unsigned long long)st.txq[2]);
	for (int i = 0; i < 5; i++) {
		static const unsigned int want[5] = { 1, 2, 4, 8, 0xa };
		CHECK(st.txq[3 + i] == (MSG(RTK_STARTEP, 0) |
					((u64)want[i] << 32) | (1ULL << 1)),
		      "STARTEP[%d] = %#llx\n", i,
		      (unsigned long long)st.txq[3 + i]);
	}
	CHECK(st.eps[1] == 3, "eps[1] = %#x\n", st.eps[1]);
	/* IOP_PWR_ACK with PWR_ON -> SET_AP_PWR_STATE PWR_ON, once. */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_IOP_PWR_ACK, RTK_PWR_ON), 0) == 1 &&
	      st.txq[8] == MSG(RTK_AP_PWR, RTK_PWR_ON) && st.ap_sent,
	      "AP_PWR reply wrong\n");
	CHECK(bmn_rtk_msg(&st, MSG(RTK_IOP_PWR_ACK, RTK_PWR_ON), 0) == 0,
	      "second IOP_PWR_ACK re-sent AP_PWR\n");
	/* AP_PWR PWR_ON -> coprocessor running: STARTEP for discovered app
	 * endpoints (>=0x20): eps 32 and 33. */
	CHECK(bmn_rtk_msg(&st, MSG(RTK_AP_PWR, RTK_PWR_ON), 0) == 2 &&
	      st.ap_on,
	      "AP_PWR ON produced %u replies, want 2\n", st.txq_n - 9);
	CHECK(st.txq[9] == (MSG(RTK_STARTEP, 0) | (32ULL << 32) | 2) &&
	      st.txq[10] == (MSG(RTK_STARTEP, 0) | (33ULL << 32) | 2),
	      "app STARTEPs wrong\n");
	/* Unknown type and IOP_IDLE: nothing. */
	CHECK(bmn_rtk_msg(&st, MSG(0x40, 0), 0) == 0 &&
	      bmn_rtk_msg(&st, MSG(RTK_IOP_IDLE, 0), 0) == 0,
	      "unknown/idle got a reply\n");
	CHECK(st.sent == 11, "sent=%u want 11\n", st.sent);
}

/* ---- part b: the driver over a scripted mailbox --------------------- */

struct fake {
	u32 rx[8][4];		/* pending messages, 4 words each */
	int rx_n;
	int tx_free;		/* 0/1: STATUS bits 11:8 */
	u64 tx[32];		/* captured msg0 words committed to TX */
	int tx_n;
};

static void fake_push(struct fake *f, u64 msg0, u64 msg1)
{
	f->rx[f->rx_n][0] = (u32)msg0;
	f->rx[f->rx_n][1] = (u32)(msg0 >> 32);
	f->rx[f->rx_n][2] = (u32)msg1;
	f->rx[f->rx_n][3] = (u32)(msg1 >> 32);
	f->rx_n++;
}

static u32 fake_rd(struct bmn_bus *b, u64 off)
{
	struct fake *f = b->ctx;
	u64 rel = off % PO_STRIDE;

	if (off < PO_ALIAS_OFF)
		return f->tx_free ? 0xf00 : 0;	/* cand channels: no RX */
	if (rel == PO_STATUS)
		return (f->rx_n ? 1 : 0) | (f->tx_free ? 0xf00 : 0);
	return 0;
}

/* Paired outbox read: returns the head message's four words and pops it
 * (the last word read pops — the paired form pops on completion). */
static void fake_rd16(struct bmn_bus *b, u64 off, u32 w[4])
{
	struct fake *f = b->ctx;

	if (off % PO_STRIDE != PO_RX || !f->rx_n) {
		memset(w, 0, 16);
		return;
	}
	memcpy(w, f->rx[0], 16);
	for (int i = 1; i < f->rx_n; i++)
		memcpy(f->rx[i - 1], f->rx[i], 16);
	f->rx_n--;
}

static void fake_wr16(struct bmn_bus *b, u64 off, const u32 w[4])
{
	struct fake *f = b->ctx;

	if (off % PO_STRIDE == PO_TX && off >= PO_ALIAS_OFF)
		f->tx[f->tx_n++] = ((u64)w[1] << 32) | w[0];
}

static void sink(void *c, const char *s) { (void)c; (void)s; }

static void driver(void)
{
	struct fake f;
	struct bmn_rtk st;
	struct bmn_bus mb = { fake_rd, 0, fake_rd16, fake_wr16, &f };
	u32 num = 0xc, alias = PO_ALIAS_OFF + num * 2 * PO_STRIDE;
	int n;

	memset(&f, 0, sizeof(f));
	f.tx_free = 1;
	bmn_rtk_init(&st);

	/* Empty channel: poll consumes nothing. */
	CHECK(bmn_rtk_poll(&st, &mb, alias, "a", sink, 0) == 0,
	      "empty channel consumed a message\n");
	/* HELLO on the alias channel: consumed, reply committed to TX. */
	fake_push(&f, MSG(RTK_HELLO, (15 << 16) | 10), 0);
	CHECK(bmn_rtk_poll(&st, &mb, alias, "a", sink, 0) == 1 &&
	      f.rx_n == 0, "HELLO not consumed/popped\n");
	CHECK(f.tx_n == 1 && f.tx[0] == MSG(RTK_HELLO_REPLY, (12 << 16) | 12),
	      "TX[0] = %#llx\n", f.tx_n ? (unsigned long long)f.tx[0] : 0);
	/* EPMAP last with a TX stall: replies queue, drain when free. */
	f.tx_free = 0;
	fake_push(&f, MSG(RTK_EPMAP, (1ULL << 51) | 0x516), 0);
	CHECK(bmn_rtk_poll(&st, &mb, alias, "a", sink, 0) == 1 &&
	      f.tx_n == 1, "TX stalled still wrote\n");
	CHECK(st.txq_n == 6, "txq_n=%u want 6 (ack + 5 sys STARTEPs)\n",
	      st.txq_n);
	f.tx_free = 1;
	n = bmn_rtk_poll(&st, &mb, alias, "a", sink, 0);
	CHECK(n == 0 && st.txq_n == 0 && f.tx_n == 7,
	      "drain: poll=%d txq=%u tx_n=%d\n", n, st.txq_n, f.tx_n);
	CHECK(f.tx[1] == (MSG(RTK_EPMAP, 0) | (1ULL << 51)),
	      "EPMAP ack = %#llx\n", (unsigned long long)f.tx[1]);
	CHECK(f.tx[2] == (MSG(RTK_STARTEP, 0) | (1ULL << 32) | 2) &&
	      f.tx[6] == (MSG(RTK_STARTEP, 0) | (0xaULL << 32) | 2),
	      "queued STARTEPs wrong\n");
	/* Whole-run driver: one HELLO queued, all four channels polled. */
	f.tx_n = 0;
	bmn_rtk_init(&st);
	fake_push(&f, MSG(RTK_HELLO, (15 << 16) | 10), 0);
	bmn_rtk_run(&mb, num, 2, sink, 0);
	CHECK(f.rx_n == 0 && f.tx_n == 1 &&
	      f.tx[0] == MSG(RTK_HELLO_REPLY, (12 << 16) | 12),
	      "run: rx_n=%d tx_n=%d\n", f.rx_n, f.tx_n);
}

int main(void)
{
	state_machine();
	driver();
	if (fails)
		return 1;
	printf("test_rtkit: PASS (HELLO/EPMAP/STARTEP/AP_PWR reply words, "
	       "TX-stall queueing, pop-on-last-read, alias channel)\n");
	return 0;
}

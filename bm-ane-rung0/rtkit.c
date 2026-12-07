/* Rung-5 RTKit exchange — the state machine of ane_h18_rtkit_step
 * (ane_h18_main.c:3301-3378) with the bus separated out, so the host
 * test drives it over a scripted mailbox and the payload drives it over
 * the real postoffice window. */
#include "rtkit.h"
#include "po.h"

static void pr_word(bmn_puts_fn o, void *c, const char *tag,
		    const char *dir, u64 msg0, u64 msg1)
{
	o(c, "    rtk ");
	o(c, tag);
	o(c, " ");
	o(c, dir);
	o(c, " msg0=0x");
	bmn_hex(o, c, msg0, 16);
	o(c, " msg1=0x");
	bmn_hex(o, c, msg1, 16);
	o(c, "\n");
}

void bmn_rtk_init(struct bmn_rtk *st)
{
	for (int i = 0; i < RTK_NEP / 32; i++)
		st->eps[i] = 0;
	st->txq_n = 0;
	st->sent = 0;
	st->ap_sent = 0;
	st->ap_on = 0;
	st->app_started = 0;
	st->hello = 0;
}

static int sys_ep(unsigned int ep)
{
	return ep == 1 || ep == 2 || ep == 3 || ep == 4 || ep == 8 || ep == 0xa;
}

static int tx_push(struct bmn_rtk *st, u64 msg0)
{
	if (st->sent >= RTK_MAXSEND || st->txq_n == RTK_TXQ)
		return -1;
	st->txq[st->txq_n++] = msg0;
	st->sent++;
	return 0;
}

static void start_eps(struct bmn_rtk *st, unsigned int lo)
{
	for (unsigned int i = lo; i < RTK_NEP; i++) {
		if (!(st->eps[i / 32] & (1u << (i % 32))))
			continue;
		if (lo < RTK_APP_EP && !sys_ep(i))
			continue;
		/* STARTEP: endpoint in bits 39:32, flag bit 1 */
		if (tx_push(st, ((u64)RTK_STARTEP << RTK_TYPE_SHIFT) |
				((u64)i << 32) | (1ULL << 1)))
			return;
	}
}

unsigned int bmn_rtk_msg(struct bmn_rtk *st, u64 msg0, u64 msg1)
{
	unsigned int type = (msg0 >> RTK_TYPE_SHIFT) & 0xff, n0 = st->txq_n;

	if (msg1 & 0xff)
		return 0;

	if (type == RTK_HELLO) {
		unsigned int minv = msg0 & 0xffff, maxv = (msg0 >> 16) & 0xffff;

		if (minv > RTK_VERSION || maxv < RTK_VERSION)
			return 0;
		if (!tx_push(st, ((u64)RTK_HELLO_REPLY << RTK_TYPE_SHIFT) |
				 ((u64)RTK_VERSION << 16) | RTK_VERSION))
			st->hello = 1;
	} else if (type == RTK_EPMAP) {
		unsigned int base = (msg0 >> 32) & 7, i;
		u64 last = msg0 & (1ULL << 51);

		for (i = 0; i < 32; i++)
			if (msg0 & (1ULL << i)) {
				unsigned int ep = base * 32 + i;
				st->eps[ep / 32] |= 1u << (ep % 32);
			}
		/* base echoed in bits 34:32; last flag echoed or MORE = bit 0 */
		if (tx_push(st, ((u64)RTK_EPMAP << RTK_TYPE_SHIFT) |
				(msg0 & (7ULL << 32)) |
				(last ? (1ULL << 51) : 1ULL)))
			return st->txq_n - n0;
		if (last)
			start_eps(st, 0);
	} else if (type == RTK_IOP_PWR_ACK) {
		if (!st->ap_sent && (msg0 & 0xff) == RTK_PWR_ON &&
		    !tx_push(st, ((u64)RTK_AP_PWR << RTK_TYPE_SHIFT) |
				 RTK_PWR_ON))
			st->ap_sent = 1;
	} else if (type == RTK_AP_PWR) {
		if ((msg0 & 0xff) == RTK_PWR_ON && !st->app_started) {
			st->ap_on = 1;
			st->app_started = 1;
			start_eps(st, RTK_APP_EP);
		}
	}
	return st->txq_n - n0;
}

void bmn_rtk_flush(struct bmn_rtk *st, struct bmn_bus *mbox, u32 chan_off,
		   bmn_puts_fn out, void *ctx)
{
	while (st->txq_n) {
		u64 msg0 = st->txq[0];
		u32 words[4];

		if (!(bmn_rd(mbox, chan_off + PO_STATUS) & 0xf00))
			return;
		words[0] = (u32)msg0;
		words[1] = (u32)(msg0 >> 32);
		words[2] = 0;
		words[3] = 0;
		bmn_st16(mbox, chan_off + PO_TX, words);
		pr_word(out, ctx, "", "tx", msg0, 0);
		for (unsigned int i = 1; i < st->txq_n; i++)
			st->txq[i - 1] = st->txq[i];
		st->txq_n--;
	}
}

int bmn_rtk_poll(struct bmn_rtk *st, struct bmn_bus *mbox, u32 chan_off,
		 const char *tag, bmn_puts_fn out, void *ctx)
{
	u32 w[4];
	u64 msg0, msg1;

	bmn_rtk_flush(st, mbox, chan_off, out, ctx);
	if (!(bmn_rd(mbox, chan_off + PO_STATUS) & PO_ST_RX_MASK))
		return 0;
	bmn_ld16(mbox, chan_off + PO_RX, w);
	msg0 = ((u64)w[1] << 32) | w[0];
	msg1 = ((u64)w[3] << 32) | w[2];
	pr_word(out, ctx, tag, "rx", msg0, msg1);
	bmn_rtk_msg(st, msg0, msg1);
	bmn_rtk_flush(st, mbox, chan_off, out, ctx);
	return 1;
}

void bmn_rtk_run(struct bmn_bus *mbox, u32 mbox_num, unsigned int polls,
		 bmn_puts_fn out, void *ctx)
{
	/* Channel map ane_h18_po_chan + the handshake's alias channel
	 * (ane_h18_main.c:1132-1134, 3126). */
	const u32 cand[3] = { mbox_num, mbox_num * 2, mbox_num * 2 + 1 };
	u32 alias = PO_ALIAS_OFF + mbox_num * 2 * PO_STRIDE;
	struct bmn_rtk st;
	unsigned int got = 0;

	bmn_rtk_init(&st);
	out(ctx, "    rtk: candidates ch");
	bmn_dec(out, ctx, cand[0]);
	out(ctx, "/ch");
	bmn_dec(out, ctx, cand[1]);
	out(ctx, "/ch");
	bmn_dec(out, ctx, cand[2]);
	out(ctx, " + alias ch");
	bmn_dec(out, ctx, mbox_num * 2);
	out(ctx, "\n");
	for (unsigned int p = 0; p < polls; p++) {
		for (int i = 0; i < 3; i++)
			got += bmn_rtk_poll(&st, mbox, cand[i] * PO_STRIDE,
					    "cand", out, ctx);
		got += bmn_rtk_poll(&st, mbox, alias, "alias", out, ctx);
	}
	out(ctx, "    rtk: ");
	bmn_dec(out, ctx, got);
	out(ctx, " messages, ");
	bmn_dec(out, ctx, st.sent);
	out(ctx, " sent, hello=");
	bmn_dec(out, ctx, st.hello);
	out(ctx, " ap_on=");
	bmn_dec(out, ctx, st.ap_on);
	out(ctx, "\n");
}

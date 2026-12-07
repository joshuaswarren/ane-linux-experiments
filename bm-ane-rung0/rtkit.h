/* Rung-5 RTKit exchange (BMN-REG-1 map, ane_h18_rtkit_step): the first
 * mailbox messages of the ladder. The state machine is bus-free
 * (bmn_rtk_msg turns one received message into queued reply words); the
 * driver (bmn_rtk_run) polls the postoffice channels the module uses —
 * candidates {mbox_num, 2*num, 2*num+1} then the alias channel 2*num at
 * +0x10000 — reads pending outbox messages and drains the reply queue
 * into TX while slots are free.
 *
 * Wire format (ane_h18_main.c:3204-3300): each message is a paired
 * 16-byte window; the last word read pops RX, the paired store commits
 * TX. msg0 = words 1:0, msg1 = words 3:2, type in msg0 bits 59:52,
 * source endpoint in msg1 bits 7:0 — nonzero source = not a management
 * message, logged only.
 */
#ifndef BMN_RTKIT_H
#define BMN_RTKIT_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define RTK_TYPE_SHIFT	52		/* type field of msg0 (ane_h18.h:155) */
#define RTK_HELLO	1
#define RTK_HELLO_REPLY	2
#define RTK_STARTEP	5
#define RTK_SET_IOP_PWR	6
#define RTK_IOP_PWR_ACK	7
#define RTK_EPMAP	8
#define RTK_AP_PWR	0xb
#define RTK_IOP_IDLE	0xc

#define RTK_VERSION	12		/* the version we answer (ane_h18.h:170) */
#define RTK_PWR_ON	0x20		/* power state value (ane_h18.h:162) */
#define RTK_APP_EP	0x20		/* app endpoints start at 0x20 (:169) */
#define RTK_MAXSEND	12		/* sends per run (ane_h18.h:153) */
#define RTK_TXQ		40		/* queued replies waiting for a TX slot */
#define RTK_NEP		256		/* endpoint bitmap: 8 EPMAP groups * 32 */

/* Exchange state across polls. txq holds msg0 words in send order; the
 * module's cap counts every accepted reply whether it went out at once
 * or waited in the queue. */
struct bmn_rtk {
	u32 eps[RTK_NEP / 32];		/* discovered endpoint bitmap */
	u64 txq[RTK_TXQ];
	unsigned int txq_n;
	unsigned int sent;		/* accepted replies, vs RTK_MAXSEND */
	unsigned int ap_sent:1;		/* SET_AP_PWR_STATE already sent */
	unsigned int ap_on:1;		/* firmware acked AP PWR_ON */
	unsigned int app_started:1;	/* app-endpoint STARTEPs queued */
	unsigned int hello:1;		/* HELLO_REPLY sent */
};

void bmn_rtk_init(struct bmn_rtk *st);

/* One received message: queues the reply msg0 words the module would
 * send into st->txq (HELLO_REPLY, EPMAP acks, STARTEPs, AP power-on)
 * and returns how many were appended. Messages for a nonzero source
 * endpoint, versions that exclude RTK_VERSION, and unknown types append
 * nothing. */
unsigned int bmn_rtk_msg(struct bmn_rtk *st, u64 msg0, u64 msg1);

/* Drain st->txq into TX at chan_off while STATUS shows free slots
 * (bits 11:8 nonzero). */
void bmn_rtk_flush(struct bmn_rtk *st, struct bmn_bus *mbox, u32 chan_off,
		   bmn_puts_fn out, void *ctx);

/* One poll on one channel: flush, STATUS, and on a pending RX message
 * the paired outbox read + bmn_rtk_msg + flush. Returns 1 if a message
 * was consumed. */
int bmn_rtk_poll(struct bmn_rtk *st, struct bmn_bus *mbox, u32 chan_off,
		 const char *tag, bmn_puts_fn out, void *ctx);

/* Bounded exchange over the three candidate channels plus the alias
 * channel: @polls passes, each pass polling every channel once. */
void bmn_rtk_run(struct bmn_bus *mbox, u32 mbox_num, unsigned int polls,
		 bmn_puts_fn out, void *ctx);

#endif

/* Rung-4 postoffice diagnostic — reads only, STATUS words in channel
 * order then the alias channel. The OUTBOX window (+0x00..+0x0f) is
 * never touched: the last word read pops the message. */
#include "po.h"

static void pr_status(bmn_puts_fn o, void *c, const char *tag, u32 st)
{
	o(c, tag);
	o(c, " STATUS = 0x");
	bmn_hex(o, c, st, 8);
	o(c, " (rx=");
	bmn_hex(o, c, st & PO_ST_RX_MASK, 1);
	o(c, " tx_free=");
	bmn_hex(o, c, (st >> PO_ST_TX_SHIFT) & PO_ST_TX_MASK, 1);
	o(c, ")\n");
}

void bmn_po_scan(struct bmn_bus *mbox, u32 mbox_num, const char *name,
		 bmn_puts_fn out, void *ctx)
{
	static const char tags[PO_NCAND][4] = { "ch0", "ch1", "ch2" };

	out(ctx, "  ");
	out(ctx, name);
	out(ctx, " postoffice:\n");
	for (int ch = 0; ch < PO_NCAND; ch++) {
		out(ctx, "    ");
		pr_status(out, ctx, tags[ch],
			  bmn_rd(mbox, ch * PO_STRIDE + PO_STATUS));
	}

	/* Alias bank: the same window at +0x10000, channel 2*num
	 * (ane_h18.h:58-60). */
	out(ctx, "    alias ch");
	bmn_dec(out, ctx, 2 * (u64)mbox_num);
	pr_status(out, ctx, "",
		  bmn_rd(mbox, PO_ALIAS_OFF + 2 * (u64)mbox_num * PO_STRIDE +
				 PO_STATUS));
}

/* Host test for the rung-4 postoffice scan: a capturing bus verifies the
 * payload reads exactly the STATUS words — never the OUTBOX window (a
 * read of the last message word pops it), in channel order, zero writes.
 * Build: make test_po. */
#include <stdio.h>
#include "bus.h"
#include "po.h"

static u64 reads[16];
static int nreads, nwrites;

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b;
	reads[nreads++] = off;
	return 0xdead0000 | (u32)off;
}

static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b; (void)off; (void)v;
	nwrites++;
}

static void sink(void *c, const char *s) { (void)c; (void)s; }

int main(void)
{
	struct bmn_bus mb = { cap_rd, cap_wr, 0 };
	u32 num = 0xc;	/* M6 ANE0's msgbox-mailbox-num */
	u64 want[] = {
		0 * PO_STRIDE + PO_STATUS, 1 * PO_STRIDE + PO_STATUS,
		2 * PO_STRIDE + PO_STATUS,
		PO_ALIAS_OFF + 2 * num * PO_STRIDE + PO_STATUS,
	};
	int i;

	bmn_po_scan(&mb, num, "ane@x", sink, 0);
	if (nwrites) {
		printf("FAIL: %d writes at a read-only rung\n", nwrites);
		return 1;
	}
	if (nreads != 4) {
		printf("FAIL: nreads=%d want 4\n", nreads);
		return 1;
	}
	for (i = 0; i < 4; i++) {
		if (reads[i] != want[i]) {
			printf("FAIL: read[%d] = 0x%llx want 0x%llx\n", i,
			       (unsigned long long)reads[i],
			       (unsigned long long)want[i]);
			return 1;
		}
		/* No read may land inside the channel's OUTBOX/RX window:
		 * channel-relative offsets under PO_STATUS are message
		 * words whose last read pops. */
		if ((reads[i] % PO_STRIDE) < PO_STATUS &&
		    reads[i] < PO_ALIAS_OFF) {
			printf("FAIL: read[%d] 0x%llx touches the OUTBOX window\n",
			       i, (unsigned long long)reads[i]);
			return 1;
		}
	}
	printf("test_po: PASS (3 channel STATUS + alias ch24, 0 writes, OUTBOX untouched)\n");
	return 0;
}

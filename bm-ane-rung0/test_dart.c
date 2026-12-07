/* Host test for the rung-3 DART diagnostic: capturing bus verifies the
 * ERROR latch is read first (the survival rule), reads stay read-only,
 * and the fault path appends ERROR_ADDR reads. Build: make test_dart. */
#include <stdio.h>
#include "bus.h"
#include "dart.h"

static u64 reads[32];
static int nreads, nwrites;
static u32 errval;

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b;
	reads[nreads++] = off;
	return off == DART_ERROR ? errval : 0;
}

static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b; (void)off; (void)v;
	nwrites++;
}

static void sink(void *c, const char *s) { (void)c; (void)s; }

int main(void)
{
	struct bmn_bus d = { cap_rd, cap_wr, 0 };

	/* clean path: no fault -> ERROR, STREAM_CMD, STREAMS_EN, 8 bitmap */
	errval = 0;
	nreads = nwrites = 0;
	bmn_dart_dump(&d, "iommu@x", 0x419800000, sink, 0);
	if (nwrites || nreads != 11 || reads[0] != DART_ERROR ||
	    reads[1] != DART_STREAM_COMMAND || reads[2] != DART_STREAMS_ENABLE ||
	    reads[3] != DART_EXC_BITMAP || reads[10] != DART_EXC_BITMAP + 28) {
		printf("FAIL clean path: nreads=%d first=0x%llx\n", nreads,
		       nreads ? (unsigned long long)reads[0] : 0);
		return 1;
	}

	/* fault path: FLAG set -> ERROR_ADDR reads insert after ERROR */
	errval = 0x80000000U;
	nreads = nwrites = 0;
	bmn_dart_dump(&d, "iommu@x", 0x419800000, sink, 0);
	if (nreads != 13 || reads[1] != DART_ERROR_ADDR_HI ||
	    reads[2] != DART_ERROR_ADDR_LO) {
		printf("FAIL fault path: nreads=%d r1=0x%llx r2=0x%llx\n", nreads,
		       nreads > 1 ? (unsigned long long)reads[1] : 0,
		       nreads > 2 ? (unsigned long long)reads[2] : 0);
		return 1;
	}
	printf("test_dart: PASS (ERROR-first, 11-read clean / 13-read fault, 0 writes)\n");
	return 0;
}

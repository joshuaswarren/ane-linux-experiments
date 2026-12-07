/* Host test for the rung-2 engine read set: a capturing bus verifies the
 * payload reads exactly the register-map offsets — nothing else, in order,
 * with zero writes. Build: make test_eng. */
#include <stdio.h>
#include <string.h>
#include "bus.h"
#include "eng.h"

static u64 reads[32];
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
	struct bmn_bus asc = { cap_rd, cap_wr, 0 };
	struct bmn_bus rv = { cap_rd, cap_wr, 0 };
	u64 want[] = {
		ENG_CPU_CONTROL, ENG_CPU_STATUS, ENG_ASC_STATUS,
		ENG_SCRATCH(0), ENG_SCRATCH(1), ENG_SCRATCH(2), ENG_SCRATCH(3),
		ENG_SCRATCH(4), ENG_SCRATCH(5), ENG_SCRATCH(6), ENG_SCRATCH(7),
		ENG_IPI_PENDING,
	};
	int i;

	bmn_eng_dump(&asc, &rv, "ane@x", sink, 0);
	if (nwrites) {
		printf("FAIL: %d writes at a read-only rung\n", nwrites);
		return 1;
	}
	/* asc reads: the full want list; rvbar read follows on its own bus —
	 * the capture is shared so it lands as the last entry. */
	if (nreads != 13 || reads[12] != ENG_RVBAR) {
		printf("FAIL: nreads=%d last=0x%llx\n", nreads,
		       nreads ? (unsigned long long)reads[nreads - 1] : 0);
		return 1;
	}
	for (i = 0; i < 12; i++)
		if (reads[i] != want[i]) {
			printf("FAIL: read[%d] = 0x%llx want 0x%llx\n", i,
			       (unsigned long long)reads[i],
			       (unsigned long long)want[i]);
			return 1;
		}
	printf("test_eng: PASS (12 asc reads in map order + RVBAR, 0 writes)\n");
	return 0;
}

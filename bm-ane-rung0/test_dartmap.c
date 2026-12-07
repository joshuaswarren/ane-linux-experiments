/* test_dartmap.c — host: 2-level walk, live-entry refusal, enable seq. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dartmap.h"
#include "dart.h"

#define ARENA	(64 * 1024)

static u8 arena[ARENA] __attribute__((aligned(16384)));
static u64 pgd_mem[DART_NPTE];

static struct bmn_dart_pt mk(void)
{
	struct bmn_dart_pt t = { pgd_mem, 0x80000000,
				 (u64 *)arena, 0x80010000, ARENA, 0 };
	memset(pgd_mem, 0, sizeof(pgd_mem));
	memset(arena, 0, sizeof(arena));
	return t;
}

/* captured DART writes */
static u64 wr_off[64]; static u32 wr_val[64]; static int nwr;
static u32 rd_tbl[0x2000 / 4];
static u32 tlb_cmd;

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b;
	if (off == DART_T8110_TLB_CMD)
		return tlb_cmd;			/* BUSY already clear */
	if (off < sizeof(rd_tbl) * 4)
		return rd_tbl[off / 4];
	return 0;
}
static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b;
	if (nwr < 64) { wr_off[nwr] = off; wr_val[nwr] = v; }
	nwr++;
}
static void sink(void *c, const char *s) { (void)c; (void)s; }

int main(void)
{
	struct bmn_dart_pt t = mk();
	u64 *leaf;
	int bad = 0;

	/* single page: pgd[1] -> leaf, leaf[0] = page */
	bad += bmn_pt_map(&t, 0x2000000, 0x50000, 0x4000, 0);
	leaf = (u64 *)arena;
	if (!(t.pgd[1] & DART2_VALID) ||
	    ((t.pgd[1] & 0x3fffffc00ULL) << 4) != 0x80010000) {
		printf("FAIL pgd entry %llx\n", t.pgd[1]); bad++;
	}
	if (leaf[0] != (DART2_PTE(0x50000) | DART2_VALID)) {
		printf("FAIL leaf pte %llx\n", leaf[0]); bad++;
	}

	/* same leaf: second page in range reuses table */
	bad += bmn_pt_map(&t, 0x2004000, 0x60000, 0x4000, DART2_NO_CACHE);
	if (leaf[1] != (DART2_PTE(0x60000) | DART2_VALID | DART2_NO_CACHE)) {
		printf("FAIL leaf[1] %llx\n", leaf[1]); bad++;
	}
	if (t.arena_used != 1 << DART_PGSHIFT) {
		printf("FAIL arena_used %llu\n", (unsigned long long)t.arena_used);
		bad++;
	}

	/* next idx_hi allocates a second leaf table */
	bad += bmn_pt_map(&t, 0x4000000, 0x70000, 0x4000, 0);
	if (!(t.pgd[2] & DART2_VALID) ||
	    ((t.pgd[2] & 0x3fffffc00ULL) << 4) != 0x80014000) {
		printf("FAIL pgd[2] %llx\n", t.pgd[2]); bad++;
	}

	/* live entry refusal */
	if (bmn_pt_map(&t, 0x2000000, 0x90000, 0x4000, 0) != -2) {
		printf("FAIL live-entry overwrite accepted\n"); bad++;
	}

	/* arena exhaustion */
	{
		struct bmn_dart_pt full = { pgd_mem, 0x80000000,
					    (u64 *)arena, 0x80010000,
					    1 << DART_PGSHIFT, 1 << DART_PGSHIFT };
		if (bmn_pt_map(&full, 0x6000000, 0, 0x4000, 0) != -1) {
			printf("FAIL no exhaustion signal\n"); bad++;
		}
	}

	/* enable sequence: ERROR clean, unlocked */
	nwr = 0;
	rd_tbl[DART_T8110_PROTECT / 4] = 0;
	rd_tbl[DART_T8110_PROTECT_LOCK / 4] = 0;
	struct bmn_bus d = { cap_rd, cap_wr, 0 };
	if (bmn_dart_enable(&d, 3, 0x80000000, 0, sink, 0)) {
		printf("FAIL enable rc\n"); bad++;
	}
	if (nwr != 4 || wr_off[0] != DART_T8110_TTBR + 12 ||
	    wr_val[0] != (TTBR_ADDR(0x80000000) | TTBR_VALID) ||
	    wr_off[1] != DART_T8110_TCR + 12 ||
	    wr_val[1] != TCR_TRANSLATE_ENABLE ||
	    wr_off[2] != DART_T8110_ENABLE_STREAMS || wr_val[2] != 1u << 3 ||
	    wr_off[3] != DART_T8110_TLB_CMD ||
	    wr_val[3] != ((u32)TLB_OP_FLUSH_SID << 8 | 3)) {
		printf("FAIL enable seq nwr=%d\n", nwr); bad++;
	}

	/* ERROR latched -> refuse, no writes */
	rd_tbl[DART_ERROR / 4] = 0x80000000U;
	nwr = 0;
	if (bmn_dart_enable(&d, 3, 0x80000000, 0, sink, 0) != -1 || nwr) {
		printf("FAIL latched-error refusal\n"); bad++;
	}
	rd_tbl[DART_ERROR / 4] = 0;

	/* locked -> refuse */
	rd_tbl[DART_T8110_PROTECT_LOCK / 4] = 1;
	nwr = 0;
	if (bmn_dart_enable(&d, 3, 0x80000000, 0, sink, 0) != -2 || nwr) {
		printf("FAIL locked refusal\n"); bad++;
	}
	rd_tbl[DART_T8110_PROTECT_LOCK / 4] = 0;

	/* four-level TCR bit */
	nwr = 0;
	bmn_dart_enable(&d, 3, 0x80000000, 1, sink, 0);
	if (wr_val[1] != (TCR_TRANSLATE_ENABLE | TCR_FOUR_LEVEL)) {
		printf("FAIL four-level tcr\n"); bad++;
	}

	printf("%s\n", bad ? "FAIL" : "PASS");
	return bad ? 1 : 0;
}

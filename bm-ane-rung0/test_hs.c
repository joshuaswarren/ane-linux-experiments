/* test_hs.c — host: plan limits, init-block layout, publish, wait. */
#include <stdio.h>
#include <string.h>
#include "hs.h"

static u8 pool[HS_POOL_SIZE];
static u64 wr_off[16]; static u32 wr_val[16]; static int nwr;
static u32 rd_script[64]; static int nrd;

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b; (void)off;
	return rd_script[nrd < 64 ? nrd++ : 63];
}
static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b;
	if (nwr < 16) { wr_off[nwr] = off; wr_val[nwr] = v; }
	nwr++;
}
static void sink(void *c, const char *s) { (void)c; (void)s; }

static u64 blk_u64(const u8 *b, int off)
{
	u64 v = 0;
	for (int i = 0; i < 8; i++)
		v |= (u64)b[off + i] << (8 * i);
	return v;
}

int main(void)
{
	struct bmn_hs h = { 0x123400000, 0, 0, 0, 0, 0, 0x380000, pool };
	u32 w[8] = { 0 };
	struct bmn_bus asc = { cap_rd, cap_wr, 0 };
	int bad = 0;

	/* plan: not ready */
	if (bmn_hs_plan(w, &h) != -1) { printf("FAIL not-ready\n"); bad++; }
	/* plan: ready, SCRATCH0 over limit */
	w[7] = HS_READY; w[0] = HS_REQ_LIMIT;
	if (bmn_hs_plan(w, &h) != -2) { printf("FAIL req-limit\n"); bad++; }
	/* plan: normal request */
	w[0] = 0; w[1] = 0x8fff; w[3] = 0x1ffff;
	if (bmn_hs_plan(w, &h) != 0 || h.ipc_size != 0xc000 ||
	    h.heap_size != 0x20000) {
		printf("FAIL plan ipc=%llx heap=%llx\n",
		       (unsigned long long)h.ipc_size,
		       (unsigned long long)h.heap_size); bad++;
	}
	/* plan: heap over cap */
	w[3] = HS_HEAP_MAX + 1;
	if (bmn_hs_plan(w, &h) != -3) { printf("FAIL heap cap\n"); bad++; }

	/* block layout */
	h.ipc_iova = 0x2100000; h.ipc_size = 0x9000;
	h.heap_iova = 0x2200000; h.heap_size = 0x20000;
	h.pool_iova = 0x2000000;
	bmn_hs_block(&h, 0x8fff, 0x1ffff);
	if (blk_u64(pool, 0x00) != 0x123400000 ||
	    blk_u64(pool, 0x08) != 0x2100000 ||
	    blk_u64(pool, 0x10) != 0x380000 ||
	    blk_u64(pool, 0x18) != 0x10000000 - 0x380000 ||
	    blk_u64(pool, 0x20) != 0x2200000 ||
	    blk_u64(pool, 0x28) != 0x1ffff ||
	    blk_u64(pool, 0x30) != 0 ||
	    blk_u64(pool, 0x50) != 0x9000 ||
	    blk_u64(pool, 0x58) != 0x2000000 ||
	    blk_u64(pool, 0x60) != HS_POOL_SIZE ||
	    blk_u64(pool, 0x68) != 0x40 ||
	    blk_u64(pool, 0x12c) != 4 ||
	    blk_u64(pool, 0x140) != 0) {
		printf("FAIL block layout\n"); bad++;
	}
	/* zero heap -> iova 0 */
	h.heap_size = 0;
	bmn_hs_block(&h, 0x8fff, 0);
	if (blk_u64(pool, 0x20) != 0) { printf("FAIL heap0\n"); bad++; }

	/* publish order: S0 lo, S1 hi, S7 wake */
	nwr = 0;
	bmn_hs_publish(&asc, 0x2000000);
	if (nwr != 3 || wr_off[0] != HS_SCRATCH(0) || wr_val[0] != 0x2000000 ||
	    wr_off[1] != HS_SCRATCH(1) || wr_val[1] != 0 ||
	    wr_off[2] != HS_SCRATCH(7) || wr_val[2] != HS_WAKE) {
		printf("FAIL publish nwr=%d\n", nwr); bad++;
	}

	/* wait: first poll still pub+wake, then table addr + READY */
	nrd = 0;
	rd_script[0] = 0x2000000; rd_script[1] = 0; rd_script[2] = HS_WAKE;
	rd_script[3] = 0x2100400; rd_script[4] = 0; rd_script[5] = HS_READY;
	if (bmn_hs_wait(&asc, 0x2000000, 20, sink, 0) != 0x2100400) {
		printf("FAIL wait table\n"); bad++;
	}
	/* wait: timeout when never answered */
	nrd = 0;
	for (int i = 0; i + 2 < 64; i += 3) {
		rd_script[i] = 0x2000000; rd_script[i+1] = 0; rd_script[i+2] = HS_WAKE;
	}
	if (bmn_hs_wait(&asc, 0x2000000, 8, sink, 0) != 0) {
		printf("FAIL wait timeout\n"); bad++;
	}

	printf("%s\n", bad ? "FAIL" : "PASS");
	return bad ? 1 : 0;
}

/* Rung-7 init-block handshake. */
#include "hs.h"

void bmn_hs_read(struct bmn_bus *asc, u32 w[8])
{
	for (int i = 0; i < 8; i++)
		w[i] = bmn_rd(asc, HS_SCRATCH(i));
}

static u64 pg_align(u64 v)
{
	return (v + 0x3fff) & ~0x3fffULL;
}

int bmn_hs_plan(const u32 w[8], struct bmn_hs *h)
{
	u64 s;

	if (w[7] != HS_READY)
		return -1;
	if (w[0] >= HS_REQ_LIMIT)
		return -2;
	s = (u64)w[1] + 1;
	h->ipc_size = pg_align(s > 0x4000 ? s : 0x4000);
	s = w[3] ? pg_align(w[3] > 0x4000 ? w[3] : 0x4000) : 0;
	h->heap_size = s;
	if (h->ipc_size > HS_IPC_MAX || h->heap_size > HS_HEAP_MAX)
		return -3;
	return 0;
}

static void blk_put(u8 *b, u32 off, u64 v, int bytes)
{
	for (int i = 0; i < bytes; i++)
		b[off + i] = (u8)(v >> (8 * i));
}

void bmn_hs_block(struct bmn_hs *h, u32 w1, u32 w3)
{
	u8 *b = h->pool_va;

	for (int i = 0; i < HS_BLOCK_SIZE; i++)
		b[i] = 0;
	blk_put(b, 0x00, h->fw_iova, 8);
	blk_put(b, 0x08, h->ipc_iova, 8);
	blk_put(b, 0x10, h->cfg_size, 8);
	blk_put(b, 0x18, 0x10000000ULL - h->cfg_size, 8);
	blk_put(b, 0x20, h->heap_size ? h->heap_iova : 0, 8);
	blk_put(b, 0x28, w3, 8);
	blk_put(b, 0x30, 0, 4);			/* previous fw len */
	blk_put(b, 0x50, (u64)w1 + 1, 8);		/* ordinal */
	blk_put(b, 0x58, h->pool_iova, 8);
	blk_put(b, 0x60, HS_POOL_SIZE, 8);
	blk_put(b, 0x68, 0x40, 4);
	blk_put(b, 0x12c, 4, 4);			/* template word +0xc0 */
}

void bmn_hs_publish(struct bmn_bus *asc, u64 pub)
{
	bmn_wr(asc, HS_SCRATCH(0), (u32)pub);
	bmn_wr(asc, HS_SCRATCH(1), (u32)(pub >> 32));
	bmn_wr(asc, HS_SCRATCH(7), HS_WAKE);
}

u64 bmn_hs_wait(struct bmn_bus *asc, u64 pub, unsigned int polls,
		bmn_puts_fn out, void *ctx)
{
	u32 last0 = ~0u, last1 = ~0u, last7 = ~0u;

	while (polls--) {
		u32 s0 = bmn_rd(asc, HS_SCRATCH(0));
		u32 s1 = bmn_rd(asc, HS_SCRATCH(1));
		u32 s7 = bmn_rd(asc, HS_SCRATCH(7));
		u64 cur = ((u64)s1 << 32) | s0;

		if (s0 != last0 || s1 != last1 || s7 != last7) {
			out(ctx, "    hs SCRATCH0=0x");
			bmn_hex(out, ctx, s0, 8);
			out(ctx, " SCRATCH1=0x");
			bmn_hex(out, ctx, s1, 8);
			out(ctx, " SCRATCH7=0x");
			bmn_hex(out, ctx, s7, 8);
			out(ctx, "\n");
			last0 = s0; last1 = s1; last7 = s7;
		}
		if (cur != pub && s7 == HS_READY)
			return cur;
	}
	return 0;
}

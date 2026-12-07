/* Rung-6 DART page-table build + stream enable. */
#include "dartmap.h"
#include "dart.h"

u64 *bmn_pt_alloc(struct bmn_dart_pt *t)
{
	u64 *r;

	if (t->arena_used + (1 << DART_PGSHIFT) > t->arena_len)
		return 0;
	r = (u64 *)((u8 *)t->arena_va + t->arena_used);
	t->arena_used += 1 << DART_PGSHIFT;
	for (int i = 0; i < DART_NPTE; i++)
		r[i] = 0;
	return r;
}

/* Phys of a CPU pointer inside the arena (identity offset from base). */
static u64 arena_pa_of(struct bmn_dart_pt *t, u64 *p)
{
	return t->arena_pa + ((u8 *)p - (u8 *)t->arena_va);
}

int bmn_pt_map(struct bmn_dart_pt *t, u64 iova, u64 pa, u64 len, u32 flags)
{
	while (len) {
		u64 idx_hi = (iova >> (DART_PGSHIFT + DART_BPL)) & (DART_NPTE - 1);
		u64 idx_lo = (iova >> DART_PGSHIFT) & (DART_NPTE - 1);
		u64 *leaf;

		if (!t->pgd[idx_hi]) {
			leaf = bmn_pt_alloc(t);
			if (!leaf)
				return -1;
			t->pgd[idx_hi] = DART2_PTE(arena_pa_of(t, leaf)) |
					 DART2_VALID;
		} else {
			/* recover leaf CPU ptr from its stored phys */
			leaf = (u64 *)((u8 *)t->arena_va +
				       (((t->pgd[idx_hi] & 0x3fffffc00ULL) << 4) -
					t->arena_pa));
		}
		if (leaf[idx_lo])
			return -2;	/* live entry — unmap first */
		leaf[idx_lo] = DART2_PTE(pa) | DART2_VALID | flags;
		iova += 1 << DART_PGSHIFT;
		pa += 1 << DART_PGSHIFT;
		len -= len < (1 << DART_PGSHIFT) ? len : (1 << DART_PGSHIFT);
	}
	return 0;
}

int bmn_dart_enable(struct bmn_bus *d, u32 sid, u64 pgd_pa, int four,
		    bmn_puts_fn out, void *ctx)
{
	u32 err = bmn_rd(d, DART_ERROR);

	out(ctx, "    dart sid ");
	bmn_dec(out, ctx, sid);
	if (err & 0x80000000U) {
		out(ctx, ": ERROR latched — refusing\n");
		return -1;
	}
	if (bmn_rd(d, DART_T8110_PROTECT_LOCK) & 1 ||
	    bmn_rd(d, DART_T8110_PROTECT) & 1) {
		out(ctx, ": TTBR/TCR locked\n");
		return -2;
	}
	bmn_wr(d, DART_T8110_TTBR + sid * 4, TTBR_ADDR(pgd_pa) | TTBR_VALID);
	bmn_wr(d, DART_T8110_TCR + sid * 4,
	       TCR_TRANSLATE_ENABLE | (four ? TCR_FOUR_LEVEL : 0));
	bmn_wr(d, DART_T8110_ENABLE_STREAMS + 4 * (sid / 32), 1u << (sid % 32));
	bmn_wr(d, DART_T8110_TLB_CMD,
	       ((u32)TLB_OP_FLUSH_SID << 8) | sid);
	err = bmn_poll(d, DART_T8110_TLB_CMD, 0x80000000U, 0, 1 << 20);
	if (err & 0x80000000U) {
		out(ctx, ": TLB flush stuck\n");
		return -3;
	}
	out(ctx, ": translating (ttbr_pa=0x");
	bmn_hex(out, ctx, pgd_pa, 0);
	out(ctx, ")\n");
	return 0;
}

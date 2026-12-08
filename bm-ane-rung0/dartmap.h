/* Rung-6 DART page-table build + stream enable (T8110, APPLE_DART2 PTEs).
 * Table geometry follows dart_alloc_pgtable for a 16 KiB granule:
 * bits_per_level = 14 - 3 = 11 (2048 entries/table), levels = 2 walk
 * levels under the TTBR root (enough for ias <= 36). PTE encoding from
 * io-pgtable-dart.c: phys >> 4 in the GENMASK(37,10) field, VALID bit0,
 * NO_CACHE bit1, NO_WRITE bit2, NO_READ bit3.
 *
 * Survival rules honoured: a nonzero existing entry is never overwritten
 * ("unmap first" — a scratch translation occupies a reserved iova range),
 * and the driver reads the ERROR latch before touching anything.
 */
#ifndef BMN_DARTMAP_H
#define BMN_DARTMAP_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define DART_PGSHIFT	14		/* 16 KiB granule */
#define DART_BPL	11		/* index bits per level (2048 PTEs) */
#define DART_NPTE	(1 << DART_BPL)

#define DART2_VALID	0x1
#define DART2_NO_CACHE	0x2
#define DART2_NO_WRITE	0x4
#define DART2_NO_READ	0x8
/* phys >> 4 masked to PTE bits 10..37 */
#define DART2_PTE(pa)	(((u64)((pa) >> 4)) & 0x3fffffc00ULL)

/* T8110 register block (upstream apple_dart_hw_t8110). */
#define DART_T8110_PROTECT	0x200
#define DART_T8110_PROTECT_LOCK	0x208	/* bit0 = TTBR/TCR locked */
#define DART_T8110_TLB_CMD	0x80	/* BUSY bit31, OP bits 10:8, STREAM 7:0 */
#define  TLB_OP_FLUSH_ALL	0x0
#define  TLB_OP_FLUSH_SID	0x1
#define DART_T8110_ENABLE_STREAMS	0xc00	/* +4 per 32-sid bank */
#define DART_T8110_TCR		0x1000	/* +4*sid */
#define  TCR_TRANSLATE_ENABLE	0x1
#define  TCR_BYPASS_DART	0x2
#define  TCR_BYPASS_DAPF	0x4
#define  TCR_FOUR_LEVEL		0x8
#define DART_T8110_TTBR		0x1400	/* +4*sid */
#define  TTBR_VALID		0x1
#define  TTBR_ADDR(pa)		(((u32)((pa) >> 14)) << 2)

/* Root plus a bump arena for mid/leaf tables. The caller owns the arena
 * (CPU pointer and its matching physical base, both 16 KiB aligned). */
struct bmn_dart_pt {
	u64 *pgd;			/* root table, 2048 entries, zeroed */
	u64 pgd_pa;
	u64 *arena_va;
	u64 arena_pa;
	u64 arena_len;
	u64 arena_used;
};

u64 *bmn_pt_alloc(struct bmn_dart_pt *t);

/* Map @len bytes at @iova -> @pa (both 16 KiB aligned) with DART2 prot
 * flags. Returns 0, -1 on arena exhaustion, -2 when a live entry is in
 * the way (the "unmap first" refusal). */
int bmn_pt_map(struct bmn_dart_pt *t, u64 iova, u64 pa, u64 len, u32 flags);

/* Enable one stream: ERROR precheck, lock check, TTBR, TCR translate
 * (+FOUR_LEVEL when @four), stream enable bit, FLUSH_SID. Returns
 * negative and stops at the first survival-rule trip. */
int bmn_dart_enable(struct bmn_bus *d, u32 sid, u64 pgd_pa, int four,
		    bmn_puts_fn out, void *ctx);

#endif

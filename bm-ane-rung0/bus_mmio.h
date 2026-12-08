/* Payload bus impl: direct volatile MMIO. Every access is a plain device
 * load/store — non-posted, uncached, exactly what the posted-write trap
 * rule requires. On the host test build the same struct bmn_bus is filled
 * by a scripted model instead.
 */
#ifndef BMN_BUS_MMIO_H
#define BMN_BUS_MMIO_H

#include "bus.h"

static inline u32 bmn_mmio_rd(struct bmn_bus *b, u64 off)
{
	return ((volatile u32 *)b->ctx)[off / 4];
}

static inline void bmn_mmio_wr(struct bmn_bus *b, u64 off, u32 v)
{
	((volatile u32 *)b->ctx)[off / 4] = v;
}

/* Paired 16-byte device access — the ldp/stp form ane_h18_po_load16 /
 * ane_h18_po_store16 use on arm64 (ane_h18_main.c:1365-1397). */
static inline void bmn_mmio_rd16(struct bmn_bus *b, u64 off, u32 w[4])
{
#ifdef __aarch64__
	u64 lo, hi;

	asm volatile("ldp %0, %1, [%2]"
		     : "=&r" (lo), "=&r" (hi)
		     : "r" ((volatile char *)b->ctx + off) : "memory");
	w[0] = (u32)lo;
	w[1] = (u32)(lo >> 32);
	w[2] = (u32)hi;
	w[3] = (u32)(hi >> 32);
#else
	for (int i = 0; i < 4; i++)
		w[i] = ((volatile u32 *)b->ctx)[off / 4 + i];
#endif
}

static inline void bmn_mmio_wr16(struct bmn_bus *b, u64 off, const u32 w[4])
{
#ifdef __aarch64__
	u64 lo = ((u64)w[1] << 32) | w[0], hi = ((u64)w[3] << 32) | w[2];

	asm volatile("stp %0, %1, [%2]"
		     : : "r" (lo), "r" (hi),
			 "r" ((volatile char *)b->ctx + off) : "memory");
#else
	for (int i = 0; i < 4; i++)
		((volatile u32 *)b->ctx)[off / 4 + i] = w[i];
#endif
}

static inline void bmn_bus_mmio_init(struct bmn_bus *b, u64 base)
{
	b->rd = bmn_mmio_rd;
	b->wr = bmn_mmio_wr;
	b->rd16 = bmn_mmio_rd16;
	b->wr16 = bmn_mmio_wr16;
	b->ctx = (void *)base;
}

#endif

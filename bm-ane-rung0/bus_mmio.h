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

static inline void bmn_bus_mmio_init(struct bmn_bus *b, u64 base)
{
	b->rd = bmn_mmio_rd;
	b->wr = bmn_mmio_wr;
	b->ctx = (void *)base;
}

#endif

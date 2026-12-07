/* Register bus abstraction for the rung payloads: the payload code talks to
 * MMIO only through bmn_bus ops, so the exact same sequence runs on real
 * device registers (payload impl) and a scripted model (host test impl).
 * The posted-write trap rule lives here: every payload access is a plain
 * non-posted device access; nothing may batch or combine.
 */
#ifndef BMN_BUS_H
#define BMN_BUS_H

#include "types.h"

struct bmn_bus {
	u32 (*rd)(struct bmn_bus *b, u64 off);
	void (*wr)(struct bmn_bus *b, u64 off, u32 v);
	/* Optional paired 16-byte access (a single ldp/stp on the payload).
	 * NULL falls back to four ordered word accesses — the same shape
	 * ane_h18 uses off arm64, where the last word read still pops RX. */
	void (*rd16)(struct bmn_bus *b, u64 off, u32 w[4]);
	void (*wr16)(struct bmn_bus *b, u64 off, const u32 w[4]);
	void *ctx;
};

static inline u32 bmn_rd(struct bmn_bus *b, u64 off)
{
	return b->rd(b, off);
}

static inline void bmn_wr(struct bmn_bus *b, u64 off, u32 v)
{
	b->wr(b, off, v);
}

static inline void bmn_ld16(struct bmn_bus *b, u64 off, u32 w[4])
{
	if (b->rd16) {
		b->rd16(b, off, w);
		return;
	}
	for (int i = 0; i < 4; i++)
		w[i] = bmn_rd(b, off + 4 * i);
}

static inline void bmn_st16(struct bmn_bus *b, u64 off, const u32 w[4])
{
	if (b->wr16) {
		b->wr16(b, off, w);
		return;
	}
	for (int i = 0; i < 4; i++)
		bmn_wr(b, off + 4 * i, w[i]);
}

/* Bounded spin-poll: read @off until (v & mask) == want or the budget runs
 * out. Returns the last value read; the caller tests the result. */
static inline u32 bmn_poll(struct bmn_bus *b, u64 off, u32 mask, u32 want,
			 unsigned int budget)
{
	u32 v = 0;

	while (budget--) {
		v = bmn_rd(b, off);
		if ((v & mask) == want)
			break;
	}
	return v;
}

#endif

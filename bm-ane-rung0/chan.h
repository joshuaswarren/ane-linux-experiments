/* Rung-8 channel table (ane_h18_chan_step): the table the handshake
 * publishes has 8 entries of 0x100 bytes — name[0x40], type u32 +0x40,
 * doorbell bit u32 +0x44, slots u64 +0x48, ring iova u64 +0x50. Type 0
 * is host-to-firmware, 1 firmware-to-host, 2 terminal. Every entry must
 * name a 0x40-aligned ring inside the publishing surface, 1..0x400
 * slots; rings must not overlap the table or each other. Then every
 * H2T slot gets 24 zero bytes with header byte 0 = 1 (host owned),
 * SCRATCH3 = READY, and wait for the firmware to clear it. */
#ifndef BMN_CHAN_H
#define BMN_CHAN_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define CH_COUNT	8
#define CH_ENTRY	0x100
#define CH_NAME_LEN	0x40
#define CH_SLOT		0x40
#define CH_MAX_SLOTS	0x400

struct bmn_ring {
	u8 *base;		/* CPU pointer into the surface */
	u64 iova;
	u64 slots;
	u32 bit;
	u32 type;
};

struct bmn_chan {
	struct bmn_ring rings[CH_COUNT];
	char names[CH_COUNT][CH_NAME_LEN];
};

/* Parse + validate the table at @table inside the surface
 * (tb_va, tb_iova, tb_size). Returns 0, -1 table won't fit, -2 bad
 * entry, -3 ring overlap. Nothing is written on error. */
int bmn_chan_parse(u8 *tb_va, u64 tb_iova, u64 tb_size, u64 table,
		   struct bmn_chan *c);

/* Set every H2T (type 0) slot host-owned: 24 bytes zeroed, byte0 = 1. */
void bmn_chan_own(struct bmn_chan *c);

/* SCRATCH3 = READY, then poll until the firmware clears it.
 * Returns 0 on clear, -1 on timeout. */
int bmn_chan_ready(struct bmn_bus *asc, unsigned int polls);

#endif

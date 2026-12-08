/* Rung-7 init-block handshake (mirrors ane_h18_handshake): with the core
 * powered and SCRATCH7 = READY, read the firmware's requests in
 * SCRATCH0/1/3, lay out the init block in the POOL surface, publish its
 * iova in SCRATCH0/1, write the wake word to SCRATCH7 and poll for the
 * firmware's channel-table address in SCRATCH0/1 with SCRATCH7 back at
 * READY. The RTKit message pump (rung 5) runs the exchange itself; the
 * wait loop here only watches the scratch words. */
#ifndef BMN_HS_H
#define BMN_HS_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define HS_SCRATCH(i)	(0x18a0024 + (i) * 4)	/* engine window */

#define HS_READY	0x08042006u	/* SCRATCH7: firmware ready */
#define HS_WAKE		0xf7fbdff9u	/* SCRATCH7: wake word */
#define HS_REQ_LIMIT	0x21		/* SCRATCH0 at/above: do not go on */
#define HS_BLOCK_SIZE	0x174
#define HS_POOL_SIZE	0x40000
#define HS_IPC_MAX	0x100000
#define HS_HEAP_MAX	0x4000000

struct bmn_hs {
	u64 fw_iova;		/* block +0x00: firmware TEXT iova */
	u64 ipc_iova, ipc_size;
	u64 heap_iova, heap_size;	/* heap_iova 0 when size 0 */
	u64 pool_iova;			/* block +0x58 */
	u32 cfg_size;			/* block +0x10 (0x380000, ane 0x310) */
	u8 *pool_va;			/* block base CPU ptr */
};

/* Read SCRATCH0..7 into w. Returns the read count (always 8). */
void bmn_hs_read(struct bmn_bus *asc, u32 w[8]);

/* Validate the request words and fill the surface sizes. Returns
 * 0, -1 not READY, -2 SCRATCH0 over limit, -3 sizes over caps. */
int bmn_hs_plan(const u32 w[8], struct bmn_hs *h);

/* Fill the 0x174-byte init block at h->pool_va. */
void bmn_hs_block(struct bmn_hs *h, u32 w1, u32 w3);

/* Publish: SCRATCH0/1 = block iova (little-endian 64), SCRATCH7 = WAKE. */
void bmn_hs_publish(struct bmn_bus *asc, u64 pub);

/* Poll SCRATCH0/1/7 until SCRATCH0/1 != pub while SCRATCH7 = READY.
 * Returns the table iova or 0 on timeout; logs transitions via out. */
u64 bmn_hs_wait(struct bmn_bus *asc, u64 pub, unsigned int polls,
		bmn_puts_fn out, void *ctx);

#endif

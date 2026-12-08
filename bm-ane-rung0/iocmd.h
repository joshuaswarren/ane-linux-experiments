/* Rung-9 IO command channel (ane_h18_cmd_body + chan_poll): a command is
 * a 64-byte slot on the H2T "IO" ring — slot[0] = command-block iova
 * (bit0 clear hands it to the firmware), slot[1] and slot[2] = length —
 * then doorbell BIT(io.bit) at engine+0x18a4000. The answer sets bit0 of
 * slot[0], keeps slot[1], zeroes slot[2], echoes the u16 id at block +4
 * and puts the u16 ack at +6. Command blocks live in the pool surface
 * at +0x400, 0x100 bytes.
 *
 * While waiting the host services the SHAREDMALLOC type-1 ring
 * (MALLOC: hdr=0,size,mode -> answer iova|1 + doorbell; FREE: hdr=iova
 * -> answer 1 + doorbell) and acks the IPI pending word back at
 * engine+0x18b0000. */
#ifndef BMN_IOCMD_H
#define BMN_IOCMD_H

#include "types.h"
#include "bus.h"
#include "dump.h"
#include "chan.h"

#define CMD_POOL_OFF	0x400
#define CMD_BLOCK	0x100
#define ENG_DOORBELL	0x18a4000
#define ENG_IPI_PENDING	0x18ac000
#define ENG_IPI_ACK	0x18b0000

#define CSNE_START		0x00
#define CSNE_CONFIG_GET		0x03
#define CSNE_PRINT_ENABLE	0x04
#define CSNE_RESOURCE_INFO_GET	0x22
#define CSNE_MCACHE_SIZE_GET	0x26

struct bmn_iocmd {
	struct bmn_ring *io;
	u8 *cmd_va;
	u64 cmd_iova;
	u32 cmd_size;
	u32 cursor;
	/* SHAREDMALLOC service */
	struct bmn_ring *mal;
	u32 mal_cursor;
	u64 mal_bufs[16];		/* iovas granted, ordinal = idx+1 */
	u32 mal_bufs_n;
	u64 mal_bytes;
	u64 (*mal_alloc)(void *ctx, u64 size);	/* -> iova or 0 */
	void (*mal_free)(void *ctx, u64 iova);
	void *mal_ctx;
};

/* Pick the IO (type 0) and SHAREDMALLOC (type 1) rings out of the
 * parsed channel table; cmd block = pool + CMD_POOL_OFF. Returns -1
 * with no IO ring. */
int bmn_iocmd_init(struct bmn_iocmd *c, const struct bmn_chan *ch,
		   u8 *pool_va, u64 pool_iova);

/* Service the SHAREDMALLOC ring once. Returns 1 answered, 0 idle,
 * negative on a refused/bad request. */
int bmn_mal_service(struct bmn_bus *eng, struct bmn_iocmd *c);

/* One poll of the doorbell side: IPI ack, then mal service. */
void bmn_chan_poll(struct bmn_bus *eng, struct bmn_iocmd *c);

/* Send one command; returns 0 ok, -1 slot not owned, -2 bad len,
 * -3 timeout, -4 protocol mismatch, -5 firmware ack nonzero.
 * The reply block (cmd_va) is left for the caller to read. */
int bmn_iocmd(struct bmn_bus *eng, struct bmn_iocmd *c, u16 op, u32 len,
	      int arg_set, u32 arg, unsigned int polls, u16 *ack);

/* Same, with a command body: body_len bytes land at cmd + len -
 * body_len (the T6021 tail-copy rule — every body seen starts at +8).
 * arg_set/arg still write +8 first; a body covering +8 wins. */
int bmn_iocmd_body(struct bmn_bus *eng, struct bmn_iocmd *c, u16 op,
		   u32 len, int arg_set, u32 arg, const u8 *body,
		   u32 body_len, unsigned int polls, u16 *ack);

/* Swap the command block surface: program commands need 0x400 bytes
 * (ANE_H18_PROG_BLOCK), the rung-9 CSNE commands fit CMD_BLOCK. */
void bmn_iocmd_buf(struct bmn_iocmd *c, u8 *va, u64 iova, u32 size);

#endif

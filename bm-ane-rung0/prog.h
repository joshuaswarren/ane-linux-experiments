/* Rung-10 program submit (ane_h18 hs_prog): the T6021 wire format on
 * the rung-9 IO ring. LOAD_PROGRAM publishes nine 0x30-byte section
 * records at +8 (flags=1 @+0, sec id @+4, iova @+0x18, size @+0x20;
 * record index = sec id - 1), sends RES_NOID at +0x1b8 and reads the
 * program id back there. CREATE_PROCESS sends prog @+8 + NOID @+0xc,
 * reads the process id at +0xc. PROCEDURE_CALL carries prog @+8, proc
 * @+0xc, priority 2 @+0x18, cookie 0xADD0 @+0x20, count @+0x28 and one
 * 0x30-byte element per io buffer at +0x60 (flags=1 @+0, buffer id
 * @+4, type @+8 — 1 only for dir==1 outputs — iova @+0x18, size
 * @+0x20). The finish event arrives on the IO_T2H ring: cookie @+8,
 * prog @+0x10, proc @+0x14, state 1 @+0x1c. TERMINATE_PROCESS and
 * DESTROY_PROGRAM unwind, in that order.
 *
 * H18G kern split: when section 2 is larger than 0x4000 its first
 * 0x4000 stays in the sec-2 surface and the tail (HWX __KERN_0) rides
 * its own surface; the sec-2 record then points at the kern surface
 * with size - 0x4000 (firmware BAR 8).
 *
 * Failure discipline (from the driver): a clean refusal after
 * LOAD_PROGRAM unwinds with DESTROY_PROGRAM; any unanswered command
 * ends the sequence with the surfaces unwound and the engine
 * quarantined — on M6 a stuck core is not proven clearable short of
 * reboot, so the rung treats a hang as boot-level destructive. */
#ifndef BMN_PROG_H
#define BMN_PROG_H

#include "types.h"
#include "bus.h"
#include "iocmd.h"
#include "chan.h"

#define PROG_CMD_LOAD		0x200
#define PROG_CMD_DESTROY	0x201
#define PROG_CMD_CREATE		0x202
#define PROG_CMD_TERMINATE	0x203
#define PROG_CMD_CALL		0x204

#define PROG_LOAD_LEN	0x1c0
#define PROG_LOAD_RES	0x1b8	/* NOID sent, program id returned */
#define PROG_NOID	0xffffffffu
#define PROG_CREATE_LEN	0x10
#define PROG_TERM_LEN	0x10
#define PROG_DESTROY_LEN 0x0c
#define PROG_CALL_BASE	0x60
#define PROG_CALL_ELEM	0x30
#define PROG_SEC_REC	0x30
#define PROG_SEC_COUNT	9
#define PROG_KERN_SPLIT	0x4000
#define PROG_COOKIE	0xADD0ULL
#define PROG_PRIORITY	2
#define PROG_BLOCK	0x400

#define ANEP_MAGIC	0x50454e41	/* 'ANEP' */
#define ANEP_VERSION	1
#define ANEP_MAX_SECS	9
#define ANEP_MAX_IO	8

struct bmn_prog_sec {		/* a resolved section surface */
	u32 id;			/* 1..9 */
	u64 iova;
	u64 size;
};

struct bmn_prog_io {		/* a resolved io surface */
	u32 id;
	u32 dir;		/* 0 in, 1 out, 2 scratch */
	u64 iova;
	u64 size;
};

struct bmn_anep_sec { u32 id; u64 size, off; };
struct bmn_anep_io { u32 id, dir; u64 size, doff, dsize; };
struct bmn_anep {
	u32 nsec, nio;
	struct bmn_anep_sec sec[ANEP_MAX_SECS];
	struct bmn_anep_io io[ANEP_MAX_IO];
};

/* Parse an ANEP pack header + records (bounds-checked against n).
 * Returns 0 or -1 with *why set. */
int bmn_anep_parse(const u8 *d, u32 n, struct bmn_anep *p,
		   const char **why);

/* Resolved surfaces for one pack, ready for the command builders. */
struct bmn_prog_surfaces {
	u32 nsec, nio;
	struct bmn_prog_sec sec[ANEP_MAX_SECS];
	u8 *sec_va[ANEP_MAX_SECS];
	u64 kern_iova;		/* 0 when sec 2 needs no split */
	u8 *kern_va;
	struct bmn_prog_io io[ANEP_MAX_IO];
	u8 *io_va[ANEP_MAX_IO];
};

/* Stage one parsed pack into surfaces: alloc(ctx, bytes, align, &iova)
 * hands out a CPU-va + iova pair per surface (0 = fail). Section bytes
 * copy verbatim at 16 KiB alignment; when text_const_off is set the
 * first 0x4000 of section 2 also lands in section 3 at that offset
 * (the matvec program's prog_text_const = 0x280, 8-aligned, and the
 * sec-3 surface grows to 32 KiB). When section 2 exceeds 0x4000 the
 * tail copies to a kern surface — s->kern_iova feeds bmn_prog_load.
 * io records with dsize copy their embedded payload. Returns 0 or
 * -1/-2 with *why set. */
int bmn_prog_stage(const struct bmn_anep *p, const u8 *pack, u32 pack_n,
		   u8 *(*alloc)(void *ctx, u64 size, u64 align, u64 *iova),
		   void *ctx, u32 text_const_off,
		   struct bmn_prog_surfaces *s, const char **why);

/* LOAD_PROGRAM: kern_iova != 0 splits sec id 2 over 0x4000.
 * Returns 0 with *prog_out set, or the bmn_iocmd code; -6 when the
 * firmware left RES_NOID. */
int bmn_prog_load(struct bmn_bus *eng, struct bmn_iocmd *c,
		  const struct bmn_prog_sec *secs, int nsec,
		  u64 kern_iova, unsigned int polls, u32 *prog_out);

/* CREATE_PROCESS -> *proc_out (same refusal codes). */
int bmn_prog_create(struct bmn_bus *eng, struct bmn_iocmd *c, u32 prog,
		    unsigned int polls, u32 *proc_out);

/* PROCEDURE_CALL: one element per io record. */
int bmn_prog_call(struct bmn_bus *eng, struct bmn_iocmd *c, u32 prog,
		  u32 proc, const struct bmn_prog_io *ios, int nio,
		  unsigned int polls);

int bmn_prog_terminate(struct bmn_bus *eng, struct bmn_iocmd *c,
		       u32 prog, u32 proc, unsigned int polls);
int bmn_prog_destroy(struct bmn_bus *eng, struct bmn_iocmd *c, u32 prog,
		     unsigned int polls);

/* The IO_T2H ring of a parsed channel table, or NULL. */
const struct bmn_ring *bmn_prog_t2h_ring(const struct bmn_chan *ch);

/* Drain published IO_T2H slots once: each event resolves to a CPU
 * pointer through resolve(ctx, iova, len) (NULL = unread, still given
 * back); a finish event for (prog, proc) sets *finished. Slots are
 * returned with hdr|1 + doorbell. Returns slots taken. */
int bmn_prog_t2h(struct bmn_bus *eng, const struct bmn_ring *r,
		 u32 *cursor, u8 *(*resolve)(void *ctx, u64 iova, u32 len),
		 void *ctx, u32 prog, u32 proc, int *finished);

/* Wait for the finish event, polling + servicing channels. Returns 0,
 * -3 timeout, -4 no IO_T2H ring. */
int bmn_prog_wait_fin(struct bmn_bus *eng, struct bmn_iocmd *c,
		      const struct bmn_chan *ch, u32 prog, u32 proc,
		      u8 *(*resolve)(void *, u64, u32), void *ctx,
		      unsigned int polls);

/* The whole sequence with the driver's unwind discipline:
 * LOAD -> CREATE -> CALL -> wait fin -> TERMINATE -> DESTROY.
 * A failure after LOAD destroys; a failure after CREATE terminates
 * then destroys. Returns 0, or -0x10/-0x20/-0x30/-0x40 + the failing
 * command's code for load/create/call/wait; a failed unwind subtracts
 * 1 more; -0x5x means the unwind itself failed. */
int bmn_prog_run(struct bmn_bus *eng, struct bmn_iocmd *c,
		 const struct bmn_chan *ch,
		 const struct bmn_prog_sec *secs, int nsec, u64 kern_iova,
		 const struct bmn_prog_io *ios, int nio,
		 u8 *(*resolve)(void *, u64, u32), void *ctx,
		 unsigned int polls, u32 *prog_out, u32 *proc_out);

#endif

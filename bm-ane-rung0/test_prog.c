/* test_prog.c — host: the rung-10 program sequence, firmware answers
 * on doorbell and posts the finish event on IO_T2H. */
#include <stdio.h>
#include <string.h>
#include "prog.h"
#include "hs.h"

#define POOL_IOVA 0x2000000
#define SURF	0x10000
static u8 pool[SURF];
#define PBLOCK_OFF	0x8000		/* prog block va/iova offset */
#define EV_OFF		0x9000		/* finish event block */

static struct bmn_chan ch;
static int answer_on_bell;		/* 0 none, 1 ok, 2 ack!=0 on load */
static u32 dbell_wr[16]; static int ndbell;
static u16 ops[16]; static int nops;
static u8 seen_load[0x1c0], seen_call[0x60 + 8 * 0x30];
static u32 seen_call_len;

static u32 get32(const u8 *b, u32 off)
{
	return (u32)b[off] | ((u32)b[off + 1] << 8) |
	       ((u32)b[off + 2] << 16) | ((u32)b[off + 3] << 24);
}

static u64 get64(const u8 *b, u32 off)
{
	return (u64)get32(b, off) | ((u64)get32(b, off + 4) << 32);
}

static void put32h(u8 *b, u32 off, u32 v)
{
	b[off] = v & 0xff; b[off + 1] = v >> 8;
	b[off + 2] = v >> 16; b[off + 3] = v >> 24;
}
static void put64h(u8 *b, u32 off, u64 v)
{
	put32h(b, off, (u32)v); put32h(b, off + 4, (u32)(v >> 32));
}

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b; (void)off;
	return 0;			/* IPI pending: nothing */
}

static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b;
	if (off == ENG_DOORBELL) {
		u64 *s, *t;
		u8 *cmd = pool + PBLOCK_OFF;
		u16 op;
		int i;

		if (ndbell < 16)
			dbell_wr[ndbell] = v;
		ndbell++;
		if (v == (1u << 12))
			return;		/* T2H give-back doorbell */
		if (!answer_on_bell || v != (1u << 5))
			return;
		s = (u64 *)(pool + 0x3000);
		for (i = 0; i < 4; i++)
			if (s[i * 8] == (POOL_IOVA + PBLOCK_OFF))
				break;
		if (i == 4)
			return;
		op = (u16)(cmd[4] | (cmd[5] << 8));
		if (nops < 16)
			ops[nops] = op;
		nops++;
		if (op == PROG_CMD_LOAD) {
			memcpy(seen_load, cmd, 0x1c0);
			put32h(cmd, 0x1b8, 7);		/* program id */
			if (answer_on_bell == 2)
				cmd[6] = 9;		/* refused */
		} else if (op == PROG_CMD_CREATE) {
			put32h(cmd, 0xc, 9);		/* process id */
		} else if (op == PROG_CMD_CALL) {
			u64 *slot;

			seen_call_len = (u32)s[i * 8 + 1];
			memcpy(seen_call, cmd, sizeof(seen_call));
			/* post the finish event on IO_T2H */
			put64h(pool, EV_OFF + 8, PROG_COOKIE);
			put32h(pool, EV_OFF + 0x10, get32(cmd, 8));
			put32h(pool, EV_OFF + 0x14, get32(cmd, 0xc));
			put32h(pool, EV_OFF + 0x1c, 1);
			t = (u64 *)(pool + 0x7000);
			slot = t;
			slot[0] = POOL_IOVA + EV_OFF;
			slot[1] = 0x28;
		}
		s += i * 8;
		s[2] = 0;
		s[0] |= 1;
	}
}

static u8 *resolve(void *ctx, u64 iova, u32 len)
{
	(void)ctx; (void)len;
	if (iova >= POOL_IOVA && iova < POOL_IOVA + SURF)
		return pool + (iova - POOL_IOVA);
	return 0;
}

static u8 stage_arena[0x40000];
static u8 *staged_alloc(void *c, u64 size, u64 al, u64 *io)
{
	u8 *va = stage_arena + *(u32 *)c;

	*io = 0x40000000 + *(u32 *)c;
	*(u32 *)c += (u32)size;
	(void)al;
	return va;
}

static u64 mal_alloc(void *ctx, u64 size)
{
	(void)ctx; (void)size;
	return 0;
}
static void mal_free(void *ctx, u64 iova)
{
	(void)ctx; (void)iova;
}

static void mksurf(void)
{
	memset(pool, 0, sizeof(pool));
	memset(&ch, 0, sizeof(ch));
	memcpy(ch.names[0], "IO", 3);
	ch.rings[0] = (struct bmn_ring){ pool + 0x3000, 0x203000, 4, 5, 0 };
	memcpy(ch.names[1], "SHAREDMALLOC", 13);
	ch.rings[1] = (struct bmn_ring){ pool + 0x5000, 0x205000, 8, 9, 1 };
	memcpy(ch.names[2], "IO_T2H", 7);
	ch.rings[2] = (struct bmn_ring){ pool + 0x7000, 0x207000, 4, 12, 1 };
	for (int i = 0; i < 4; i++)
		pool[0x3000 + i * CH_SLOT] = 1;		/* H2T host-owned */
	answer_on_bell = 0; ndbell = 0; nops = 0;
	memset(seen_load, 0, sizeof(seen_load));
	memset(seen_call, 0, sizeof(seen_call));
	seen_call_len = 0;
}

static u8 anep_pack[0x400];
static void mkpack(void)
{
	memset(anep_pack, 0, sizeof(anep_pack));
	put32h(anep_pack, 0, ANEP_MAGIC);
	put32h(anep_pack, 4, ANEP_VERSION);
	put32h(anep_pack, 8, 2);			/* nsec */
	put32h(anep_pack, 12, 2);		/* nio */
	put64h(anep_pack, 16, 0x400);		/* file size */
	/* sec 1 @0x100 size 0x40; sec 2 @0x140 size 0x40 */
	put32h(anep_pack, 0x20, 1); put64h(anep_pack, 0x28, 0x40);
	put64h(anep_pack, 0x30, 0x100);
	put32h(anep_pack, 0x40, 2); put64h(anep_pack, 0x48, 0x40);
	put64h(anep_pack, 0x50, 0x140);
	/* io id 11 in @0x300 size 0x40 dsize 0x40; io id 12 out size 0x40 */
	put32h(anep_pack, 0x60, 11); put32h(anep_pack, 0x64, 0);
	put64h(anep_pack, 0x68, 0x40); put64h(anep_pack, 0x70, 0x300);
	put64h(anep_pack, 0x78, 0x40);
	put32h(anep_pack, 0x80, 12); put32h(anep_pack, 0x84, 1);
	put64h(anep_pack, 0x88, 0x40); put64h(anep_pack, 0x90, 0x340);
	put64h(anep_pack, 0x98, 0);
}

int main(void)
{
	struct bmn_bus eng = { cap_rd, cap_wr, 0, 0, 0 };
	struct bmn_iocmd c;
	struct bmn_anep p;
	const char *why = 0;
	u32 prog = 0, proc = 0;
	int bad = 0, rc;
	struct bmn_prog_sec secs[2];
	struct bmn_prog_io ios[2];

	/* ---- ANEP parse ---- */
	mkpack();
	if (bmn_anep_parse(anep_pack, sizeof(anep_pack), &p, &why)) {
		printf("FAIL parse: %s\n", why); bad++;
	}
	if (p.nsec != 2 || p.nio != 2 || p.sec[0].id != 1 ||
	    p.sec[1].size != 0x40 || p.io[1].dir != 1) {
		printf("FAIL parse fields\n"); bad++;
	}
	anep_pack[0] ^= 1;
	if (!bmn_anep_parse(anep_pack, sizeof(anep_pack), &p, &why)) {
		printf("FAIL bad magic accepted\n"); bad++;
	}
	anep_pack[0] ^= 1;
	put32h(anep_pack, 0x40, 1);		/* dup sec id */
	if (!bmn_anep_parse(anep_pack, sizeof(anep_pack), &p, &why)) {
		printf("FAIL dup id accepted\n"); bad++;
	}
	put32h(anep_pack, 0x40, 2);

	/* ---- surface staging: kern split + text const + io payloads ---- */
	{
		static u8 big[0x10000];
		u32 apos = 0;
		struct bmn_prog_surfaces sf;

		memset(big, 0, sizeof(big));
		put32h(big, 0, ANEP_MAGIC); put32h(big, 4, ANEP_VERSION);
		put32h(big, 8, 3); put32h(big, 12, 2);
		put64h(big, 16, 0x9c00);		/* fsize below */
		/* sec 1 @0x4000 size 0x40; sec 2 @0x4040 size 0x5000;
		 * sec 3 @0x9040 size 0x300 */
		put32h(big, 0x20, 1); put64h(big, 0x28, 0x40);
		put64h(big, 0x30, 0x4000);
		put32h(big, 0x40, 2); put64h(big, 0x48, 0x5000);
		put64h(big, 0x50, 0x4040);
		put32h(big, 0x60, 3); put64h(big, 0x68, 0x280);
		put64h(big, 0x70, 0x9040);
		put32h(big, 0x80, 21); put32h(big, 0x84, 0);
		put64h(big, 0x88, 0x40); put64h(big, 0x90, 0x9340);
		put64h(big, 0x98, 0x40);		/* dsize: embedded */
		/* io id 22 out @0x9380 size 0x40, no embedded payload */
		put32h(big, 0xa0, 22); put32h(big, 0xa4, 1);
		put64h(big, 0xa8, 0x40); put64h(big, 0xb0, 0x9380);
		put64h(big, 0xb8, 0);
		for (int i = 0; i < 0x40; i++)	/* marker bytes */
			big[0x4000 + i] = (u8)(0xa0 + i);
		for (u32 i = 0; i < 0x5000; i++)
			big[0x4040 + i] = (u8)(i & 0x7f);
		for (u32 i = 0; i < 0x280; i++)
			big[0x9040 + i] = 0x55;
		for (int i = 0; i < 0x40; i++)
			big[0x9340 + i] = (u8)(0xf0 - i);

		if (bmn_anep_parse(big, 0x9c00, &p, &why)) {
			printf("FAIL big parse: %s\n", why); bad++;
		}
		rc = bmn_prog_stage(&p, big, 0x9c00, staged_alloc,
				    &apos, 0x280, &sf, &why);
		if (rc) {
			printf("FAIL stage rc=%d %s\n", rc, why); bad++;
		}
		/* sec2 split: record carries full size; kern surface holds tail */
		if (!sf.kern_iova || !sf.kern_va) {
			printf("FAIL no kern surface\n"); bad++;
		} else {
			if (memcmp(sf.kern_va, big + 0x4040 + 0x4000, 0x1000)) {
				printf("FAIL kern bytes\n"); bad++;
			}
		}
		/* full sec2 copy still lands in its own surface */
		if (sf.sec_va[1] && memcmp(sf.sec_va[1], big + 0x4040, 0x5000)) {
			printf("FAIL sec2 surface\n"); bad++;
		}
		/* text const: first 0x4000 of sec2 at sec3+0x280 */
		if (sf.sec_va[2] &&
		    memcmp(sf.sec_va[2] + 0x280, big + 0x4040, 0x4000)) {
			printf("FAIL text const\n"); bad++;
		}
		/* embedded io payload copied */
		if (sf.io_va[0] && memcmp(sf.io_va[0], big + 0x9340, 0x40)) {
			printf("FAIL io payload\n"); bad++;
		}
		/* dir==1 surface with no payload carries the 0x5a
		 * sentinel so an unwritten buffer is falsifiable */
		if (sf.io_va[1]) {
			u32 i;
			for (i = 0; i < sf.io[1].size; i++)
				if (sf.io_va[1][i] != 0x5a) {
					printf("FAIL sentinel byte %u\n", i); bad++;
					break;
				}
		} else {
			printf("FAIL no io1 surface\n"); bad++;
		}
		/* sec-3 surface grew to the 32K region */
		if (apos < 0x8000) {
			printf("FAIL sec3 region apos=%x\n", apos); bad++;
		}
	}

	/* ---- full sequence ---- */
	mksurf();
	if (bmn_iocmd_init(&c, &ch, pool, POOL_IOVA)) {
		printf("FAIL init\n"); bad++;
	}
	bmn_iocmd_buf(&c, pool + PBLOCK_OFF, POOL_IOVA + PBLOCK_OFF,
		      PROG_BLOCK);
	c.mal_alloc = mal_alloc; c.mal_free = mal_free;

	secs[0] = (struct bmn_prog_sec){ 1, 0x40010000, 0x40 };
	secs[1] = (struct bmn_prog_sec){ 2, 0x40020000, 0x6000 };
	ios[0] = (struct bmn_prog_io){ 11, 0, 0x40100000, 0x40 };
	ios[1] = (struct bmn_prog_io){ 12, 1, 0x40200000, 0x40 };

	answer_on_bell = 1; ndbell = 0; nops = 0;
	rc = bmn_prog_run(&eng, &c, &ch, secs, 2, 0x30010000, ios, 2,
			  resolve, 0, 200, &prog, &proc);
	if (rc) {
		printf("FAIL run rc=%d\n", rc); bad++;
	}
	if (prog != 7 || proc != 9) {
		printf("FAIL ids prog=%u proc=%u\n", prog, proc); bad++;
	}
	/* order: LOAD, CREATE, CALL, TERMINATE, DESTROY */
	{
		static const u16 want[5] = { 0x200, 0x202, 0x204, 0x203, 0x201 };
		int ok = nops == 5;
		for (int i = 0; i < 5 && i < nops; i++)
			ok &= ops[i] == want[i];
		if (!ok) {
			printf("FAIL order nops=%d:", nops);
			for (int i = 0; i < nops && i < 16; i++)
				printf(" %x", ops[i]);
			printf("\n"); bad++;
		}
	}
	/* LOAD block: NOID sent, rec idx = id-1, kern split on sec 2 */
	if (get32(seen_load, 0x1b8) != PROG_NOID) {
		printf("FAIL NOID sent\n"); bad++;
	}
	{
		const u8 *r1 = seen_load + 8;		/* sec 1 */
		const u8 *r2 = seen_load + 8 + 0x30;	/* sec 2 */
		if (get32(r1, 0) != 1 || get32(r1, 4) != 1 ||
		    get64(r1, 0x18) != 0x40010000 || get64(r1, 0x20) != 0x40) {
			printf("FAIL sec1 rec\n"); bad++;
		}
		if (get32(r2, 0) != 1 || get32(r2, 4) != 2 ||
		    get64(r2, 0x18) != 0x30010000 ||
		    get64(r2, 0x20) != 0x2000) {
			printf("FAIL sec2 kern split iova=%llx size=%llx\n",
			       (unsigned long long)get64(r2, 0x18),
			       (unsigned long long)get64(r2, 0x20)); bad++;
		}
	}
	/* CALL block: prog, proc, prio 2, cookie, count, element types */
	if (seen_call_len != 0x60 + 2 * 0x30 ||
	    get32(seen_call, 8) != 7 || get32(seen_call, 0xc) != 9 ||
	    get32(seen_call, 0x18) != 2 ||
	    get64(seen_call, 0x20) != PROG_COOKIE ||
	    get32(seen_call, 0x28) != 2) {
		printf("FAIL call hdr len=%x\n", seen_call_len); bad++;
	}
	{
		const u8 *e0 = seen_call + 0x60, *e1 = seen_call + 0x60 + 0x30;
		if (get32(e0, 0) != 1 || get32(e0, 4) != 11 ||
		    get32(e0, 8) != 0 || get64(e0, 0x18) != 0x40100000) {
			printf("FAIL elem0\n"); bad++;
		}
		if (get32(e1, 0) != 1 || get32(e1, 4) != 12 ||
		    get32(e1, 8) != 1 || get64(e1, 0x18) != 0x40200000) {
			printf("FAIL elem1\n"); bad++;
		}
	}
	/* the T2H slot was given back (hdr|1) */
	if ((((u64 *)(pool + 0x7000))[0] & 1) == 0) {
		printf("FAIL t2h give-back\n"); bad++;
	}

	/* ---- refusal unwind: LOAD refused -> DESTROY, no CREATE ---- */
	mksurf();
	if (bmn_iocmd_init(&c, &ch, pool, POOL_IOVA)) {
		printf("FAIL init2\n"); bad++;
	}
	bmn_iocmd_buf(&c, pool + PBLOCK_OFF, POOL_IOVA + PBLOCK_OFF,
		      PROG_BLOCK);
	c.mal_alloc = mal_alloc; c.mal_free = mal_free;
	answer_on_bell = 2; nops = 0;
	rc = bmn_prog_run(&eng, &c, &ch, secs, 2, 0x30010000, ios, 2,
			  resolve, 0, 200, &prog, &proc);
	if (rc != -0x10 - 5) {
		printf("FAIL refused rc=%d\n", rc); bad++;
	}
	if (nops != 1) {
		printf("FAIL refused order nops=%d\n", nops); bad++;
	}

	printf(bad ? "test_prog: %d FAIL\n" : "test_prog: ok\n", bad);
	return bad ? 1 : 0;
}

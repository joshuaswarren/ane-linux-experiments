/* Rung-10 program submit — the T6021 wire format on the IO ring. */
#include "prog.h"

static void bmn_z(void *p, u32 n)
{
	u8 *b = p;
	u32 i;

	for (i = 0; i < n; i++)
		b[i] = 0;
}

static void put32(u8 *b, u32 off, u32 v)
{
	b[off] = v & 0xff; b[off + 1] = v >> 8;
	b[off + 2] = v >> 16; b[off + 3] = v >> 24;
}

static void put64(u8 *b, u32 off, u64 v)
{
	put32(b, off, (u32)v);
	put32(b, off + 4, (u32)(v >> 32));
}

static u32 get32(const u8 *b, u32 off)
{
	return (u32)b[off] | ((u32)b[off + 1] << 8) |
	       ((u32)b[off + 2] << 16) | ((u32)b[off + 3] << 24);
}

static u64 get64(const u8 *b, u32 off)
{
	return (u64)get32(b, off) | ((u64)get32(b, off + 4) << 32);
}

/* ---------- ANEP pack parsing (ane_h18_prog_parse) ---------- */

int bmn_anep_parse(const u8 *d, u32 n, struct bmn_anep *p,
		   const char **why)
{
	u32 magic, version, nsec, nio, i, j;
	u64 fsize, pos;

	bmn_z(p, sizeof(*p));
	if (n < 0x20) {
		*why = "file shorter than its header";
		return -1;
	}
	magic = get32(d, 0); version = get32(d, 4);
	nsec = get32(d, 8); nio = get32(d, 12);
	fsize = get64(d, 16);
	if (magic != ANEP_MAGIC || version != ANEP_VERSION) {
		*why = "not an ANEP version 1 file";
		return -1;
	}
	if (fsize != n) {
		*why = "the size in the header is not the file size";
		return -1;
	}
	if (!nsec || nsec > ANEP_MAX_SECS || !nio || nio > ANEP_MAX_IO) {
		*why = "section or buffer count out of range";
		return -1;
	}
	pos = 0x20 + (u64)(nsec + nio) * 0x20;
	if (pos > n) {
		*why = "the record tables do not fit in the file";
		return -1;
	}
	p->nsec = nsec;
	p->nio = nio;
	for (i = 0; i < nsec; i++) {
		const u8 *r = d + 0x20 + (u32)i * 0x20;
		u64 size, off;
		u32 id;

		id = get32(r, 0); size = get64(r, 8); off = get64(r, 16);
		if (!id || id > ANEP_MAX_SECS || !size || (off & 15) ||
		    off < pos || off > n || size > n - off) {
			*why = "a section record is out of range";
			return -1;
		}
		for (j = 0; j < i; j++)
			if (p->sec[j].id == id) {
				*why = "two sections with the same id";
				return -1;
			}
		p->sec[i].id = id;
		p->sec[i].size = size;
		p->sec[i].off = off;
	}
	for (i = 0; i < nio; i++) {
		const u8 *r = d + 0x20 + (u32)(nsec + i) * 0x20;
		u64 size, doff, dsize;
		u32 id, dir;

		id = get32(r, 0); dir = get32(r, 4);
		size = get64(r, 8); doff = get64(r, 16); dsize = get64(r, 24);
		if (dir > 2 || !size || dsize > size ||
		    (dsize && (doff > n || dsize > n - doff))) {
			*why = "a buffer record is out of range";
			return -1;
		}
		for (j = 0; j < i; j++)
			if (p->io[j].id == id) {
				*why = "two buffers with the same id";
				return -1;
			}
		p->io[i].id = id;
		p->io[i].dir = dir;
		p->io[i].size = size;
		p->io[i].doff = doff;
		p->io[i].dsize = dsize;
	}
	return 0;
}

/* ---------- surface staging (ane_h18_prog_run's alloc+copy half) ---------- */

static u64 align_up(u64 v, u64 a)
{
	return (v + a - 1) & ~(a - 1);
}

static void bcpy(u8 *d, const u8 *s, u64 n)
{
	u64 i;

	for (i = 0; i < n; i++)
		d[i] = s[i];
}

int bmn_prog_stage(const struct bmn_anep *p, const u8 *pack, u32 pack_n,
		   u8 *(*alloc)(void *ctx, u64 size, u64 align, u64 *iova),
		   void *ctx, u32 text_const_off,
		   struct bmn_prog_surfaces *s, const char **why)
{
	u32 i;
	int s2 = -1, s3 = -1;

	(void)pack_n;
	bmn_z(s, sizeof(*s));
	s->nsec = p->nsec;
	s->nio = p->nio;
	for (i = 0; i < p->nsec; i++) {
		u64 bytes;

		if (p->sec[i].id == 2)
			s2 = (int)i;
		if (p->sec[i].id == 3)
			s3 = (int)i;
		bytes = align_up(p->sec[i].size, 0x10000);
		if (text_const_off && p->sec[i].id == 3)
			bytes = align_up(p->sec[i].size, 0x8000);
		s->sec_va[i] = alloc(ctx, bytes, 0x10000,
				     &s->sec[i].iova);
		if (!s->sec_va[i]) {
			*why = "a section surface could not be allocated";
			return -2;
		}
		s->sec[i].id = p->sec[i].id;
		s->sec[i].size = p->sec[i].size;
		bcpy(s->sec_va[i], pack + p->sec[i].off, p->sec[i].size);
	}
	if (text_const_off) {
		if (s2 < 0 || s3 < 0 || p->sec[s2].size < PROG_KERN_SPLIT ||
		    (text_const_off & 7) ||
		    text_const_off + PROG_KERN_SPLIT > 0x8000 ||
		    p->sec[s3].size > text_const_off) {
			*why = "the text-const copy does not fit the pack";
			return -1;
		}
		bcpy(s->sec_va[s3] + text_const_off,
		     pack + p->sec[s2].off, PROG_KERN_SPLIT);
	}
	if (s2 >= 0 && p->sec[s2].size > PROG_KERN_SPLIT) {
		u64 ksz = p->sec[s2].size - PROG_KERN_SPLIT;

		s->kern_va = alloc(ctx, align_up(ksz, 0x10000), 0x10000,
				   &s->kern_iova);
		if (!s->kern_va) {
			*why = "the kern surface could not be allocated";
			return -2;
		}
		bcpy(s->kern_va, pack + p->sec[s2].off + PROG_KERN_SPLIT,
		     ksz);
	}
	for (i = 0; i < p->nio; i++) {
		s->io_va[i] = alloc(ctx, align_up(p->io[i].size, 0x10000),
				    0x10000, &s->io[i].iova);
		if (!s->io_va[i]) {
			*why = "an io surface could not be allocated";
			return -2;
		}
		s->io[i].id = p->io[i].id;
		s->io[i].dir = p->io[i].dir;
		s->io[i].size = p->io[i].size;
		if (p->io[i].dsize)
			bcpy(s->io_va[i], pack + p->io[i].doff,
			     p->io[i].dsize);
		else if (p->io[i].dir == 1) {
			u64 n;
			for (n = 0; n < p->io[i].size; n++)
				s->io_va[i][n] = 0x5a;
		}
	}
	return 0;
}

/* ---------- commands ---------- */

int bmn_prog_load(struct bmn_bus *eng, struct bmn_iocmd *c,
		  const struct bmn_prog_sec *secs, int nsec,
		  u64 kern_iova, unsigned int polls, u32 *prog_out)
{
	u8 blk[PROG_LOAD_LEN];
	u16 ack = 0;
	int i, rc;

	bmn_z(blk, sizeof(blk));
	for (i = 0; i < nsec; i++) {
		u8 *r = blk + 8 + (u32)(secs[i].id - 1) * PROG_SEC_REC;
		u64 iova = secs[i].iova, size = secs[i].size;

		if (!secs[i].id || secs[i].id > PROG_SEC_COUNT)
			return -2;
		if (kern_iova && secs[i].id == 2 && size > PROG_KERN_SPLIT) {
			iova = kern_iova;
			size -= PROG_KERN_SPLIT;
		}
		put32(r, 0, 1);
		put32(r, 4, secs[i].id);
		put64(r, 0x18, iova);
		put64(r, 0x20, size);
	}
	put32(blk, PROG_LOAD_RES, PROG_NOID);
	rc = bmn_iocmd_body(eng, c, PROG_CMD_LOAD, PROG_LOAD_LEN, 0, 0,
			    blk + 8, PROG_LOAD_LEN - 8, polls, &ack);
	if (rc)
		return rc;
	*prog_out = get32(c->cmd_va, PROG_LOAD_RES);
	return *prog_out == PROG_NOID ? -6 : 0;
}

int bmn_prog_create(struct bmn_bus *eng, struct bmn_iocmd *c, u32 prog,
		    unsigned int polls, u32 *proc_out)
{
	u8 blk[8];
	u16 ack = 0;
	int rc;

	put32(blk, 0, prog);
	put32(blk, 4, PROG_NOID);
	rc = bmn_iocmd_body(eng, c, PROG_CMD_CREATE, PROG_CREATE_LEN, 0,
			    0, blk, sizeof(blk), polls, &ack);
	if (rc)
		return rc;
	*proc_out = get32(c->cmd_va, 0xc);
	return *proc_out == PROG_NOID ? -6 : 0;
}

int bmn_prog_call(struct bmn_bus *eng, struct bmn_iocmd *c, u32 prog,
		  u32 proc, const struct bmn_prog_io *ios, int nio,
		  unsigned int polls)
{
	u8 blk[PROG_CALL_BASE + ANEP_MAX_IO * PROG_CALL_ELEM];
	u16 ack = 0;
	u32 len;
	int i;

	if (nio < 1 || nio > ANEP_MAX_IO)
		return -2;
	len = PROG_CALL_BASE + (u32)nio * PROG_CALL_ELEM;
	bmn_z(blk, sizeof(blk));
	put32(blk, 8, prog);
	put32(blk, 0xc, proc);
	put32(blk, 0x18, PROG_PRIORITY);
	put64(blk, 0x20, PROG_COOKIE);
	put32(blk, 0x28, (u32)nio);
	for (i = 0; i < nio; i++) {
		u8 *r = blk + PROG_CALL_BASE + (u32)i * PROG_CALL_ELEM;

		put32(r, 0, 1);
		put32(r, 4, ios[i].id);
		put32(r, 8, ios[i].dir == 1 ? 1 : 0);
		put64(r, 0x18, ios[i].iova);
		put64(r, 0x20, ios[i].size);
	}
	return bmn_iocmd_body(eng, c, PROG_CMD_CALL, len, 0, 0,
			    blk + 8, len - 8, polls, &ack);
}

int bmn_prog_terminate(struct bmn_bus *eng, struct bmn_iocmd *c,
		       u32 prog, u32 proc, unsigned int polls)
{
	u8 blk[8];
	u16 ack = 0;

	put32(blk, 0, prog);
	put32(blk, 4, proc);
	return bmn_iocmd_body(eng, c, PROG_CMD_TERMINATE, PROG_TERM_LEN,
			      0, 0, blk, sizeof(blk), polls, &ack);
}

int bmn_prog_destroy(struct bmn_bus *eng, struct bmn_iocmd *c, u32 prog,
		     unsigned int polls)
{
	u8 blk[4];
	u16 ack = 0;

	put32(blk, 0, prog);
	return bmn_iocmd_body(eng, c, PROG_CMD_DESTROY, PROG_DESTROY_LEN,
			      0, 0, blk, sizeof(blk), polls, &ack);
}

/* ---------- the IO_T2H finish event ---------- */

static int name_is(const char *n, const char *m)
{
	int i = 0;

	while (m[i] && n[i] == m[i])
		i++;
	return !m[i] && !n[i];
}

const struct bmn_ring *bmn_prog_t2h_ring(const struct bmn_chan *ch)
{
	int i;

	for (i = 0; i < CH_COUNT; i++)
		if (ch->rings[i].base && ch->rings[i].type == 1 &&
		    name_is(ch->names[i], "IO_T2H"))
			return &ch->rings[i];
	return 0;
}

static int ev_is_fin(const u8 *ev, u32 len, u32 prog, u32 proc)
{
	if (len < 0x20 || len > 0x1000)
		return 0;
	if (get64(ev, 8) != PROG_COOKIE || get32(ev, 0x1c) != 1)
		return 0;
	if (prog != PROG_NOID &&
	    (get32(ev, 0x10) != prog || get32(ev, 0x14) != proc))
		return 0;
	return 1;
}

int bmn_prog_t2h(struct bmn_bus *eng, const struct bmn_ring *r,
		 u32 *cursor, u8 *(*resolve)(void *ctx, u64 iova, u32 len),
		 void *ctx, u32 prog, u32 proc, int *finished)
{
	u32 n = 0;

	if (!r)
		return 0;
	while (n < r->slots) {
		u64 *slot = (u64 *)(r->base + (u64)*cursor * CH_SLOT);
		u64 hdr = slot[0], len;
		const u8 *ev;

		if ((hdr & 1) || !hdr)
			break;
		len = slot[1];
		ev = resolve ? resolve(ctx, hdr, (u32)len) : 0;
		if (ev && ev_is_fin(ev, (u32)len, prog, proc))
			*finished = 1;
		slot[0] = hdr | 1;
#ifdef __aarch64__
		asm volatile("dmb sy" ::: "memory");
#else
		__sync_synchronize();
#endif
		bmn_wr(eng, ENG_DOORBELL, 1u << r->bit);
		*cursor = (*cursor + 1) % r->slots;
		n++;
	}
	return (int)n;
}

int bmn_prog_wait_fin(struct bmn_bus *eng, struct bmn_iocmd *c,
		      const struct bmn_chan *ch, u32 prog, u32 proc,
		      u8 *(*resolve)(void *, u64, u32), void *ctx,
		      unsigned int polls)
{
	const struct bmn_ring *r = bmn_prog_t2h_ring(ch);
	u32 cursor = 0;
	int fin = 0;

	if (!r)
		return -4;
	while (polls-- && !fin) {
		bmn_chan_poll(eng, c);
		bmn_prog_t2h(eng, r, &cursor, resolve, ctx, prog, proc, &fin);
	}
	return fin ? 0 : -3;
}

/* ---------- the sequence ---------- */

int bmn_prog_run(struct bmn_bus *eng, struct bmn_iocmd *c,
		 const struct bmn_chan *ch,
		 const struct bmn_prog_sec *secs, int nsec, u64 kern_iova,
		 const struct bmn_prog_io *ios, int nio,
		 u8 *(*resolve)(void *, u64, u32), void *ctx,
		 unsigned int polls, u32 *prog_out, u32 *proc_out)
{
	u32 prog = PROG_NOID, proc = PROG_NOID;
	int rc;

	rc = bmn_prog_load(eng, c, secs, nsec, kern_iova, polls, &prog);
	if (rc)
		return -0x10 + rc;
	rc = bmn_prog_create(eng, c, prog, polls, &proc);
	if (rc) {
		bmn_prog_destroy(eng, c, prog, polls);
		return -0x20 + rc;
	}
	rc = bmn_prog_call(eng, c, prog, proc, ios, nio, polls);
	if (!rc) {
		rc = bmn_prog_wait_fin(eng, c, ch, prog, proc, resolve, ctx,
				       polls);
		if (rc)
			rc = -0x40 + rc;
	} else {
		rc = -0x30 + rc;
	}
	{
		int urc = bmn_prog_terminate(eng, c, prog, proc, polls);
		int drc = bmn_prog_destroy(eng, c, prog, polls);

		if (rc)
			return rc - (urc || drc);
		if (urc || drc)
			return -0x50 + (urc ? urc : drc);
	}
	if (prog_out)
		*prog_out = prog;
	if (proc_out)
		*proc_out = proc;
	return 0;
}

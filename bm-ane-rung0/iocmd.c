/* Rung-9 IO command channel. */
#include "iocmd.h"

static u64 *slot_of(struct bmn_ring *r, u32 i)
{
	return (u64 *)(r->base + (u64)i * CH_SLOT);
}

static void put_u16(u8 *b, u32 off, u16 v)
{
	b[off] = v & 0xff;
	b[off + 1] = v >> 8;
}

static void put_u32(u8 *b, u32 off, u32 v)
{
	b[off] = v & 0xff; b[off + 1] = v >> 8;
	b[off + 2] = v >> 16; b[off + 3] = v >> 24;
}

static u16 get_u16(const u8 *b, u32 off)
{
	return (u16)b[off] | ((u16)b[off + 1] << 8);
}

static int name_is(const char *n, const char *m)
{
	int i = 0;

	while (m[i] && n[i] == m[i])
		i++;
	return !m[i] && !n[i];
}

int bmn_iocmd_init(struct bmn_iocmd *c, const struct bmn_chan *ch,
		   u8 *pool_va, u64 pool_iova)
{
	c->io = 0;
	c->mal = 0;
	for (int i = 0; i < CH_COUNT; i++) {
		if (!c->io && !ch->rings[i].type &&
		    name_is(ch->names[i], "IO"))
			c->io = (struct bmn_ring *)&ch->rings[i];
		if (!c->mal && ch->rings[i].type == 1 &&
		    name_is(ch->names[i], "SHAREDMALLOC"))
			c->mal = (struct bmn_ring *)&ch->rings[i];
	}
	if (!c->io)
		return -1;
	c->cmd_va = pool_va + CMD_POOL_OFF;
	c->cmd_iova = pool_iova + CMD_POOL_OFF;
	c->cmd_size = CMD_BLOCK;
	c->cursor = 0;
	c->mal_cursor = 0;
	c->mal_bufs_n = 0;
	c->mal_bytes = 0;
	return 0;
}

int bmn_mal_service(struct bmn_bus *eng, struct bmn_iocmd *c)
{
	u64 *slot, hdr, size, iova;
	u32 i;

	if (!c->mal || !c->mal_alloc)
		return 0;
	slot = slot_of(c->mal, c->mal_cursor);
	hdr = slot[0];
	if (hdr & 1)
		return 0;
	size = slot[1];
	if (!hdr) {			/* MALLOC */
		for (i = 0; i < c->mal_bufs_n && c->mal_bufs[i]; i++)
			;
		if (i >= 16 || !size || size % 0x4000 ||
		    c->mal_bytes + size > 0x4000000)
			return -1;
		iova = c->mal_alloc(c->mal_ctx, size);
		if (!iova)
			return -2;
		if (i == c->mal_bufs_n)
			c->mal_bufs_n++;
		c->mal_bufs[i] = iova;
		c->mal_bytes += size;
		slot[1] = 0;
		slot[2] = i + 1;	/* ordinal */
		slot[0] = iova | 1;
	} else {			/* FREE of iova hdr */
		slot[1] = 0;
		slot[2] = 0;
		slot[0] = 1;
		bmn_wr(eng, ENG_DOORBELL, 1u << c->mal->bit);
		for (i = 0; i < c->mal_bufs_n; i++)
			if (c->mal_bufs[i] == hdr) {
				c->mal_bufs[i] = 0;
				c->mal_free(c->mal_ctx, hdr);
				break;
			}
		c->mal_cursor = (c->mal_cursor + 1) % c->mal->slots;
		return 1;
	}
	bmn_wr(eng, ENG_DOORBELL, 1u << c->mal->bit);
	c->mal_cursor = (c->mal_cursor + 1) % c->mal->slots;
	return 1;
}

void bmn_chan_poll(struct bmn_bus *eng, struct bmn_iocmd *c)
{
	u32 pend = bmn_rd(eng, ENG_IPI_PENDING);

	if (pend)
		bmn_wr(eng, ENG_IPI_ACK, pend);
	while (bmn_mal_service(eng, c) > 0)
		;
}

void bmn_iocmd_buf(struct bmn_iocmd *c, u8 *va, u64 iova, u32 size)
{
	c->cmd_va = va;
	c->cmd_iova = iova;
	c->cmd_size = size;
}

int bmn_iocmd_body(struct bmn_bus *eng, struct bmn_iocmd *c, u16 op,
		   u32 len, int arg_set, u32 arg, const u8 *body,
		   u32 body_len, unsigned int polls, u16 *ack)
{
	u64 *slot = slot_of(c->io, c->cursor);
	u8 *cmd = c->cmd_va;
	u32 i;

	if (!(slot[0] & 1))
		return -1;
	if (len > c->cmd_size || body_len > len ||
	    (body_len && len - body_len < 8))
		return -2;
	for (i = 0; i < c->cmd_size; i++)
		cmd[i] = 0;
	put_u16(cmd, 4, op);
	if (arg_set)
		put_u32(cmd, 8, arg);
	if (body_len)
		for (i = 0; i < body_len; i++)
			cmd[len - body_len + i] = body[i];
	slot[1] = len;
	slot[2] = len;
#ifdef __aarch64__
	asm volatile("dmb sy" ::: "memory");
#else
	__sync_synchronize();
#endif
	slot[0] = c->cmd_iova;
	bmn_wr(eng, ENG_DOORBELL, 1u << c->io->bit);
	while (polls--) {
		bmn_chan_poll(eng, c);
		if (slot[0] & 1) {
			u64 hdr = slot[0];
			u32 w1 = slot[1], w2 = slot[2];
			u16 id = get_u16(cmd, 4);

			c->cursor = (c->cursor + 1) % c->io->slots;
			*ack = get_u16(cmd, 6);
			if (hdr != (c->cmd_iova | 1) || w1 != len || w2 != 0 ||
			    id != op)
				return -4;
			return *ack ? -5 : 0;
		}
	}
	return -3;
}

int bmn_iocmd(struct bmn_bus *eng, struct bmn_iocmd *c, u16 op, u32 len,
	      int arg_set, u32 arg, unsigned int polls, u16 *ack)
{
	return bmn_iocmd_body(eng, c, op, len, arg_set, arg, 0, 0, polls,
			      ack);
}

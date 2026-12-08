/* Rung-8 channel table. */
#include "chan.h"
#include "hs.h"

static u64 ent_u64(const u8 *e, u32 off)
{
	u64 v = 0;
	for (int i = 0; i < 8; i++)
		v |= (u64)e[off + i] << (8 * i);
	return v;
}

static u32 ent_u32(const u8 *e, u32 off)
{
	return (u32)e[off] | ((u32)e[off + 1] << 8) |
	       ((u32)e[off + 2] << 16) | ((u32)e[off + 3] << 24);
}

int bmn_chan_parse(u8 *tb_va, u64 tb_iova, u64 tb_size, u64 table,
		   struct bmn_chan *c)
{
	u8 *tp = tb_va + (table - tb_iova);
	u64 left = tb_iova + tb_size - table;

	if (left < (u64)CH_COUNT * CH_ENTRY)
		return -1;
	for (int i = 0; i < CH_COUNT; i++) {
		const u8 *e = tp + i * CH_ENTRY;
		u64 size = ent_u64(e, 0x48), ring = ent_u64(e, 0x50);

		for (int j = 0; j < CH_NAME_LEN; j++)
			c->names[i][j] = e[j];
		c->names[i][CH_NAME_LEN - 1] = 0;
		c->rings[i].type = ent_u32(e, 0x40);
		c->rings[i].bit = ent_u32(e, 0x44);
		c->rings[i].slots = size;
		c->rings[i].iova = ring;
		if (!c->names[i][0] || c->rings[i].type > 2 ||
		    c->rings[i].bit >= 32 || !size ||
		    size > CH_MAX_SLOTS || ring < tb_iova ||
		    ring % CH_SLOT || ring - tb_iova >= tb_size ||
		    size * CH_SLOT > tb_size - (ring - tb_iova))
			return -2;
		c->rings[i].base = tb_va + (ring - tb_iova);
	}
	for (int i = 0; i < CH_COUNT; i++) {
		u64 lo = c->rings[i].iova, hi = lo + c->rings[i].slots * CH_SLOT;

		if (lo < table + (u64)CH_COUNT * CH_ENTRY && hi > table)
			return -3;
		for (int k = 0; k < i; k++)
			if (lo < c->rings[k].iova + c->rings[k].slots * CH_SLOT &&
			    hi > c->rings[k].iova)
				return -3;
	}
	return 0;
}

void bmn_chan_own(struct bmn_chan *c)
{
	for (int i = 0; i < CH_COUNT; i++) {
		u8 *e;

		if (c->rings[i].type)
			continue;
		e = c->rings[i].base;
		for (u64 k = 0; k < c->rings[i].slots; k++) {
			for (int j = 0; j < 24; j++)
				e[k * CH_SLOT + j] = 0;
			e[k * CH_SLOT] = 1;
		}
	}
}

int bmn_chan_ready(struct bmn_bus *asc, unsigned int polls)
{
	bmn_wr(asc, HS_SCRATCH(3), HS_READY);
	while (polls--)
		if (!bmn_rd(asc, HS_SCRATCH(3)))
			return 0;
	return -1;
}

/* test_chan.c — host: table parse/validate, ring overlap, ownership,
 * SCRATCH3 handshake. */
#include <stdio.h>
#include <string.h>
#include "chan.h"
#include "hs.h"

#define TB_IOVA	0x2100000
#define TB_SIZE	0x10000
#define TABLE	(TB_IOVA + 0x1000)

static u8 surf[TB_SIZE];
static u32 rd_v[8]; static int nrd;
static u64 wr_off[8]; static u32 wr_val[8]; static int nwr;

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b; (void)off;
	return rd_v[nrd < 8 ? nrd++ : 7];
}
static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b;
	if (nwr < 8) { wr_off[nwr] = off; wr_val[nwr] = v; }
	nwr++;
}
static void put_u64(u8 *e, u32 off, u64 v)
{
	for (int i = 0; i < 8; i++)
		e[off + i] = (u8)(v >> (8 * i));
}
static void put_u32(u8 *e, u32 off, u32 v)
{
	e[off] = v & 0xff; e[off+1] = v >> 8; e[off+2] = v >> 16; e[off+3] = v >> 24;
}

/* entry i: name, type, bit, slots, ring offset-in-surface */
static void ent(int i, const char *nm, u32 type, u32 bit, u64 slots, u64 roff)
{
	u8 *e = surf + 0x1000 + i * CH_ENTRY;

	memset(e, 0, CH_ENTRY);
	memcpy(e, nm, strlen(nm));
	put_u32(e, 0x40, type);
	put_u32(e, 0x44, bit);
	put_u64(e, 0x48, slots);
	put_u64(e, 0x50, TB_IOVA + roff);
}

int main(void)
{
	struct bmn_chan c;
	struct bmn_bus asc = { cap_rd, cap_wr };
	int bad = 0;

	memset(surf, 0, sizeof(surf));
	ent(0, "IO",          0, 0, 4, 0x3000);
	ent(1, "IO_T2H",      1, 1, 4, 0x4000);
	ent(2, "SHAREDMALLOC",1, 2, 8, 0x5000);
	ent(3, "T3",          2, 3, 1, 0x6000);
	ent(4, "T4",          2, 4, 1, 0x6100);
	ent(5, "T5",          2, 5, 1, 0x6200);
	ent(6, "T6",          2, 6, 1, 0x6300);
	ent(7, "T7",          2, 7, 1, 0x6400);

	/* good table */
	if (bmn_chan_parse(surf, TB_IOVA, TB_SIZE, TABLE, &c)) {
		printf("FAIL parse\n"); bad++;
	}
	if (strcmp(c.names[0], "IO") || c.rings[0].type != 0 ||
	    c.rings[0].slots != 4 || c.rings[1].bit != 1) {
		printf("FAIL parsed fields\n"); bad++;
	}

	/* table at surface edge without room for 8 entries */
	if (bmn_chan_parse(surf, TB_IOVA, 0x1400, TABLE, &c) != -1) {
		printf("FAIL short table\n"); bad++;
	}

	/* bad entry: ring outside surface */
	put_u64(surf + 0x1000 + 3 * CH_ENTRY, 0x50, TB_IOVA + TB_SIZE);
	if (bmn_chan_parse(surf, TB_IOVA, TB_SIZE, TABLE, &c) != -2) {
		printf("FAIL bad ring\n"); bad++;
	}
	put_u64(surf + 0x1000 + 3 * CH_ENTRY, 0x50, TB_IOVA + 0x6000);

	/* overlap: T4's ring onto the table */
	put_u64(surf + 0x1000 + 4 * CH_ENTRY, 0x50, TB_IOVA + 0x1000);
	if (bmn_chan_parse(surf, TB_IOVA, TB_SIZE, TABLE, &c) != -3) {
		printf("FAIL overlap\n"); bad++;
	}
	put_u64(surf + 0x1000 + 4 * CH_ENTRY, 0x50, TB_IOVA + 0x7000);

	/* ownership: H2T ring slots get byte0=1, 24B window */
	bmn_chan_parse(surf, TB_IOVA, TB_SIZE, TABLE, &c);
	bmn_chan_own(&c);
	{
		u8 *r = surf + 0x3000;
		for (u64 k = 0; k < 4; k++) {
			if (r[k * CH_SLOT] != 1 || r[k * CH_SLOT + 1]) {
				printf("FAIL h2t slot %llu\n", (unsigned long long)k);
				bad++;
			}
		}
		/* T2H ring untouched */
		if (surf[0x4000]) { printf("FAIL t2h written\n"); bad++; }
	}

	/* SCRATCH3 handshake: READY written, cleared on second poll */
	nrd = nwr = 0;
	rd_v[0] = HS_READY; rd_v[1] = 0;
	for (int i = 2; i < 8; i++) rd_v[i] = 0;
	if (bmn_chan_ready(&asc, 8) || nwr != 1 ||
	    wr_off[0] != HS_SCRATCH(3) || wr_val[0] != HS_READY) {
		printf("FAIL chan_ready\n"); bad++;
	}
	/* never clears */
	nrd = 0;
	for (int i = 0; i < 8; i++) rd_v[i] = HS_READY;
	if (bmn_chan_ready(&asc, 4) != -1) {
		printf("FAIL chan timeout\n"); bad++;
	}

	printf("%s\n", bad ? "FAIL" : "PASS");
	return bad ? 1 : 0;
}

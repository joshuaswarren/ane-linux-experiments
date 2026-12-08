/* test_iocmd.c — host: IO cmd exchange, firmware answers on doorbell. */
#include <stdio.h>
#include <string.h>
#include "iocmd.h"
#include "hs.h"

#define POOL_IOVA 0x2000000
#define SURF	0x10000
static u8 pool[SURF];

static struct bmn_chan ch;
static int answer_on_bell;	/* 0 none, 1 ok, 2 ack!=0 */
static u32 dbell_wr[8]; static int ndbell;
static u32 mal_next_iova;
static u32 mal_frees[8]; static int nfree;

static u32 cap_rd(struct bmn_bus *b, u64 off)
{
	(void)b; (void)off;
	return 0;		/* IPI pending: nothing */
}
static void cap_wr(struct bmn_bus *b, u64 off, u32 v)
{
	(void)b;
	if (off == ENG_DOORBELL) {
		if (ndbell < 8)
			dbell_wr[ndbell] = v;
		ndbell++;
		if (!answer_on_bell)
			return;
		/* firmware answers the slot just handed off (hdr == iova) */
		u64 *s = (u64 *)(pool + 0x3000);
		u8 *cmd = pool + CMD_POOL_OFF;
		int i;
		for (i = 0; i < 4; i++)
			if (s[i * 8] == (POOL_IOVA + CMD_POOL_OFF))
				break;
		if (i == 4)
			return;
		s += i * 8;
		s[2] = 0;
		s[0] |= 1;
		if (answer_on_bell == 2)
			cmd[6] = 7;	/* nonzero ack */
	}
}
static u64 mal_alloc(void *ctx, u64 size)
{
	(void)ctx; (void)size;
	mal_next_iova += 0x4000;
	return mal_next_iova;
}
static void mal_free(void *ctx, u64 iova)
{
	(void)ctx;
	if (nfree < 8)
		mal_frees[nfree] = (u32)iova;
	nfree++;
}

static void put64(u8 *p, u64 v)
{
	u64 *q = (u64 *)p;
	*q = v;
}

static void mksurf(void)
{
	memset(pool, 0, sizeof(pool));
	memset(&ch, 0, sizeof(ch));
	/* entry 0: IO type 0, 4 slots at +0x3000, bit 5 */
	memcpy(ch.names[0], "IO", 3);
	ch.rings[0] = (struct bmn_ring){ pool + 0x3000, 0x203000, 4, 5, 0 };
	/* entry 1: SHAREDMALLOC type 1, 8 slots at +0x5000, bit 9 */
	memcpy(ch.names[1], "SHAREDMALLOC", 13);
	ch.rings[1] = (struct bmn_ring){ pool + 0x5000, 0x205000, 8, 9, 1 };
	/* slots host-owned: hdr byte0 = 1 */
	for (int i = 0; i < 4; i++)
		pool[0x3000 + i * CH_SLOT] = 1;
}

int main(void)
{
	struct bmn_bus eng = { cap_rd, cap_wr, 0, 0, 0 };
	struct bmn_iocmd c;
	u16 ack = 0;
	int bad = 0;

	mksurf();
	if (bmn_iocmd_init(&c, &ch, pool, POOL_IOVA) || c.io != &ch.rings[0] ||
	    c.mal != &ch.rings[1]) {
		printf("FAIL init\n"); bad++;
	}
	c.mal_alloc = mal_alloc; c.mal_free = mal_free;

	/* happy path: PRINT_ENABLE answered ok */
	answer_on_bell = 1; ndbell = 0;
	if (bmn_iocmd(&eng, &c, CSNE_PRINT_ENABLE, 12, 1, 0, 10, &ack)) {
		printf("FAIL cmd rc\n"); bad++;
	}
	if (ack || c.cursor != 1 || ndbell != 1 || dbell_wr[0] != (1u << 5)) {
		printf("FAIL cmd side-effects cur=%u ndb=%u\n", c.cursor, ndbell);
		bad++;
	}
	/* slot written: iova|1 after answer, len kept, 0 */
	{
		u64 *s = (u64 *)(pool + 0x3000);

		if (s[0] != (((POOL_IOVA + CMD_POOL_OFF) | 1)) || s[1] != 12 || s[2] != 0) {
			printf("FAIL slot words %llx %llx %llx\n",
			       (unsigned long long)s[0],
			       (unsigned long long)s[1],
			       (unsigned long long)s[2]); bad++;
		}
	}
	/* firmware ack nonzero -> -5 */
	answer_on_bell = 2;
	if (bmn_iocmd(&eng, &c, CSNE_CONFIG_GET, 12, 0, 0, 10, &ack) != -5 ||
	    ack != 7) {
		printf("FAIL ack path\n"); bad++;
	}
	/* slot not owned */
	put64(pool + 0x3000 + c.cursor * CH_SLOT, 0);
	if (bmn_iocmd(&eng, &c, CSNE_CONFIG_GET, 12, 0, 0, 10, &ack) != -1) {
		printf("FAIL not-owned\n"); bad++;
	}
	pool[0x3000 + c.cursor * CH_SLOT] = 1;
	/* timeout: doorbell never answered */
	answer_on_bell = 0;
	if (bmn_iocmd(&eng, &c, CSNE_CONFIG_GET, 12, 0, 0, 5, &ack) != -3) {
		printf("FAIL timeout\n"); bad++;
	}

	/* SHAREDMALLOC MALLOC at cursor slot */
	{
		u64 *s = (u64 *)(pool + 0x5000);
		s[0] = 0; s[1] = 0x8000; s[2] = 3;
		ndbell = 0; mal_next_iova = 0x3000000;
		if (bmn_mal_service(&eng, &c) != 1) {
			printf("FAIL malloc service\n"); bad++;
		}
		if (s[0] != (0x3004000ULL | 1) || s[1] != 0 || s[2] != 1 ||
		    ndbell != 1 || dbell_wr[0] != (1u << 9)) {
			printf("FAIL malloc answer s0=%llx s2=%llx\n",
			       (unsigned long long)s[0],
			       (unsigned long long)s[2]); bad++;
		}
		/* FREE the granted iova at the next slot */
		s = (u64 *)(pool + 0x5000 + CH_SLOT);
		s[0] = 0x3004000; s[1] = 0; s[2] = 0;
		if (bmn_mal_service(&eng, &c) != 1 ||
		    s[0] != 1 || nfree != 1 || mal_frees[0] != 0x3004000) {
			printf("FAIL free service\n"); bad++;
		}
	}

	printf("%s\n", bad ? "FAIL" : "PASS");
	return bad ? 1 : 0;
}

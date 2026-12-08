/* BMN rung-0 payload (Joshua's 6828, CARD-QUEUE BMN-PAY-1): bare-metal alive
 * + device-tree dump on T8152 (M6), staged by Aura's stage-2 path and entered
 * at EL2 with the MMU and caches off and interrupts masked, x0 = prepared FDT
 * pointer (verified against kboot.c next_stage.args[0] = dt).
 *
 * Output: DockChannel UART (apple,dockchannel-uart, serial@30812c000 "data"
 * window) — the only console a debug host can see over the VDM debugusb link.
 * All device writes go through the data window; posted writes are not used.
 *
 * Rung 0 touches no ANE registers at all: it proves the loader->payload
 * hand-off and the UART path only. Rung 1 runs the PSD power-on handshake
 * on each engine's two PSD slots; rung 2 reads the engine read set
 * (CPU_STATUS/SCRATCH/IPI-pending/RVBAR, reads only) to prove the
 * non-posted mapping before any engine write is ever attempted.
 */

#include "types.h"
#include "fdt.h"
#include "dump.h"
#include "uart_dc.h"
#include "bus.h"
#include "bus_mmio.h"
#include "psd.h"
#include "eng.h"
#include "dart.h"
#include "dartmap.h"
#include "hs.h"
#include "chan.h"
#include "iocmd.h"
#include "prog.h"
#include "po.h"
#include "rtkit.h"

#define RTK_POLLS	64	/* bounded passes over the four mailbox channels */

#ifndef BMN_BUILD_ID
#define BMN_BUILD_ID "dev"
#endif

register u64 fdt_pa asm("x19");

/* DockChannel data window on the M6's prepared tree; the payload also parses
 * the node's own reg so a moved UART shows up in the dump. Writing at the
 * parsed base is the rung-1 change; rung 0 uses the fixed known-good window. */
#define DC_DATA_BASE	0x30812c000ULL

static void uart_puts(void *ctx, const char *s)
{
	dc_puts((struct dc_uart *)ctx, s);
}

/* Rung 1: PSD power-on. For every ane@ node, take the psd0/psd1 windows
 * straight out of its reg property and run the request→valid→status
 * handshake on each. First MMIO writes of the ladder — bounded and
 * reported per slot. */
static void bmn_rung1_psd(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung1: PSD power-on\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int len = 0;
		const u8 *reg = fdt_getprop(f, node, "reg", &len);
		const char *nm = fdt_node_name(f, node);

		after = node;
		for (int slot = 0; slot < 2; slot++) {
			/* reg idx 3 = psd0, idx 4 = psd1 (16 bytes per cell pair). */
			int i = 3 + slot;
			struct bmn_bus bus;
			u32 st = 0;
			int rc;

			if (!reg || (i + 1) * 16 > len) {
				dc_puts(u, "  ");
				dc_puts(u, nm);
				dc_puts(u, " psd: reg window missing\n");
				break;
			}
			bmn_bus_mmio_init(&bus, fdt_ld64(reg + i * 16));
			rc = bmn_psd_power_on(&bus, PSD_P0_RUN, &st);
			dc_puts(u, "  ");
			dc_puts(u, nm);
			dc_puts(u, slot ? " psd1" : " psd0");
			dc_puts(u, " @0x");
			bmn_hex(uart_puts, u, fdt_ld64(reg + i * 16), 0);
			if (rc == 0) {
				dc_puts(u, ": RUN (status 0x");
				bmn_hex(uart_puts, u, st, 8);
				dc_puts(u, ")\n");
			} else {
				dc_puts(u, rc == -1 ? ": VALID never set\n"
						   : ": state never converged\n");
			}
		}
	}
	dc_puts(u, "rung1: done\n");
}

/* Rung 2: engine read set. asc = reg idx 0, rvbar = reg idx 1; all reads,
 * no writes — proves the non-posted mapping before any engine write is
 * ever attempted. */
static void bmn_rung2_read(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung2: engine read set\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int len = 0;
		const u8 *reg = fdt_getprop(f, node, "reg", &len);
		struct bmn_bus asc, rvbar;

		after = node;
		if (!reg || 2 * 16 > len) {
			dc_puts(u, "  reg windows missing\n");
			continue;
		}
		bmn_bus_mmio_init(&asc, fdt_ld64(reg));
		bmn_bus_mmio_init(&rvbar, fdt_ld64(reg + 16));
		bmn_eng_dump(&asc, &rvbar, fdt_node_name(f, node), uart_puts, u);
	}
	dc_puts(u, "rung2: done\n");
}

/* Rung 3 (diagnostic half): resolve each engine's iommus phandle+stream
 * pairs to their iommu@ DART instances and dump the shared low cluster —
 * ERROR latch first (a landed DART fault hangs the SoC on the next engine
 * read). Reads only; the page-table build follows on its own commit. */
static void bmn_rung3_dart(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung3: DART diagnostic\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int ilen = 0;
		const u8 *iommus = fdt_getprop(f, node, "iommus", &ilen);

		after = node;
		for (int i = 0; i + 8 <= ilen; i += 8) {
			u32 ph = fdt_ld32(iommus + i);
			u32 sid = fdt_ld32(iommus + i + 4);
			int ino = fdt_node_offset_by_phandle(f, ph);
			int rlen = 0;
			const u8 *rreg = ino >= 0 ? fdt_getprop(f, ino, "reg", &rlen) : 0;
			const char *inm = ino >= 0 ? fdt_node_name(f, ino) : "?";

			if (!rreg || rlen < 8) {
				dc_puts(u, "  iommu phandle 0x");
				bmn_hex(uart_puts, u, ph, 0);
				dc_puts(u, ": node/reg unresolved\n");
				continue;
			}
			{
				struct bmn_bus db;
				u64 base = fdt_ld64(rreg);

				bmn_bus_mmio_init(&db, base);
				dc_puts(u, "  sid 0x");
				bmn_hex(uart_puts, u, sid, 0);
				dc_putc(&*u, '\n');
				bmn_dart_dump(&db, inm, base, uart_puts, u);
			}
		}
	}
	dc_puts(u, "rung3: done\n");
}

/* Rung 4 (diagnostic half): the postoffice window, reg idx 2. For each
 * engine read the three candidate channels' STATUS words and the alias
 * bank channel's (2 * msgbox-mailbox-num); the OUTBOX words stay
 * untouched — the last word read pops the firmware's message, so even a
 * stray diagnostic read could consume a HELLO. The RTKit HELLO
 * constants in po.h are what the first live exchange must confirm; this
 * rung only proves the mailbox surface reads sane. Reads only. */
static void bmn_rung4_po(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung4: postoffice diagnostic\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int len = 0, nlen = 0;
		const u8 *reg = fdt_getprop(f, node, "reg", &len);
		const u8 *num = fdt_getprop(f, node, "msgbox-mailbox-num", &nlen);
		struct bmn_bus mbox;

		after = node;
		if (!reg || 3 * 16 > len) {
			dc_puts(u, "  ");
			dc_puts(u, fdt_node_name(f, node));
			dc_puts(u, ": mbox reg window missing\n");
			continue;
		}
		bmn_bus_mmio_init(&mbox, fdt_ld64(reg + 2 * 16));
		bmn_po_scan(&mbox, num && nlen >= 4 ? fdt_ld32(num) : 0,
			    fdt_node_name(f, node), uart_puts, u);
	}
	dc_puts(u, "rung4: done\n");
}

/* Rung 5: the RTKit exchange — first mailbox messages of the ladder.
 * Polls the three candidate channels {num, 2*num, 2*num+1} plus the
 * alias channel 2*num at +0x10000 (the handshake channel ane_h18 uses),
 * answers HELLO/EPMAP with the module's reply words, starts the system
 * endpoints after the last EPMAP, and answers IOP_PWR_ACK with AP
 * power-on. Bounded passes; whatever the firmware never sends shows as
 * zero messages and costs nothing. */
static void bmn_rung5_rtkit(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung5: RTKit exchange\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int len = 0, nlen = 0;
		const u8 *reg = fdt_getprop(f, node, "reg", &len);
		const u8 *num = fdt_getprop(f, node, "msgbox-mailbox-num", &nlen);
		struct bmn_bus mbox;

		after = node;
		if (!reg || 3 * 16 > len) {
			dc_puts(u, "  ");
			dc_puts(u, fdt_node_name(f, node));
			dc_puts(u, ": mbox reg window missing\n");
			continue;
		}
		dc_puts(u, "  ");
		dc_puts(u, fdt_node_name(f, node));
		dc_puts(u, ":\n");
		bmn_bus_mmio_init(&mbox, fdt_ld64(reg + 2 * 16));
		bmn_rtk_run(&mbox, num && nlen >= 4 ? fdt_ld32(num) : 0,
			    RTK_POLLS, uart_puts, u);
	}
	dc_puts(u, "rung5: done\n");
}

/* Rung 6: DART page-table build + per-stream enable. The tables live in
 * 16 KiB-aligned statics — under the identity map their VA is the PA the
 * TTBR needs. Each (phandle, sid) pair gets a scratch iova 0x1000000
 * mapped onto the arena's own phys, then bmn_dart_enable runs the
 * T8110 sequence; it refuses on a latched ERROR or locked TTBR/TCR, so
 * the rung is safe against an inherited or quarantined DART. */
static u64 bmn_dart_pgd[DART_NPTE] __attribute__((aligned(16384)));
static u8 bmn_dart_arena[4 << DART_PGSHIFT] __attribute__((aligned(16384)));

static void bmn_rung6_dartmap(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung6: DART page-table enable\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int ilen = 0;
		const u8 *iommus = fdt_getprop(f, node, "iommus", &ilen);

		after = node;
		for (int i = 0; i + 8 <= ilen; i += 8) {
			u32 ph = fdt_ld32(iommus + i);
			u32 sid = fdt_ld32(iommus + i + 4);
			int ino = fdt_node_offset_by_phandle(f, ph);
			int rlen = 0;
			const u8 *rreg = ino >= 0 ? fdt_getprop(f, ino, "reg", &rlen) : 0;
			struct bmn_bus db;
			struct bmn_dart_pt pt;

			if (!rreg || rlen < 8)
				continue;
			dc_puts(u, "  ");
			dc_puts(u, fdt_node_name(f, node));
			dc_puts(u, " sid 0x");
			bmn_hex(uart_puts, u, sid, 0);
			dc_putc(&*u, '\n');

			for (int j = 0; j < DART_NPTE; j++)
				bmn_dart_pgd[j] = 0;
			pt.pgd = bmn_dart_pgd;
			pt.pgd_pa = (u64)bmn_dart_pgd;
			pt.arena_va = (u64 *)bmn_dart_arena;
			pt.arena_pa = (u64)bmn_dart_arena;
			pt.arena_len = sizeof(bmn_dart_arena);
			pt.arena_used = 0;
			if (bmn_pt_map(&pt, 0x1000000, pt.arena_pa, 0x4000, 0)) {
				dc_puts(u, "    table build failed\n");
				continue;
			}
			bmn_bus_mmio_init(&db, fdt_ld64(rreg));
			bmn_dart_enable(&db, sid, pt.pgd_pa, 0, uart_puts, u);
		}
	}
	dc_puts(u, "rung6: done\n");
}

/* Rung 7: init-block handshake (ane_h18_handshake). Surfaces are statics
 * under the identity map; the firmware-TEXT iova is a parameter because
 * the payload does not load firmware yet. If the firmware never raised
 * READY the plan refuses and the rung logs the request words. */
static u8 bmn_hs_pool[HS_POOL_SIZE] __attribute__((aligned(16384)));
static u8 bmn_hs_ipc[HS_IPC_MAX] __attribute__((aligned(16384)));
static u8 bmn_hs_heap[0x100000] __attribute__((aligned(16384)));

#define BMN_HS_FW_IOVA	0x4000000	/* block +0x00; real value comes
					 * with the firmware-load rung */

/* SHAREDMALLOC provider: 1 MiB bump arena, DART-mapped at 0x3000000.
 * Free is a no-op — the desk rung never reclaims. */
static u8 bmn_mal_arena[0x100000] __attribute__((aligned(16384)));
static u64 bmn_mal_used;

/* Rung-10 surfaces: a second 1 MiB bump arena DART-mapped at
 * 0x3100000 — program section/io surfaces must not collide with
 * SHAREDMALLOC grants. The pack itself comes from pack_q0.c (weak
 * defaults: no pack, the rung reports and skips). */
static u8 bmn_prog_arena[0x100000] __attribute__((aligned(16384)));
static u64 bmn_prog_used;
static u64 rung11_ref[ANEP_MAX_IO];
static int rung11_ref_set;
/* rung11/12 rollup counters: the capture is the receipt, so the
 * per-surface match=/gold= prints fold into one RESULT line a reader
 * (or a log grep) can verdict on without decoding every io line. */
static u32 rung11_cmp_slots;	/* dir==1 slots compared vs ref run */
static u32 rung11_cmp_bad;	/* digest mismatches vs ref run */
static u32 rung11_gold_bad;	/* q0 pack, digest != driver receipt */
static u32 rung_prog_submits;	/* bmn_prog_run calls attempted */
static u32 rung_prog_fail;	/* nonzero rc */
static u32 rung13_stray;	/* post-fin IO_T2H slots still engine-owned */
static u32 rung_unwind_bad;	/* rung13 teardown cmds refused */

extern const u8 bmn_prog_pack_blob[];
extern const u32 bmn_prog_pack_n;

/* the staged pack's word-wise FNV-1a and the driver-side digest of
 * its first dir==1 output, both from the 2026-12-06 dual-ANE cbench
 * receipt on M6. Gold compares only print when the pack IS q0. */
#define Q0_PACK_FNV	0xbab3deeaf90e943eULL
#define Q0_OUT_FNV	0xb93a0c83ce3b6325ULL

static int rung11_pack_is_q0(void)
{
	const u32 *w = (const u32 *)bmn_prog_pack_blob;
	u64 h = 0xcbf29ce484222325ULL;
	u32 i, words = bmn_prog_pack_n / 4;

	for (i = 0; i < words; i++) {
		h ^= w[i];
		h *= 0x100000001b3ULL;
	}
	return h == Q0_PACK_FNV;
}

/* rung-11 readback: per io surface print id/dir/size + FNV-1a-64 +
 * head bytes. The first clean run stores per-slot output digests;
 * every later run (second submit on the same engine, or the second
 * engine) prints match= against them. */
static void rung11_dump(struct dc_uart *u, const struct bmn_prog_surfaces *sf)
{
	u32 k;
	const int q0 = rung11_pack_is_q0();

	for (k = 0; k < sf->nio; k++) {
		u64 h = 0xcbf29ce484222325ULL;
		u64 off;
		const u32 *w = (const u32 *)sf->io_va[k];
		u32 words = sf->io[k].size / 4;

		dc_puts(u, "      io");
		bmn_dec(uart_puts, u, sf->io[k].id);
		dc_puts(u, " dir=");
		bmn_dec(uart_puts, u, sf->io[k].dir);
		dc_puts(u, " size=0x");
		bmn_hex(uart_puts, u, sf->io[k].size, 0);
		/* word-wise FNV-1a, identical to ane_h18_main.c's digest:
		 * the number printed compares directly to the driver-side
		 * q0 receipt (b93a0c83ce3b6325). */
		for (off = 0; off < words; off++) {
			h ^= w[off];
			h *= 0x100000001b3ULL;
		}
		dc_puts(u, " fnv=0x");
		bmn_hex(uart_puts, u, h, 16);
		dc_puts(u, " head=");
		for (off = 0; off < 16 && off < sf->io[k].size; off++)
			bmn_hex(uart_puts, u, sf->io_va[k][off], 2);
		if (sf->io[k].dir == 1 && k < ANEP_MAX_IO) {
			if (!rung11_ref_set) {
				rung11_ref[k] = h;
			} else {
				const int same = h == rung11_ref[k];

				dc_puts(u, " match=");
				bmn_dec(uart_puts, u, same);
				rung11_cmp_slots++;
				rung11_cmp_bad += !same;
			}
			if (q0 && h == Q0_OUT_FNV)
				dc_puts(u, " gold=1");
			else if (q0) {
				dc_puts(u, " gold=0");
				rung11_gold_bad++;
			}
		}
		dc_putc(&*u, '\n');
	}
	if (!rung11_ref_set)
		rung11_ref_set = 1;
}

#define BMN_PROG_IOVA	0x3100000
#define PROG_CMD_OFF	0x800		/* pool + this = the 0x400 block */
#define PROG_TEXT_CONST	0x280		/* matvec's prog_text_const */

__attribute__((weak)) const u8 bmn_prog_pack_blob[1];
__attribute__((weak)) const u32 bmn_prog_pack_n;

static u8 *bmn_prog_alloc(void *ctx, u64 size, u64 align, u64 *iova)
{
	u64 a = (size + align - 1) & ~(align - 1);

	(void)ctx;
	if (bmn_prog_used + a > sizeof(bmn_prog_arena))
		return 0;
	*iova = BMN_PROG_IOVA + bmn_prog_used;
	bmn_prog_used += a;
	return bmn_prog_arena + bmn_prog_used - a;
}

/* iova -> CPU pointer across every surface the firmware was given
 * (ane_h18_prog_cpu): pool, ipc, heap, mal arena, prog arena. */
static u8 *bmn_prog_resolve(void *ctx, u64 iova, u32 len)
{
	const struct bmn_hs *hs = ctx;
	struct { u64 iova; u8 *va; u64 size; } w[5] = {
		{ hs->pool_iova, bmn_hs_pool, HS_POOL_SIZE },
		{ hs->ipc_iova, bmn_hs_ipc, hs->ipc_size },
		{ hs->heap_iova, bmn_hs_heap, hs->heap_size },
		{ 0x3000000, bmn_mal_arena, sizeof(bmn_mal_arena) },
		{ BMN_PROG_IOVA, bmn_prog_arena, sizeof(bmn_prog_arena) },
	};
	int i;

	for (i = 0; i < 5; i++)
		if (w[i].va && iova >= w[i].iova &&
		    iova - w[i].iova + len <= w[i].size)
			return w[i].va + (iova - w[i].iova);
	return 0;
}

static u64 bmn_mal_alloc(void *ctx, u64 size)
{
	u64 iova, a = (size + 0x3fff) & ~0x3fffULL;

	(void)ctx;
	if (bmn_mal_used + a > sizeof(bmn_mal_arena))
		return 0;
	iova = 0x3000000 + bmn_mal_used;
	bmn_mal_used += a;
	return iova;
}
static void bmn_mal_free(void *ctx, u64 iova) { (void)ctx; (void)iova; }

/* Rung 13: concurrent dual-engine submit. T8152 has two ane@ nodes and
 * the driver's dual-cbench receipt proves parallel use, so the strongest
 * remaining claim is that both engines accept programs whose lifetimes
 * truly overlap (interleaved LOAD/CREATE/CALL, joined waits).
 *
 * The rung 7-12 path reuses one static surface set per engine — fine
 * sequentially, corrupt under concurrency (both DARTs enabled at once,
 * both engines' rings live in the pool). This rung carries a full
 * surface set per engine and never touches the rung 7-12 statics. */
struct bmn13_eng {
	u64 pgd[DART_NPTE] __attribute__((aligned(16384)));
	u8 dart_arena[4 << DART_PGSHIFT] __attribute__((aligned(16384)));
	u8 pool[HS_POOL_SIZE] __attribute__((aligned(16384)));
	u8 ipc[HS_IPC_MAX] __attribute__((aligned(16384)));
	u8 heap[0x100000] __attribute__((aligned(16384)));
	u8 mal[0x100000] __attribute__((aligned(16384)));
	u8 parena[0x100000] __attribute__((aligned(16384)));
	u64 mal_used, prog_used;
	struct bmn_bus eng;
	struct bmn_hs hs;
	struct bmn_chan ch;
	struct bmn_iocmd io;
	struct bmn_prog_surfaces sf;
	u32 prog, proc;
};
static struct bmn13_eng bmn13[2];

static u8 *bmn13_alloc(void *ctx, u64 size, u64 align, u64 *iova)
{
	struct bmn13_eng *e = ctx;
	u64 a = (size + align - 1) & ~(align - 1);

	if (e->prog_used + a > sizeof(e->parena))
		return 0;
	*iova = BMN_PROG_IOVA + e->prog_used;
	e->prog_used += a;
	return e->parena + e->prog_used - a;
}

static u8 *bmn13_resolve(void *ctx, u64 iova, u32 len)
{
	struct bmn13_eng *e = ctx;
	struct { u64 iova; u8 *va; u64 size; } w[5] = {
		{ e->hs.pool_iova, e->pool, HS_POOL_SIZE },
		{ e->hs.ipc_iova, e->ipc, e->hs.ipc_size },
		{ e->hs.heap_iova, e->heap, e->hs.heap_size },
		{ 0x3000000, e->mal, sizeof(e->mal) },
		{ BMN_PROG_IOVA, e->parena, sizeof(e->parena) },
	};
	int i;

	for (i = 0; i < 5; i++)
		if (w[i].va && iova >= w[i].iova &&
		    iova - w[i].iova + len <= w[i].size)
			return w[i].va + (iova - w[i].iova);
	return 0;
}

static u64 bmn13_mal_alloc(void *ctx, u64 size)
{
	struct bmn13_eng *e = ctx;
	u64 iova, a = (size + 0x3fff) & ~0x3fffULL;

	if (e->mal_used + a > sizeof(e->mal))
		return 0;
	iova = 0x3000000 + e->mal_used;
	e->mal_used += a;
	return iova;
}

/* Condensed rung-7 bring-up into a per-engine surface set: DART map +
 * enable, init-block handshake, channel own, IO ring + PRINT_ENABLE.
 * Returns nonzero on any refusal (engine skipped). */
static int bmn13_bring_up(struct fdt *f, int node, struct bmn13_eng *e,
			  struct dc_uart *u)
{
	int ilen = 0, len = 0, ino, rlen = 0, rc;
	const u8 *iommus = fdt_getprop(f, node, "iommus", &ilen);
	const u8 *reg = fdt_getprop(f, node, "reg", &len);
	const u8 *rreg;
	struct bmn_bus db;
	struct bmn_dart_pt pt;
	u32 w[8], sid;
	u64 table;
	u8 *tv = 0;
	u64 ti = 0, ts = 0;
	u16 ack = 0;

	if (!reg || len < 16 || !iommus || ilen < 8)
		return -1;
	ino = fdt_node_offset_by_phandle(f, fdt_ld32(iommus));
	rreg = ino >= 0 ? fdt_getprop(f, ino, "reg", &rlen) : 0;
	if (!rreg || rlen < 8)
		return -1;
	sid = fdt_ld32(iommus + 4);

	dc_puts(u, "  ");
	dc_puts(u, fdt_node_name(f, node));
	dc_puts(u, ":\n");

	bmn_bus_mmio_init(&e->eng, fdt_ld64(reg) - 0x1600000);
	bmn_hs_read(&e->eng, w);
	e->hs.fw_iova = BMN_HS_FW_IOVA;
	e->hs.cfg_size = 0x380000;
	rc = bmn_hs_plan(w, &e->hs);
	if (rc || e->hs.ipc_size > sizeof(e->ipc) ||
	    e->hs.heap_size > sizeof(e->heap)) {
		dc_puts(u, "    plan/surfaces refused\n");
		return -1;
	}

	for (int j = 0; j < DART_NPTE; j++)
		e->pgd[j] = 0;
	pt.pgd = e->pgd;
	pt.pgd_pa = (u64)e->pgd;
	pt.arena_va = (u64 *)e->dart_arena;
	pt.arena_pa = (u64)e->dart_arena;
	pt.arena_len = sizeof(e->dart_arena);
	pt.arena_used = 0;
	e->hs.pool_iova = 0x2000000;
	e->hs.ipc_iova = 0x2100000;
	e->hs.heap_iova = 0x2200000;
	e->hs.pool_va = e->pool;
	if (bmn_pt_map(&pt, e->hs.pool_iova, (u64)e->pool,
		       HS_POOL_SIZE, 0) ||
	    bmn_pt_map(&pt, e->hs.ipc_iova, (u64)e->ipc,
		       e->hs.ipc_size, 0) ||
	    (e->hs.heap_size &&
	     bmn_pt_map(&pt, e->hs.heap_iova, (u64)e->heap,
			e->hs.heap_size, 0)) ||
	    bmn_pt_map(&pt, 0x3000000, (u64)e->mal,
		       sizeof(e->mal), 0) ||
	    bmn_pt_map(&pt, BMN_PROG_IOVA, (u64)e->parena,
		       sizeof(e->parena), 0)) {
		dc_puts(u, "    surface map failed\n");
		return -1;
	}
	bmn_bus_mmio_init(&db, fdt_ld64(rreg));
	if (bmn_dart_enable(&db, sid, pt.pgd_pa, 0, uart_puts, u))
		return -1;

	bmn_hs_block(&e->hs, w[1], w[3]);
	bmn_hs_publish(&e->eng, e->hs.pool_iova);
	table = bmn_hs_wait(&e->eng, e->hs.pool_iova, 4000, uart_puts, u);
	dc_puts(u, "    table=0x");
	bmn_hex(uart_puts, u, table, 0);
	dc_putc(&*u, '\n');
	if (!table)
		return -1;

	if (table >= e->hs.pool_iova &&
	    table < e->hs.pool_iova + HS_POOL_SIZE) {
		tv = e->pool; ti = e->hs.pool_iova; ts = HS_POOL_SIZE;
	} else if (table >= e->hs.ipc_iova &&
		   table < e->hs.ipc_iova + e->hs.ipc_size) {
		tv = e->ipc; ti = e->hs.ipc_iova; ts = e->hs.ipc_size;
	} else if (e->hs.heap_size && table >= e->hs.heap_iova &&
		   table < e->hs.heap_iova + e->hs.heap_size) {
		tv = e->heap; ti = e->hs.heap_iova; ts = e->hs.heap_size;
	}
	if (!tv) {
		dc_puts(u, "    table outside our surfaces\n");
		return -1;
	}
	if (bmn_chan_parse(tv, ti, ts, table, &e->ch)) {
		dc_puts(u, "    chan parse refused\n");
		return -1;
	}
	bmn_chan_own(&e->ch);
	if (bmn_chan_ready(&e->eng, 4000)) {
		dc_puts(u, "    SCRATCH3 stuck\n");
		return -1;
	}

	e->mal_used = 0;
	if (bmn_iocmd_init(&e->io, &e->ch, e->pool, e->hs.pool_iova)) {
		dc_puts(u, "    no IO ring\n");
		return -1;
	}
	e->io.mal_alloc = bmn13_mal_alloc;
	e->io.mal_free = bmn_mal_free;
	e->io.mal_ctx = e;
	rc = bmn_iocmd(&e->eng, &e->io, CSNE_PRINT_ENABLE,
		       12, 1, 0, 4000, &ack);
	dc_puts(u, "    PRINT_ENABLE rc=");
	bmn_dec(uart_puts, u, -rc);
	dc_puts(u, " ack 0x");
	bmn_hex(uart_puts, u, ack, 4);
	dc_putc(&*u, '\n');
	if (rc)
		return -1;

	{
		const char *why = 0;
		struct bmn_anep pd;

		e->prog_used = 0;
		if (bmn_anep_parse(bmn_prog_pack_blob, bmn_prog_pack_n,
				   &pd, &why) ||
		    bmn_prog_stage(&pd, bmn_prog_pack_blob,
				   bmn_prog_pack_n, bmn13_alloc, e,
				   PROG_TEXT_CONST, &e->sf, &why)) {
			dc_puts(u, "    stage: ");
			dc_puts(u, why ? why : "?");
			dc_putc(&*u, '\n');
			return -1;
		}
	}
	bmn_iocmd_buf(&e->io, e->pool + PROG_CMD_OFF,
		      e->hs.pool_iova + PROG_CMD_OFF, PROG_BLOCK);
	return 0;
}

static void bmn_rung13_dual(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node, n = 0;
	int rc[2] = { 0, 0 }, st[2] = { 0, 0 };	/* 1=load 2=create 3=call */
	int i;

	dc_puts(u, "rung13: dual-engine concurrent submit\n");
	while (n < 2 &&
	       (node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		after = node;
		if (!bmn13_bring_up(f, node, &bmn13[n], u))
			n++;
	}
	if (n < 2) {
		dc_puts(u, "  fewer than two engines live, skip\n");
		return;
	}
	/* Interleave so both engines hold live programs at once: every
	 * LOAD, then every CREATE, then every CALL, then join both
	 * waits. This is the receipt the dual-cbench run implies. */
	for (i = 0; i < 2; i++) {
		rc[i] = bmn_prog_load(&bmn13[i].eng, &bmn13[i].io,
				      bmn13[i].sf.sec, (int)bmn13[i].sf.nsec,
				      bmn13[i].sf.kern_iova, 4000,
				      &bmn13[i].prog);
		if (!rc[i]) st[i] = 1;
		dc_puts(u, "  e");
		bmn_dec(uart_puts, u, i);
		dc_puts(u, " load rc=");
		bmn_dec(uart_puts, u, -rc[i]);
		dc_puts(u, " prog=0x");
		bmn_hex(uart_puts, u, bmn13[i].prog, 8);
		dc_putc(&*u, '\n');
	}
	for (i = 0; i < 2; i++) {
		if (st[i] != 1) continue;
		rc[i] = bmn_prog_create(&bmn13[i].eng, &bmn13[i].io,
					bmn13[i].prog, 4000,
					&bmn13[i].proc);
		if (!rc[i]) st[i] = 2;
		dc_puts(u, "  e");
		bmn_dec(uart_puts, u, i);
		dc_puts(u, " create rc=");
		bmn_dec(uart_puts, u, -rc[i]);
		dc_puts(u, " proc=0x");
		bmn_hex(uart_puts, u, bmn13[i].proc, 8);
		dc_putc(&*u, '\n');
	}
	for (i = 0; i < 2; i++) {
		if (st[i] != 2) continue;
		rc[i] = bmn_prog_call(&bmn13[i].eng, &bmn13[i].io,
				      bmn13[i].prog, bmn13[i].proc,
				      bmn13[i].sf.io, (int)bmn13[i].sf.nio,
				      4000);
		if (!rc[i]) st[i] = 3;
		dc_puts(u, "  e");
		bmn_dec(uart_puts, u, i);
		dc_puts(u, " call rc=");
		bmn_dec(uart_puts, u, -rc[i]);
		dc_putc(&*u, '\n');
	}
	for (i = 0; i < 2; i++) {
		if (st[i] != 3) continue;
		rc[i] = bmn_prog_wait_fin(&bmn13[i].eng, &bmn13[i].io,
					  &bmn13[i].ch, bmn13[i].prog,
					  bmn13[i].proc, bmn13_resolve,
					  &bmn13[i], 4000);
		dc_puts(u, "  e");
		bmn_dec(uart_puts, u, i);
		dc_puts(u, " wait rc=");
		bmn_dec(uart_puts, u, -rc[i]);
		dc_putc(&*u, '\n');
	}
	/* Driver unwind discipline per engine, then digest the outputs
	 * through the same rung-11 path (folds into cmp/gold counters). */
	for (i = 0; i < 2; i++) {
		rung_prog_submits++;
		rung_prog_fail += rc[i] != 0;
		/* Post-wait drain: after the fin event the IO_T2H ring
		 * should hold nothing the engine still owns — a nonzero
		 * take means a stray published event (worth flagging). */
		{
			const struct bmn_ring *r =
				bmn_prog_t2h_ring(&bmn13[i].ch);
			if (r) {
				u32 cur = 0;
				int fin = 0;
				int taken = bmn_prog_t2h(&bmn13[i].eng, r, &cur,
							 bmn13_resolve, &bmn13[i],
							 bmn13[i].prog,
							 bmn13[i].proc, &fin);
				rung13_stray += taken;
				if (taken) {
					dc_puts(u, "  e");
					bmn_dec(uart_puts, u, i);
					dc_puts(u, " stray_t2h=");
					bmn_dec(uart_puts, u, taken);
					dc_putc(&*u, '\n');
				}
			}
		}
		if (st[i] >= 2)
			rung_unwind_bad +=
				bmn_prog_terminate(&bmn13[i].eng,
						   &bmn13[i].io,
						   bmn13[i].prog,
						   bmn13[i].proc, 4000) != 0;
		if (st[i] >= 1)
			rung_unwind_bad +=
				bmn_prog_destroy(&bmn13[i].eng,
						 &bmn13[i].io,
						 bmn13[i].prog, 4000) != 0;
		if (!rc[i])
			rung11_dump(u, &bmn13[i].sf);
	}
	dc_puts(u, "rung13: done\n");
}

/* Rung 14: post-submit engine probe. Reads only — after rung 13's
 * interleaved submit + unwind, re-read each engine's status words so the
 * capture carries whether concurrent submission left the coprocessors
 * responsive (the quarantine case in the failure discipline would show as
 * a stale or re-armed signature in these words). */
static void bmn_rung14_probe(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung14: post-submit engine probe\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int len = 0;
		const u8 *reg = fdt_getprop(f, node, "reg", &len);
		struct bmn_bus asc, eng;
		u32 w[8];

		after = node;
		if (!reg || len < 16)
			continue;
		bmn_bus_mmio_init(&asc, fdt_ld64(reg));
		bmn_bus_mmio_init(&eng, fdt_ld64(reg) - 0x1600000);
		bmn_hs_read(&eng, w);
		dc_puts(u, "  ");
		dc_puts(u, fdt_node_name(f, node));
		dc_puts(u, ": CPU_STATUS=0x");
		bmn_hex(uart_puts, u, bmn_rd(&asc, ENG_CPU_STATUS), 8);
		dc_puts(u, " IPI_PEND=0x");
		bmn_hex(uart_puts, u, bmn_rd(&asc, ENG_IPI_PENDING), 8);
		dc_puts(u, " SCRATCH0..3 = 0x");
		bmn_hex(uart_puts, u, w[0], 8);
		dc_puts(u, " 0x");
		bmn_hex(uart_puts, u, w[1], 8);
		dc_puts(u, " 0x");
		bmn_hex(uart_puts, u, w[2], 8);
		dc_puts(u, " 0x");
		bmn_hex(uart_puts, u, w[3], 8);
		dc_puts(u, " SCRATCH7=0x");
		bmn_hex(uart_puts, u, w[7], 8);
		dc_putc(&*u, '\n');
	}
	dc_puts(u, "rung14: done\n");
}

static void bmn_rung7_hs(struct fdt *f, struct dc_uart *u)
{
	int after = -1, node;

	dc_puts(u, "rung7: init-block handshake\n");
	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		int ilen = 0, len = 0;
		const u8 *iommus = fdt_getprop(f, node, "iommus", &ilen);
		const u8 *reg = fdt_getprop(f, node, "reg", &len);
		struct bmn_bus eng, db;
		struct bmn_dart_pt pt;
		struct bmn_hs hs;
		u32 w[8], sid;
		u64 table;
		int ino, rlen = 0, rc;
		const u8 *rreg;

		after = node;
		if (!reg || len < 16 || !iommus || ilen < 8)
			continue;
		ino = fdt_node_offset_by_phandle(f, fdt_ld32(iommus));
		rreg = ino >= 0 ? fdt_getprop(f, ino, "reg", &rlen) : 0;
		if (!rreg || rlen < 8)
			continue;
		sid = fdt_ld32(iommus + 4);

		dc_puts(u, "  ");
		dc_puts(u, fdt_node_name(f, node));
		dc_puts(u, ":\n");
		/* the handshake lives in the engine window: T8152
		 * engine_pa = asc_pa - 0x1600000 for both engines */
		bmn_bus_mmio_init(&eng, fdt_ld64(reg) - 0x1600000);
		bmn_hs_read(&eng, w);
		dc_puts(u, "    SCRATCH0..3 = 0x");
		bmn_hex(uart_puts, u, w[0], 8);
		dc_puts(u, " 0x");
		bmn_hex(uart_puts, u, w[1], 8);
		dc_puts(u, " 0x");
		bmn_hex(uart_puts, u, w[2], 8);
		dc_puts(u, " 0x");
		bmn_hex(uart_puts, u, w[3], 8);
		dc_puts(u, " SCRATCH7=0x");
		bmn_hex(uart_puts, u, w[7], 8);
		dc_putc(&*u, '\n');

		hs.fw_iova = BMN_HS_FW_IOVA;
		hs.cfg_size = 0x380000;
		rc = bmn_hs_plan(w, &hs);
		if (rc) {
			dc_puts(u, "    plan refused rc=");
			bmn_dec(uart_puts, u, -rc);
			dc_putc(&*u, '\n');
			continue;
		}
		if (hs.ipc_size > sizeof(bmn_hs_ipc) ||
		    hs.heap_size > sizeof(bmn_hs_heap)) {
			dc_puts(u, "    surfaces exceed static arenas\n");
			continue;
		}

		for (int j = 0; j < DART_NPTE; j++)
			bmn_dart_pgd[j] = 0;
		pt.pgd = bmn_dart_pgd;
		pt.pgd_pa = (u64)bmn_dart_pgd;
		pt.arena_va = (u64 *)bmn_dart_arena;
		pt.arena_pa = (u64)bmn_dart_arena;
		pt.arena_len = sizeof(bmn_dart_arena);
		pt.arena_used = 0;
		hs.pool_iova = 0x2000000;
		hs.ipc_iova = 0x2100000;
		hs.heap_iova = 0x2200000;
		hs.pool_va = bmn_hs_pool;
		if (bmn_pt_map(&pt, hs.pool_iova, (u64)bmn_hs_pool,
			       HS_POOL_SIZE, 0) ||
		    bmn_pt_map(&pt, hs.ipc_iova, (u64)bmn_hs_ipc,
			       hs.ipc_size, 0) ||
		    (hs.heap_size &&
		     bmn_pt_map(&pt, hs.heap_iova, (u64)bmn_hs_heap,
				hs.heap_size, 0)) ||
		    bmn_pt_map(&pt, 0x3000000, (u64)bmn_mal_arena,
			       sizeof(bmn_mal_arena), 0) ||
		    bmn_pt_map(&pt, BMN_PROG_IOVA, (u64)bmn_prog_arena,
			       sizeof(bmn_prog_arena), 0)) {
			dc_puts(u, "    surface map failed\n");
			continue;
		}
		bmn_bus_mmio_init(&db, fdt_ld64(rreg));
		if (bmn_dart_enable(&db, sid, pt.pgd_pa, 0, uart_puts, u))
			continue;

		bmn_hs_block(&hs, w[1], w[3]);
		bmn_hs_publish(&eng, hs.pool_iova);
		table = bmn_hs_wait(&eng, hs.pool_iova, 4000, uart_puts, u);
		dc_puts(u, "    table=0x");
		bmn_hex(uart_puts, u, table, 0);
		dc_putc(&*u, '\n');
		if (!table)
			continue;

		/* rung 8 (chained): the table must sit in a surface we
		 * mapped — resolve it to a CPU pointer, validate the 8
		 * entries, mark the H2T slots host-owned, SCRATCH3. */
		{
			u8 *tv = 0;
			u64 ti = 0, ts = 0;
			struct bmn_chan ch;

			if (table >= hs.pool_iova &&
			    table < hs.pool_iova + HS_POOL_SIZE) {
				tv = bmn_hs_pool; ti = hs.pool_iova;
				ts = HS_POOL_SIZE;
			} else if (table >= hs.ipc_iova &&
				   table < hs.ipc_iova + hs.ipc_size) {
				tv = bmn_hs_ipc; ti = hs.ipc_iova;
				ts = hs.ipc_size;
			} else if (hs.heap_size && table >= hs.heap_iova &&
				   table < hs.heap_iova + hs.heap_size) {
				tv = bmn_hs_heap; ti = hs.heap_iova;
				ts = hs.heap_size;
			}
			if (!tv) {
				dc_puts(u, "    table outside our surfaces\n");
				continue;
			}
			rc = bmn_chan_parse(tv, ti, ts, table, &ch);
			if (rc) {
				dc_puts(u, "    chan parse refused rc=");
				bmn_dec(uart_puts, u, -rc);
				dc_putc(&*u, '\n');
				continue;
			}
			for (int j = 0; j < CH_COUNT; j++) {
				dc_puts(u, "    ch ");
				bmn_dec(uart_puts, u, j);
				dc_puts(u, " ");
				dc_puts(u, ch.names[j]);
				dc_puts(u, " type ");
				bmn_dec(uart_puts, u, ch.rings[j].type);
				dc_puts(u, " bit ");
				bmn_dec(uart_puts, u, ch.rings[j].bit);
				dc_puts(u, " slots 0x");
				bmn_hex(uart_puts, u, ch.rings[j].slots, 0);
				dc_putc(&*u, '\n');
			}
			bmn_chan_own(&ch);
			dc_puts(u, "    SCRATCH3 ");
			if (bmn_chan_ready(&eng, 4000)) {
				dc_puts(u, "stuck\n");
				continue;
			}
			dc_puts(u, "cleared\n");

			/* rung 9 (chained): IO-ring commands — PRINT_ENABLE
			 * then CONFIG_GET, each a 64-byte slot + doorbell.
			 * SHAREDMALLOC answers come out of a bump arena. */
			{
				struct bmn_iocmd io;
				u16 ack = 0;

				bmn_mal_used = 0;
				if (bmn_iocmd_init(&io, &ch, bmn_hs_pool,
						   hs.pool_iova)) {
					dc_puts(u, "    no IO ring\n");
					continue;
				}
				io.mal_alloc = bmn_mal_alloc;
				io.mal_free = bmn_mal_free;
				io.mal_ctx = &hs;
				rc = bmn_iocmd(&eng, &io, CSNE_PRINT_ENABLE,
					       12, 1, 0, 4000, &ack);
				dc_puts(u, "    PRINT_ENABLE rc=");
				bmn_dec(uart_puts, u, -rc);
				dc_puts(u, " ack 0x");
				bmn_hex(uart_puts, u, ack, 4);
				dc_putc(&*u, '\n');
				if (rc)
					continue;
				ack = 0;
				rc = bmn_iocmd(&eng, &io, CSNE_CONFIG_GET,
					       12, 0, 0, 4000, &ack);
				dc_puts(u, "    CONFIG_GET rc=");
				bmn_dec(uart_puts, u, -rc);
				dc_puts(u, " ack 0x");
				bmn_hex(uart_puts, u, ack, 4);
				dc_puts(u, " reply+8=0x");
				bmn_hex(uart_puts, u, ((u32 *)io.cmd_va)[2], 8);
				dc_putc(&*u, '\n');

				/* rung 10 (chained): first program
				 * submit — the q0-style pack when one is
				 * staged (weak pack symbols; the kr packs
				 * stay out until the 4 MiB blob wedge is
				 * answered on M6). One unanswered command
				 * is engine-quarantine territory, so the
				 * rung only runs inside a Main word. */
				if (!bmn_prog_pack_n) {
					dc_puts(u, "    rung10: no pack staged\n");
				} else {
					const char *why = 0;
					struct bmn_anep pd;
					struct bmn_prog_surfaces sf;
					u32 prog = 0, proc = 0;

					bmn_prog_used = 0;
					rc = bmn_anep_parse(bmn_prog_pack_blob,
							    bmn_prog_pack_n,
							    &pd, &why);
					if (rc) {
						dc_puts(u, "    rung10 pack: ");
						dc_puts(u, why);
						dc_putc(&*u, '\n');
						continue;
					}
					rc = bmn_prog_stage(&pd,
							    bmn_prog_pack_blob,
							    bmn_prog_pack_n,
							    bmn_prog_alloc, 0,
							    PROG_TEXT_CONST,
							    &sf, &why);
					if (rc) {
						dc_puts(u, "    rung10 stage: ");
						dc_puts(u, why);
						dc_putc(&*u, '\n');
						continue;
					}
					bmn_iocmd_buf(&io,
						      bmn_hs_pool + PROG_CMD_OFF,
						      hs.pool_iova + PROG_CMD_OFF,
						      PROG_BLOCK);
					rc = bmn_prog_run(&eng, &io, &ch,
							  sf.sec, (int)sf.nsec,
							  sf.kern_iova, sf.io,
							  (int)sf.nio,
							  bmn_prog_resolve, &hs,
							  4000, &prog, &proc);
					dc_puts(u, "    rung10 prog=0x");
					bmn_hex(uart_puts, u, prog, 8);
					dc_puts(u, " proc=0x");
					bmn_hex(uart_puts, u, proc, 8);
					dc_puts(u, " rc=");
					bmn_dec(uart_puts, u, -rc);
					dc_putc(&*u, '\n');
					rung_prog_submits++;
					rung_prog_fail += rc != 0;
					/* rung11: on a clean run read each io surface
					 * back and print an FNV-1a-64 digest + head
					 * bytes; dir==1 is the output to compare
					 * across engines and against the driver-side
					 * q0 receipt (cbench digest
					 * b93a0c83ce3b6325). */
					if (!rc) {
						rung11_dump(u, &sf);

						/* rung 12 (chained): repeat submit —
						 * re-sentinel the outputs, run the same
						 * pack through a fresh LOAD+CREATE+CALL
						 * on this engine, read back; match=
						 * compares against the first run. */
						{
							u32 k;
							for (k = 0; k < sf.nio; k++)
								if (sf.io[k].dir == 1) {
									u64 n;
									for (n = 0; n < sf.io[k].size; n++)
										sf.io_va[k][n] = 0xa5;
								}
						}
						dc_puts(u, "    rung12 second submit:\n");
						rc = bmn_prog_run(&eng, &io, &ch,
								  sf.sec, (int)sf.nsec,
								  sf.kern_iova, sf.io,
								  (int)sf.nio,
								  bmn_prog_resolve, &hs,
								  4000, &prog, &proc);
						dc_puts(u, "    rung12 prog=0x");
						bmn_hex(uart_puts, u, prog, 8);
						dc_puts(u, " proc=0x");
						bmn_hex(uart_puts, u, proc, 8);
						dc_puts(u, " rc=");
						bmn_dec(uart_puts, u, -rc);
						dc_putc(&*u, '\n');
						rung_prog_submits++;
						rung_prog_fail += rc != 0;
						if (!rc)
							rung11_dump(u, &sf);
					}
				}
			}
		}
	}
	dc_puts(u, "rung7: done\n");
}

/* One-line rollup after every submit rung (10/12/13) has run — the
 * feed's verify step greps this line. */
static void bmn_result_line(struct dc_uart *u)
{
	if (!rung_prog_submits)
		return;
	dc_puts(u, "rung11/12 RESULT submits=");
	bmn_dec(uart_puts, u, rung_prog_submits);
	dc_puts(u, " submit_rc=");
	bmn_dec(uart_puts, u, rung_prog_fail);
	dc_puts(u, " cmp=");
	bmn_dec(uart_puts, u, rung11_cmp_slots);
	dc_puts(u, " mismatch=");
	bmn_dec(uart_puts, u, rung11_cmp_bad);
	dc_puts(u, " gold_bad=");
	bmn_dec(uart_puts, u, rung11_gold_bad);
	dc_puts(u, " stray=");
	bmn_dec(uart_puts, u, rung13_stray);
	dc_puts(u, " unwind=");
	bmn_dec(uart_puts, u, rung_unwind_bad);
	dc_putc(&*u, '\n');
}

void bmn_main(void)
{
	struct dc_uart u;
	struct fdt f;

	dc_uart_init(&u, DC_DATA_BASE);
	dc_puts(&u, "\n*** bm-ane-rung0 payload alive BUILD=" BMN_BUILD_ID " ***\n");

	if (fdt_open((const void *)fdt_pa, &f) != 0) {
		dc_puts(&u, "bm-ane-rung0: x0 is not an FDT (magic check failed); halting\n");
		return;
	}
	dc_puts(&u, "bm-ane-rung0: FDT at 0x");
	{
		struct dc_uart *up = &u;
		bmn_hex(uart_puts, up, fdt_pa, 0);
	}
	dc_putc(&u, '\n');

	if (bmn_dump_ane(&f, uart_puts, &u) == 0)
		dc_puts(&u, "bm-ane-rung0: no ane@ nodes in the handed FDT\n");

	bmn_rung1_psd(&f, &u);
	bmn_rung2_read(&f, &u);
	bmn_rung3_dart(&f, &u);
	bmn_rung4_po(&f, &u);
	bmn_rung5_rtkit(&f, &u);
	bmn_rung6_dartmap(&f, &u);
	bmn_rung7_hs(&f, &u);
	bmn_rung13_dual(&f, &u);
	bmn_rung14_probe(&f, &u);
	bmn_result_line(&u);

	dc_puts(&u, "bm-ane-rung0: done, parked\n");
}

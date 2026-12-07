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
 * hand-off and the UART path only. Rungs 1+ (PSD power, engine reads) reuse
 * this skeleton's entry, UART and FDT code.
 */

#include "types.h"
#include "fdt.h"
#include "dump.h"
#include "uart_dc.h"

register u64 fdt_pa asm("x19");

/* DockChannel data window on the M6's prepared tree; the payload also parses
 * the node's own reg so a moved UART shows up in the dump. Writing at the
 * parsed base is the rung-1 change; rung 0 uses the fixed known-good window. */
#define DC_DATA_BASE	0x30812c000ULL

static void uart_puts(void *ctx, const char *s)
{
	dc_puts((struct dc_uart *)ctx, s);
}

void bmn_main(void)
{
	struct dc_uart u;
	struct fdt f;

	dc_uart_init(&u, DC_DATA_BASE);
	dc_puts(&u, "\n*** bm-ane-rung0 payload alive ***\n");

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

	dc_puts(&u, "bm-ane-rung0: done, parked\n");
}

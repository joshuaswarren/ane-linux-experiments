/* Rung-0 dump logic, shared verbatim between the payload and the host-side
 * test. Output goes through a puts-style callback so the same code runs on
 * the DockChannel UART (payload) and stdio (host test).
 */
#ifndef BMN_DUMP_H
#define BMN_DUMP_H

#include "types.h"
#include "fdt.h"

typedef void (*bmn_puts_fn)(void *ctx, const char *s);

/* Runs the full rung-0 dump over @out: banner, dockchannel node, each ane@
 * node's reg windows (decoded with #address-cells/#size-cells = 2), reg-names,
 * ane-type, postoffice fields, iommus and power-domains. Returns the number
 * of ane nodes found. */
int bmn_dump_ane(struct fdt *f, bmn_puts_fn out, void *ctx);

void bmn_hex(bmn_puts_fn out, void *ctx, u64 v, int width);
void bmn_dec(bmn_puts_fn out, void *ctx, u64 v);

#endif

/* PSD (power state device) control for the ANE engines, per
 * docs/baremetal-ane-node-register-map.md (wAY's BMN-REG-1 desk pass,
 * each value cited to the ane_h18 source line).
 *
 * Each ane@ node carries two 0x100-byte PSD windows (reg idx 3/4 = slots
 * 30/31). Power-on: write REQUEST=P0_RUN, poll VALID bit0, then read
 * STATUS until bits 2:0 = 0 (the STATUS read clears the acknowledge).
 */
#ifndef BMN_PSD_H
#define BMN_PSD_H

#include "types.h"
#include "bus.h"

#define PSD_STATUS	0x80	/* bits 2:0 = current state; read clears ack */
#define PSD_REQUEST	0x90
#define PSD_DIAG	0xa0
#define PSD_VALID	0xbc	/* bit 0 = status valid */

#define PSD_STATE_MASK	0x7
#define PSD_P0_RUN	0
#define PSD_P6_RAIL	6

/* ane_h18's psd_timeout_ms is 1000 at the ADT; the payload has no clock —
 * express the bound as a spin budget the caller sizes. */
#define PSD_POLL_BUDGET	0x100000

/* Powers one PSD slot. Returns 0 on reach-RUN, -1 on VALID never setting,
 * -2 on state never converging to the request. */
int bmn_psd_power_on(struct bmn_bus *slot, int target, u32 *status_out);

#endif

/* PSD power-on sequence (register-map proven: ane_h18_main.c pmgr-psd
 * handshake). Write the request, wait for the hardware to mark the status
 * valid, then read STATUS — the read itself clears the acknowledge, which
 * is why the sequence reads rather than edge-masks.
 */
#include "psd.h"

int bmn_psd_power_on(struct bmn_bus *slot, int target, u32 *status_out)
{
	u32 v;

	bmn_wr(slot, PSD_REQUEST, (u32)target);

	v = bmn_poll(slot, PSD_VALID, 1, 1, PSD_POLL_BUDGET);
	if (!(v & 1))
		return -1;

	/* Status convergence: reads of STATUS retire the acknowledge; loop
	 * until the state field equals the request. */
	for (unsigned int i = 0; i < PSD_POLL_BUDGET; i++) {
		v = bmn_rd(slot, PSD_STATUS);
		if ((v & PSD_STATE_MASK) == (u32)target) {
			if (status_out)
				*status_out = v;
			return 0;
		}
	}
	return -2;
}

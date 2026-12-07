/* Rung-2 engine read set (BMN-REG-1 map): read-only proof that the ASC and
 * RVBAR windows are mapped right. Every offset is cited to the ane_h18
 * source; any write at this rung is forbidden.
 */
#ifndef BMN_ENG_H
#define BMN_ENG_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define ENG_SCRATCH(i)	(0x24 + (i) * 4)	/* SCRATCH[0..7] */
#define ENG_CPU_CONTROL	0x0044			/* bit4 = CPU_RUN */
#define ENG_CPU_STATUS	0x0048			/* bit0 RUN bit1 STOP bit2 SHDN */
#define ENG_ASC_STATUS	0x8048
#define ENG_IPI_PENDING	0x18ac000		/* inside the asc window */
#define ENG_RVBAR	0x0			/* rvbar window idx 1 */

/* Fresh-boot CPU_STATUS references (ane_h18.h:49): 0xa from iBoot,
 * 0xd/0xc running, 0xe stopped after a run. */

/* Reads the rung-2 set for one engine and prints it through @out. */
void bmn_eng_dump(struct bmn_bus *asc, struct bmn_bus *rvbar,
		  const char *name, bmn_puts_fn out, void *ctx);

#endif

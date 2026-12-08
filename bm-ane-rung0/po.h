/* Rung-4 postoffice diagnostic (BMN-REG-1 map): reads only, STATUS words
 * never OUTBOX — the last OUTBOX word read pops the firmware's message,
 * so a diagnostic pass must not touch the message words at all. Covers
 * the three candidate channels of ane_h18_stage_power() and the alias
 * bank channel (2 * msgbox-mailbox-num). Every offset is cited to the
 * ane_h18 source; any write at this rung is forbidden.
 */
#ifndef BMN_PO_H
#define BMN_PO_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define PO_STRIDE	0x80		/* bytes per channel (ane_h18.h:53) */
#define PO_STATUS	0x20		/* channel status word (ane_h18.h:54) */
#define PO_RX		0x00		/* outbox; low 4 bits of STATUS = occupancy */
#define PO_TX		0x10		/* inbox; bits 11:8 of STATUS = free slots */
#define PO_MAXMSG	8		/* reads per run (ane_h18.h:56) */
#define PO_NCAND	3		/* candidate channels (ane_h18.h:57) */
#define PO_ALIAS_OFF	0x10000		/* alias bank offset (ane_h18.h:60) */

/* STATUS fields (ane_h18.h:148-152, the T8152 counted FIFO layout). */
#define PO_ST_RX_MASK	0xf		/* RX occupancy in bits 3:0 */
#define PO_ST_TX_SHIFT	8
#define PO_ST_TX_MASK	0xf		/* free TX slots in bits 11:8 */

/* RTKit HELLO constants surfaced for the T8152 readout (ane_h18.h:69-75).
 * The module carries the T6021-confirmed values; whether T8152 answers
 * with the same words is what the first real HELLO must confirm — this
 * rung only reads the mailbox, it sends nothing. */
#define PO_HS_WAKE	0xf7fbdff9u	/* SCRATCH7 wake word */
#define PO_HS_READY	0x08042006u	/* firmware ready word */
#define PO_HS_REQ_LIMIT	0x21		/* SCRATCH0 at/above: host does not go on */

/* Reads each candidate channel's STATUS plus the alias channel's, prints
 * occupancy/free through @out. Never reads OUTBOX (pop side effect) and
 * never writes. */
void bmn_po_scan(struct bmn_bus *mbox, u32 mbox_num, const char *name,
		 bmn_puts_fn out, void *ctx);

#endif

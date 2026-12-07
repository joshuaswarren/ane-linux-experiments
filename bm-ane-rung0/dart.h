/* Rung-3 DART diagnostic (BMN-REG-1 map): read-only. Each engine's iommus
 * property names four DART instances (phandle + stream pairs, stream 0).
 * The low register cluster is shared across the T8020/T8110 families, so
 * it reads on either; the ERROR latch is the survival rule — a landed DART
 * fault hangs the SoC on the next engine read.
 */
#ifndef BMN_DART_H
#define BMN_DART_H

#include "types.h"
#include "bus.h"
#include "dump.h"

#define DART_STREAM_COMMAND	0x20	/* bit2 BUSY, bit20 INVALIDATE */
#define DART_STREAM_SELECT	0x34
#define DART_ERROR		0x40	/* bit31 FLAG */
#define DART_ERROR_ADDR_LO	0x50
#define DART_ERROR_ADDR_HI	0x54
#define DART_STREAMS_ENABLE	0xfc
#define DART_EXC_BITMAP		0x60	/* 8 words = 256 streams, per map */
#define DART_DIAG_WORDS		12	/* read_dart's instance-0 word count */

/* Dumps one DART instance's diagnostic registers through @out. */
void bmn_dart_dump(struct bmn_bus *d, const char *name, u64 base,
		   bmn_puts_fn out, void *ctx);

#endif

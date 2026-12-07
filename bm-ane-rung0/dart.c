/* Rung-3 DART diagnostic — reads only. */
#include "dart.h"

void bmn_dart_dump(struct bmn_bus *d, const char *name, u64 base,
		   bmn_puts_fn o, void *c)
{
	o(c, "  ");
	o(c, name);
	o(c, " @0x");
	bmn_hex(o, c, base, 0);
	o(c, ":\n");

	u32 err = bmn_rd(d, DART_ERROR);
	o(c, "    ERROR        = 0x");
	bmn_hex(o, c, err, 8);
	if (err & 0x80000000U) {
		o(c, "  ** DART FAULT LATCHED — next engine read hangs the SoC **");
	}
	o(c, "\n");
	if (err & 0x80000000U) {
		o(c, "    ERROR_ADDR   = 0x");
		bmn_hex(o, c, bmn_rd(d, DART_ERROR_ADDR_HI), 8);
		bmn_hex(o, c, bmn_rd(d, DART_ERROR_ADDR_LO), 8);
		o(c, "\n");
	}
	o(c, "    STREAM_CMD   = 0x");
	bmn_hex(o, c, bmn_rd(d, DART_STREAM_COMMAND), 8);
	o(c, "\n    STREAMS_EN   = 0x");
	bmn_hex(o, c, bmn_rd(d, DART_STREAMS_ENABLE), 8);
	o(c, "\n    EXC_BITMAP   =");
	for (int i = 0; i < 8; i++) {
		o(c, " 0x");
		bmn_hex(o, c, bmn_rd(d, DART_EXC_BITMAP + i * 4), 8);
	}
	o(c, "\n");
}

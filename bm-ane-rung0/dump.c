/* Rung-0 dump: banner + dockchannel node + every ane@ node's fields, over a
 * puts callback. Identical code runs on the payload's UART and the host test.
 */

#include "dump.h"

static int slen(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

/* width 0 = minimal digits (at least 1); width N = zero-padded to N. */
void bmn_hex(bmn_puts_fn out, void *ctx, u64 v, int width)
{
	char buf[17];
	int i = 0;

	do {
		unsigned int d = v & 0xf;
		buf[i++] = d < 10 ? '0' + d : 'a' + d - 10;
		v >>= 4;
	} while (v || i < width);
	buf[i] = 0;
	for (int lo = 0, hi = i - 1; lo < hi; lo++, hi--) {
		char t = buf[lo];

		buf[lo] = buf[hi];
		buf[hi] = t;
	}
	out(ctx, buf);
}

void bmn_dec(bmn_puts_fn out, void *ctx, u64 v)
{
	char buf[21];
	int i = 0;

	do {
		buf[i++] = '0' + v % 10;
		v /= 10;
	} while (v);
	buf[i] = 0;
	for (int lo = 0, hi = i - 1; lo < hi; lo++, hi--) {
		char t = buf[lo];

		buf[lo] = buf[hi];
		buf[hi] = t;
	}
	out(ctx, buf);
}

static void puts3(bmn_puts_fn o, void *c, const char *a, const char *b, const char *d)
{
	o(c, a);
	o(c, b);
	o(c, d);
}

/* reg cells on T8152's prepared FDT: #address-cells=2, #size-cells=2. */
static void dump_reg(struct fdt *f, int node, bmn_puts_fn o, void *c)
{
	int len = 0, nlen = 0;
	const u8 *reg = fdt_getprop(f, node, "reg", &len);
	const char *names = fdt_getprop(f, node, "reg-names", &nlen);
	int cells = len / 16;
	int ni = 0, noff = 0;

	if (!reg) {
		o(c, "  reg: MISSING\n");
		return;
	}
	for (int i = 0; i < cells; i++) {
		u64 addr = fdt_ld64(reg + i * 16);
		u64 size = fdt_ld64(reg + i * 16 + 8);
		const char *nm = "?";

		if (names && noff < nlen) {
			nm = names + noff;
			noff += slen(nm) + 1;
			ni++;
		}
		o(c, "  reg[");
		bmn_hex(o, c, i, 1);
		o(c, "] ");
		o(c, nm);
		o(c, ": base=0x");
		bmn_hex(o, c, addr, 0);
		o(c, " size=0x");
		bmn_hex(o, c, size, 0);
		o(c, "\n");
	}
}

static void dump_u32_prop(struct fdt *f, int node, const char *name, bmn_puts_fn o, void *c)
{
	int len = 0;
	const u8 *p = fdt_getprop(f, node, name, &len);

	o(c, "  ");
	o(c, name);
	if (!p || len < 4) {
		o(c, ": -");
	} else {
		o(c, " = 0x");
		bmn_hex(o, c, fdt_ld32(p), 8);
	}
	o(c, "\n");
}

static void dump_flag(struct fdt *f, int node, const char *name, bmn_puts_fn o, void *c)
{
	puts3(o, c, "  ", name, fdt_getprop(f, node, name, 0) ? ": present\n" : ": -\n");
}

int bmn_dump_ane(struct fdt *f, bmn_puts_fn o, void *c)
{
	int found = 0, after = -1, node;

	o(c, "bm-ane-rung0: alive\n");

	/* The console device itself, for the receipt: its "data" window is what
	 * the payload writes through. */
	int ser = fdt_node_offset_by_name(f, "serial@30812c000");
	if (ser >= 0) {
		o(c, "serial@30812c000 (apple,dockchannel-uart):\n");
		dump_reg(f, ser, o, c);
	} else {
		o(c, "serial@30812c000: NOT FOUND\n");
	}

	while ((node = fdt_node_offset_by_prefix(f, "ane@", after)) >= 0) {
		const char *nm = fdt_node_name(f, node);

		after = node;
		found++;
		o(c, "node ");
		o(c, nm);
		o(c, ":\n");
		dump_reg(f, node, o, c);
		dump_u32_prop(f, node, "apple,ane-type", o, c);
		dump_u32_prop(f, node, "msgbox-mailbox-num", o, c);
		dump_flag(f, node, "msgbox-using-postoffice", o, c);
		dump_u32_prop(f, node, "power-domains", o, c);

		int ilen = 0;
		const u8 *iommus = fdt_getprop(f, node, "iommus", &ilen);
		o(c, "  iommus:");
		for (int i = 0; i + 8 <= ilen; i += 8) {
			o(c, " 0x");
			bmn_hex(o, c, fdt_ld32(iommus + i), 8);
			o(c, "/");
			bmn_hex(o, c, fdt_ld32(iommus + i + 4), 8);
		}
		o(c, "\n");
	}
	o(c, "bm-ane-rung0: ane nodes found = ");
	bmn_hex(o, c, found, 1);
	o(c, "\n");
	return found;
}

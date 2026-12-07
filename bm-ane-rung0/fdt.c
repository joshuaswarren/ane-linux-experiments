/* Minimal FDT walker. Implements the flattened devicetree structure block:
 * tokens are big-endian u32s; node names and property names are
 * NUL-terminated; everything 4-byte aligned.
 */

#include "fdt.h"

u32 fdt_ld32(const void *p)
{
	const u8 *b = p;
	return ((u32)b[0] << 24) | ((u32)b[1] << 16) | ((u32)b[2] << 8) | b[3];
}

u64 fdt_ld64(const void *p)
{
	return ((u64)fdt_ld32(p) << 32) | fdt_ld32((const u8 *)p + 4);
}

#define T_BEGIN_NODE	1U
#define T_END_NODE	2U
#define T_PROP		3U
#define T_NOP		4U
#define T_END		9U

static int streq(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

static int strprefix(const char *s, const char *pfx)
{
	while (*pfx) {
		if (*s++ != *pfx++)
			return 0;
	}
	return 1;
}

static u32 align4(u32 v)
{
	return (v + 3) & ~3U;
}

/* All node offsets are byte offsets into the structure block, pointing at
 * the node's FDT_BEGIN_NODE tag. */
static u32 tag_at(const struct fdt *f, int off)
{
	if (off < 0 || (u32)off + 4 > f->struct_len)
		return T_END;
	return fdt_ld32(f->struct_blk + off);
}

int fdt_open(const void *base, struct fdt *f)
{
	const u8 *b = base;

	if (!b || fdt_ld32(b) != FDT_MAGIC)
		return -1;
	if (fdt_ld32(b + 0x04) == 0)	/* totalsize must be nonzero */
		return -1;
	f->base = b;
	f->struct_blk = b + fdt_ld32(b + 0x08);	/* off_dt_struct */
	f->struct_len = fdt_ld32(b + 0x24);	/* size_dt_struct */
	f->strings = (const char *)b + fdt_ld32(b + 0x0c); /* off_dt_strings */
	f->strings_len = fdt_ld32(b + 0x20);	/* size_dt_strings */
	return 0;
}

void fdt_iter_init(struct fdt *f, struct fdt_iter *it)
{
	(void)f;
	it->off = 0;
	it->depth = 0;
}

/* After a BEGIN_NODE: byte offset just past the name + alignment. */
static int after_name(const struct fdt *f, int node_off)
{
	const u8 *p = f->struct_blk + node_off + 4;
	int off = node_off + 4;

	while (off < (int)f->struct_len && *p) {
		p++;
		off++;
	}
	return align4(off + 1);
}

int fdt_iter_next(struct fdt *f, struct fdt_iter *it)
{
	int off = it->off;

	/* First call: the root node begins at structure offset 0. */
	if (off == 0 && it->depth == 0) {
		if (tag_at(f, 0) == T_BEGIN_NODE) {
			it->off = after_name(f, 0);
			it->depth = 1;
			return 0;
		}
		return -1;
	}
	for (;;) {
		u32 tag = tag_at(f, off);

		if (tag == T_END)
			return -1;
		off += 4;
		if (tag == T_NOP)
			continue;
		if (tag == T_BEGIN_NODE) {
			const int node_off = off - 4;
			it->off = after_name(f, node_off);
			it->depth++;
			return node_off;
		}
		if (tag == T_END_NODE) {
			if (--it->depth <= 0)
				return -1;
			continue;
		}
		if (tag == T_PROP) {
			/* off sits on the len field here (tag already consumed). */
			u32 len = fdt_ld32(f->struct_blk + off);
			off = align4(off + 8 + len);
			continue;
		}
		return -1;
	}
}

const char *fdt_node_name(struct fdt *f, int offset)
{
	if (tag_at(f, offset) != T_BEGIN_NODE)
		return NULL;
	return (const char *)f->struct_blk + offset + 4;
}

const void *fdt_getprop(struct fdt *f, int offset, const char *name, int *len)
{
	int off = after_name(f, offset);

	for (;;) {
		u32 tag = tag_at(f, off);

		if (tag == T_NOP) {
			off += 4;
			continue;
		}
		if (tag != T_PROP)
			return NULL;
		{
			u32 plen = fdt_ld32(f->struct_blk + off + 4);
			u32 nameoff = fdt_ld32(f->struct_blk + off + 8);
			const char *pname = f->strings + nameoff;
			const void *val = f->struct_blk + off + 12;

			if (nameoff < f->strings_len && streq(pname, name)) {
				if (len)
					*len = plen;
				return val;
			}
			off = align4(off + 12 + plen);
		}
	}
}

int fdt_node_offset_by_name(struct fdt *f, const char *name)
{
	struct fdt_iter it;
	int off;

	fdt_iter_init(f, &it);
	while ((off = fdt_iter_next(f, &it)) >= 0) {
		const char *n = fdt_node_name(f, off);
		if (n && streq(n, name))
			return off;
	}
	return -1;
}

int fdt_node_offset_by_phandle(struct fdt *f, u32 phandle)
{
	struct fdt_iter it;
	int off;

	fdt_iter_init(f, &it);
	while ((off = fdt_iter_next(f, &it)) >= 0) {
		int len = 0;
		const u8 *p = fdt_getprop(f, off, "phandle", &len);

		if (p && len >= 4 && fdt_ld32(p) == phandle)
			return off;
	}
	return -1;
}

int fdt_node_offset_by_prefix(struct fdt *f, const char *prefix, int start_after)
{
	struct fdt_iter it;
	int off;
	bool past = start_after < 0;

	fdt_iter_init(f, &it);
	while ((off = fdt_iter_next(f, &it)) >= 0) {
		if (!past) {
			if (off == start_after)
				past = true;
			continue;
		}
		const char *n = fdt_node_name(f, off);
		if (n && strprefix(n, prefix))
			return off;
	}
	return -1;
}

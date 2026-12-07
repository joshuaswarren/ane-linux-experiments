/* Minimal read-only flattened-device-tree walker for the rung-0 payload.
 * Parses the FDT the Aura stage-2 hand-off passes in x0 (kboot's prepared
 * tree, not the ADT — the doc's "ADT ane node" lands here as the FDT ane
 * node with the same properties). No allocation, no libc: safe to compile
 * for both the freestanding payload and the host-side unit test.
 */
#ifndef BMN_FDT_H
#define BMN_FDT_H

#include "types.h"

#define FDT_MAGIC	0xd00dfeedU

struct fdt {
	const u8 *base;
	const u8 *struct_blk;
	u32 struct_len;
	const char *strings;
	u32 strings_len;
};

/* Document-order cursor: init with fdt_iter_init, then fdt_iter_next yields
 * each node's structure-block offset until 0. Depth is tracked internally. */
struct fdt_iter {
	int off;
	int depth;
};

/* Returns 0 and fills @f when @base is a readable FDT header, else -1. */
int fdt_open(const void *base, struct fdt *f);

void fdt_iter_init(struct fdt *f, struct fdt_iter *it);
/* Next node in document order: returns its structure-block offset, or -1. */
int fdt_iter_next(struct fdt *f, struct fdt_iter *it);

const char *fdt_node_name(struct fdt *f, int offset);
int fdt_node_offset_by_name(struct fdt *f, const char *name);
int fdt_node_offset_by_prefix(struct fdt *f, const char *prefix, int start_after);
/* Node whose "phandle" property equals @phandle, or -1. */
int fdt_node_offset_by_phandle(struct fdt *f, u32 phandle);

/* Property lookup: returns the property's value pointer and byte length in
 * @len (may be NULL), or NULL when absent. */
const void *fdt_getprop(struct fdt *f, int offset, const char *name, int *len);

/* Big-endian cell loads. */
u32 fdt_ld32(const void *p);
u64 fdt_ld64(const void *p);

#endif

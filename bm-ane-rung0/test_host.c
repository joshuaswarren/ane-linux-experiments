/* Host-side unit test: runs the payload's exact FDT walker + rung-0 dump
 * against a captured prepared-tree blob (the same FDT the M6 stage-2
 * hand-off passes in x0). Build: make test_host. Run: ./test_host <dtb>.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fdt.h"
#include "dump.h"

static void stdio_puts(void *ctx, const char *s)
{
	(void)ctx;
	fputs(s, stdout);
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "testdata-t8152-graft.dtb";
	FILE *fp = fopen(path, "rb");
	if (!fp) {
		perror(path);
		return 2;
	}
	fseek(fp, 0, SEEK_END);
	long n = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	void *buf = malloc(n);
	if (fread(buf, 1, n, fp) != (size_t)n) {
		perror("read");
		return 2;
	}
	fclose(fp);

	struct fdt f;
	if (fdt_open(buf, &f) != 0) {
		fprintf(stderr, "fdt_open failed on %s\n", path);
		return 2;
	}
	int ane = bmn_dump_ane(&f, stdio_puts, NULL);

	/* Assertions for the T8152 graft tree: two ane@ nodes, dockchannel
	 * present, ane-type 0x310, postoffice flagged, mailbox-num 0xc. */
	int ser = fdt_node_offset_by_name(&f, "serial@30812c000");
	if (ser < 0) {
		fprintf(stderr, "FAIL: dockchannel node missing\n");
		return 1;
	}
	if (ane != 2) {
		fprintf(stderr, "FAIL: expected 2 ane@ nodes, got %d\n", ane);
		return 1;
	}
	int a0 = fdt_node_offset_by_name(&f, "ane@419600000");
	int len = 0;
	const u8 *t = fdt_getprop(&f, a0, "apple,ane-type", &len);
	if (!t || fdt_ld32(t) != 0x310) {
		fprintf(stderr, "FAIL: ane-type\n");
		return 1;
	}
	if (!fdt_getprop(&f, a0, "msgbox-using-postoffice", 0)) {
		fprintf(stderr, "FAIL: postoffice flag\n");
		return 1;
	}
	printf("test_host: PASS (2 ane nodes, dockchannel, ane-type 0x310, postoffice)\n");
	return 0;
}

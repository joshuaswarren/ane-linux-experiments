"""Regression tests for tools/ane_fw_validate.h structural checks.

The kernel loader and h14_fwload_regression.c share this validator. These
tests synthesise payloads with the pinned layout and pass the same digest as
expected and actual, so the structural checks under test are what fire.
"""

import struct
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).parent.parent
HEADER = ROOT / "tools" / "ane_fw_validate.h"

BLOB_SIZE = 0x1A4000
SIZEOF_CMDS = 0xAE8
SEG_CMD_SIZE = 72
PINNED = {
    "__TEXT": (0x000000, 0x0E8000, 0x004000, 0x0E8000),
    "__DATA": (0x0E8000, 0x284000, 0x0EC000, 0x0B8000),
    "__DATA_CONST": (0x36C000, 0x000000, 0x1A4000, 0x000000),
}

# Kernel caller passes segs[3]; the guard catches writes past it.
HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;
static u32 get_unaligned_le32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 get_unaligned_le64(const u8 *p) { u64 v; memcpy(&v, p, 8); return v; }
#include "ane_fw_validate.h"
static struct { struct ane_fw_seg segs[ANE_FW_NSEGS]; u8 guard[512]; } out;
int main(int argc, char **argv)
{
	static u8 blob[ANE_FW_BLOB_SIZE + 1];
	u8 sha[32] = { 0 };
	const char *reason = NULL;
	u64 entry;
	FILE *f = fopen(argv[1], "rb");
	size_t len = fread(blob, 1, sizeof(blob), f);
	int got = ane_fw_validate_blob(blob, len, sha, sha, out.segs, &entry, &reason);
	for (size_t i = 0; i < sizeof(out.guard); i++)
		if (out.guard[i]) { puts("OVERFLOW"); return 3; }
	if (got) {
		puts(reason);
		return 1;
	}
	printf("PASS");
	for (int i = 0; i < ANE_FW_NSEGS; i++)
		printf(" %s@%#llx+%#llx", out.segs[i].name,
		       (unsigned long long)out.segs[i].vmaddr,
		       (unsigned long long)out.segs[i].filesize);
	puts("");
	return 0;
}
"""


@pytest.fixture(scope="module")
def validator(tmp_path_factory):
    work = tmp_path_factory.mktemp("fwvalidate")
    src = work / "harness.c"
    src.write_text(HARNESS)
    exe = work / "harness"
    subprocess.run(
        ["gcc", "-O0", "-Wall", "-I", str(HEADER.parent), "-o", str(exe), str(src)],
        check=True,
    )

    def run(blob):
        path = work / "blob.bin"
        path.write_bytes(blob)
        result = subprocess.run([str(exe), str(path)], capture_output=True, text=True)
        return result.returncode, result.stdout.strip()

    return run


def segment(name, cmdsize=SEG_CMD_SIZE):
    vmaddr, vmsize, fileoff, filesize = PINNED[name]
    body = name.encode().ljust(16, b"\0") + struct.pack("<4Q", vmaddr, vmsize, fileoff, filesize)
    body += b"\0" * (SEG_CMD_SIZE - 8 - len(body))
    return struct.pack("<II", 0x19, cmdsize) + body


def unixthread(pc=0):
    state = b"\0" * (32 * 8) + struct.pack("<Q", pc)
    body = struct.pack("<II", 6, 66) + state
    return struct.pack("<II", 0x5, 8 + len(body)) + body


def filler(size):
    return struct.pack("<II", 0x26, size) + b"\0" * (size - 8)


def image(commands, tail=b""):
    """Pad the command list to 7 commands and SIZEOF_CMDS bytes."""
    used = sum(len(c) for c in commands)
    fill_count = 7 - len(commands)
    remaining = SIZEOF_CMDS - used
    fills = []
    for index in range(fill_count):
        size = remaining if index == fill_count - 1 else (remaining // fill_count) & ~7
        fills.append(filler(size))
        remaining -= size
    cmds = b"".join(commands + fills)
    assert len(cmds) == SIZEOF_CMDS
    header = struct.pack("<IIIIIIII", 0xFEEDFACF, 0x0100000C, 0, 5, 7, SIZEOF_CMDS, 0x200001, 0)
    blob = header + cmds + tail
    return blob + b"\0" * (BLOB_SIZE - len(blob))


def test_pinned_layout_passes_with_segments_in_table_order(validator):
    blob = image([segment("__DATA_CONST"), segment("__TEXT"), segment("__DATA"), unixthread()])
    assert validator(blob) == (
        0, "PASS __TEXT@0+0xe8000 __DATA@0xe8000+0xb8000 __DATA_CONST@0x36c000+0"
    )


def test_wrapping_cmdsize_is_rejected(validator):
    # The fifth command's size wraps off back to the thread command, so a
    # five-command body would otherwise be walked as seven commands.
    head = [segment("__TEXT"), segment("__DATA"), segment("__DATA_CONST")]
    thread = unixthread()
    back = len(thread)
    wrap = struct.pack("<II", 0x26, (1 << 32) - back) + b"\0" * 8
    header = struct.pack("<IIIIIIII", 0xFEEDFACF, 0x0100000C, 0, 5, 7, SIZEOF_CMDS, 0x200001, 0)
    blob = header + b"".join(head) + thread + wrap
    blob += b"\0" * (BLOB_SIZE - len(blob))
    code, reason = validator(blob)
    assert code == 1, reason


def test_duplicated_segment_is_rejected(validator):
    blob = image([segment("__TEXT"), segment("__TEXT"), segment("__DATA_CONST"), unixthread()])
    code, reason = validator(blob)
    assert code == 1, reason


def test_extra_segment_is_rejected_without_overflowing_segs_out(validator):
    blob = image([
        segment("__TEXT"), segment("__DATA"), segment("__DATA_CONST"),
        segment("__DATA_CONST"), segment("__DATA_CONST"), unixthread(),
    ])
    code, reason = validator(blob)
    assert code == 1, reason


def test_segment_fields_are_not_read_past_the_command(validator):
    # A truncated LC_SEGMENT_64 ends the command area; its fields would come
    # from the bytes after it, which here hold a pinned __DATA_CONST body.
    truncated = segment("__DATA_CONST", cmdsize=8)[:8]
    commands = [segment("__TEXT"), segment("__DATA"), unixthread()]
    used = sum(len(c) for c in commands) + 3 * 8
    cmds = b"".join(commands + [filler(8), filler(8), filler(SIZEOF_CMDS - used), truncated])
    tail = segment("__DATA_CONST")[8:]
    header = struct.pack("<IIIIIIII", 0xFEEDFACF, 0x0100000C, 0, 5, 7, SIZEOF_CMDS, 0x200001, 0)
    blob = header + cmds + tail
    blob += b"\0" * (BLOB_SIZE - len(blob))
    code, reason = validator(blob)
    assert code == 1, reason

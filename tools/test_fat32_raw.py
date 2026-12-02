"""Tests for tools/fat32-raw.py directory entry parsing."""

import importlib.util
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location("fat32_raw", Path(__file__).with_name("fat32-raw.py"))
FAT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(FAT)


def checksum(short11):
    total = 0
    for byte in short11:
        total = (((total & 1) << 7) + (total >> 1) + byte) & 0xFF
    return total


def lfn(name, short11, first=0x41):
    """One long-name entry (names up to 13 characters)."""
    units = (name.encode("utf-16le") + b"\0\0").ljust(26, b"\xff")
    e = bytearray(32)
    e[0] = first
    e[1:11] = units[0:10]
    e[11] = 0x0F
    e[13] = checksum(short11)
    e[14:26] = units[10:22]
    e[28:32] = units[22:26]
    return bytes(e)


def short(short11, deleted=False):
    e = bytearray(32)
    e[0:11] = short11
    if deleted:
        e[0] = 0xE5
    return bytes(e)


def entries(*records):
    fat = FAT.Fat32.__new__(FAT.Fat32)
    fat.read_chain = lambda clus: b"".join(records) + bytes(32)
    return fat.entries(2)


class EntryNames(unittest.TestCase):
    def test_long_name_applies_to_its_short_entry(self):
        out = entries(lfn("Keep.txt", b"KEEP    TXT"), short(b"KEEP    TXT"))
        self.assertEqual([e["name"] for e in out], ["Keep.txt"])

    def test_long_name_of_a_deleted_entry_does_not_leak(self):
        out = entries(
            lfn("Gone.txt", b"GONE    TXT"),
            short(b"GONE    TXT", deleted=True),
            short(b"KEEP    TXT"),
        )
        self.assertEqual([e["name"] for e in out], ["KEEP.TXT"])

    def test_orphan_long_name_is_ignored(self):
        out = entries(lfn("Other.txt", b"OTHER   TXT"), short(b"KEEP    TXT"))
        self.assertEqual([e["name"] for e in out], ["KEEP.TXT"])


if __name__ == "__main__":
    unittest.main()

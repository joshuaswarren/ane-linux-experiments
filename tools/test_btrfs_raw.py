"""Tests for tools/btrfs-raw.py file assembly from extents."""

import importlib.util
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location("btrfs_raw", Path(__file__).with_name("btrfs-raw.py"))
BTRFS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BTRFS)

DISK = {0x10000: b"AAAA", 0x20000: b"BBBB"}


def reader(size, extents):
    fs = BTRFS.Btrfs.__new__(BTRFS.Btrfs)
    fs.inode = lambda tree, ino: (size, 0, 0o100644)
    fs.extents = lambda tree, ino: extents
    fs.read_logical = lambda logical, length: DISK[logical][:length]
    return fs


def reg(bytenr, num):
    return ("reg", bytenr, num, 0, num, 0)


class ReadFileHoles(unittest.TestCase):
    def test_implicit_hole_reads_as_zeros(self):
        fs = reader(12, [(0, reg(0x10000, 4)), (8, reg(0x20000, 4))])
        self.assertEqual(fs.read_file(5, 257), b"AAAA" + bytes(4) + b"BBBB")

    def test_explicit_hole_extent_reads_as_zeros(self):
        fs = reader(12, [(0, reg(0x10000, 4)), (4, reg(0, 4)), (8, reg(0x20000, 4))])
        self.assertEqual(fs.read_file(5, 257), b"AAAA" + bytes(4) + b"BBBB")

    def test_trailing_hole_keeps_the_file_size(self):
        fs = reader(8, [(0, reg(0x10000, 4))])
        self.assertEqual(fs.read_file(5, 257), b"AAAA" + bytes(4))

    def test_tail_starts_inside_an_extent(self):
        fs = reader(12, [(0, reg(0x10000, 4)), (8, reg(0x20000, 4))])
        self.assertEqual(fs.read_file(5, 257, tail=6), bytes(2) + b"BBBB")


if __name__ == "__main__":
    unittest.main()

"""Tests for tools/staged-task-stream.py task bounds.

parse_stream passes each task the absolute base of the next task as its
bound; the record walk must stop there for every task, not only task 0.
"""

import importlib.util
import struct
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "staged_task_stream", Path(__file__).with_name("staged-task-stream.py")
)
STS = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(STS)

SLOT = 0x100


def task(next_base, terminated):
    """One task slot: header with its next pointer, then 8-byte records."""
    body = bytearray(STS.H13_HEADER_SIZE)
    struct.pack_into("<II", body, 0, 0x100, 0)
    struct.pack_into("<I", body, 0x1C, next_base)
    record = struct.pack("<II", 0x100, 0x1)
    while len(body) + len(record) <= SLOT:
        body += record
    if terminated:
        body[-len(record):] = bytes(len(record))
    return bytes(body)


def stream(*terminated):
    count = len(terminated)
    return b"".join(
        task((i + 1) * SLOT if i + 1 < count else 0, term)
        for i, term in enumerate(terminated)
    )


class ParseStreamBounds(unittest.TestCase):
    def test_unterminated_task_filling_its_slot_is_accepted(self):
        tasks = STS.parse_stream(stream(True, False), 2)
        self.assertEqual(tasks[1]["end"], SLOT)

    def test_record_walk_stops_at_the_next_task(self):
        tasks = STS.parse_stream(stream(True, False, True), 3)
        self.assertEqual(tasks[1]["end"], SLOT)
        self.assertEqual(len(tasks[1]["records"]), len(tasks[0]["records"]) + 1)

    def test_backward_link_keeps_the_task_records(self):
        # chain 0 -> 0x200 -> 0x100: the task at 0x200 ends at the stream end
        content = task(2 * SLOT, True) + task(0, True) + task(SLOT, True)
        mutated, tasks, _ = STS.zero_gaps(content, 3)
        self.assertEqual([t["base"] for t in tasks], [0, 2 * SLOT, SLOT])
        self.assertEqual(len(tasks[1]["records"]), len(tasks[0]["records"]))
        self.assertEqual(mutated, content)


if __name__ == "__main__":
    unittest.main()

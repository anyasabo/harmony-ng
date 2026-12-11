#!/usr/bin/env python3
"""build/check_elf_stack.py on small ELF headers made here (no compiler needed)."""

from __future__ import annotations

import importlib.util
import pathlib
import struct
import tempfile
import unittest

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("check_elf_stack", REPO_DIR / "build" / "check_elf_stack.py")
assert spec and spec.loader
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)

PT_LOAD = 1


def elf32(end: str, phdrs: list[tuple[int, int]]) -> bytes:
    """An ELF32 header plus program headers of (p_type, p_flags), as MIPS big-endian builds have."""
    ident = b"\x7fELF" + bytes([1, 1 if end == "<" else 2, 1]) + bytes(9)
    head = ident + struct.pack(end + "HHIIIIIHHHHHH", 2, 8, 1, 0, 52, 0, 0, 52, 32, len(phdrs), 40, 0, 0)
    return head + b"".join(struct.pack(end + "IIIIIIII", t, 0, 0, 0, 0, 0, f, 0) for t, f in phdrs)


def elf64(phdrs: list[tuple[int, int]]) -> bytes:
    ident = b"\x7fELF" + bytes([2, 1, 1]) + bytes(9)
    head = ident + struct.pack("<HHIQQQIHHHHHH", 2, 62, 1, 0, 64, 0, 0, 64, 56, len(phdrs), 64, 0, 0)
    return head + b"".join(struct.pack("<IIQQQQQQ", t, f, 0, 0, 0, 0, 0, 0) for t, f in phdrs)


class StackFlags(unittest.TestCase):
    def test_mips_big_endian_rw(self):
        self.assertEqual(check.stack_flags(elf32(">", [(PT_LOAD, 5), (check.PT_GNU_STACK, 6)])), 6)

    def test_mips_big_endian_rwx(self):
        self.assertEqual(check.stack_flags(elf32(">", [(check.PT_GNU_STACK, 7)])), 7)

    def test_little_endian_and_64_bit(self):
        self.assertEqual(check.stack_flags(elf32("<", [(check.PT_GNU_STACK, 6)])), 6)
        self.assertEqual(check.stack_flags(elf64([(PT_LOAD, 5), (check.PT_GNU_STACK, 7)])), 7)

    def test_no_stack_header(self):
        self.assertIsNone(check.stack_flags(elf32(">", [(PT_LOAD, 5)])))

    def test_not_elf(self):
        with self.assertRaises(ValueError):
            check.stack_flags(b"#!/bin/sh\n")


class Main(unittest.TestCase):
    def run_main(self, data: bytes) -> int:
        with tempfile.NamedTemporaryFile() as f:
            f.write(data)
            f.flush()
            return check.main([f.name])

    def test_exit_codes(self):
        self.assertEqual(self.run_main(elf32(">", [(check.PT_GNU_STACK, 6)])), 0)
        self.assertEqual(self.run_main(elf32(">", [(check.PT_GNU_STACK, 7)])), 1)
        self.assertEqual(self.run_main(elf32(">", [(PT_LOAD, 5)])), 1)

    def test_a_file_that_is_not_elf_fails_with_a_message(self):
        self.assertEqual(self.run_main(b"#!/bin/sh\n"), 1)
        self.assertEqual(self.run_main(b"\x7fELF\x01\x02"), 1)


if __name__ == "__main__":
    unittest.main()

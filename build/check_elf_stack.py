#!/usr/bin/env python3
"""Fail if an ELF file has an executable stack.

An object without a .note.GNU-stack section (in the Bootlin uClibc toolchains: some libgcc and
libc objects) makes the linker mark the whole program "stack executable" (PT_GNU_STACK with PF_X,
or no PT_GNU_STACK at all). build/compile_all.sh links with -z noexecstack; CI runs this check on
its output so that a new object or flag cannot bring the executable stack back.

Usage: build/check_elf_stack.py FILE...
"""

from __future__ import annotations

import struct
import sys

PT_GNU_STACK = 0x6474E551
PF_X = 0x1


def stack_flags(data: bytes) -> int | None:
    """The p_flags of PT_GNU_STACK, or None if the file has no such header."""
    if data[:4] != b"\x7fELF" or data[5] not in (1, 2):
        raise ValueError("not an ELF file")
    is64 = data[4] == 2
    end = {1: "<", 2: ">"}[data[5]]
    if is64:
        phoff, = struct.unpack_from(end + "Q", data, 0x20)
        phentsize, phnum = struct.unpack_from(end + "HH", data, 0x36)
    else:
        phoff, = struct.unpack_from(end + "I", data, 0x1C)
        phentsize, phnum = struct.unpack_from(end + "HH", data, 0x2A)
    for i in range(phnum):
        off = phoff + i * phentsize
        p_type, = struct.unpack_from(end + "I", data, off)
        if p_type != PT_GNU_STACK:
            continue
        # p_flags is the second word in ELF64 and the seventh in ELF32
        p_flags, = struct.unpack_from(end + "I", data, off + (4 if is64 else 24))
        return p_flags
    return None


def main(paths: list[str]) -> int:
    bad = 0
    for path in paths:
        try:
            with open(path, "rb") as f:
                flags = stack_flags(f.read())
        except (OSError, ValueError, KeyError, struct.error) as e:
            print(f"{path}: cannot read the ELF program headers: {e!r}")
            bad += 1
            continue
        if flags is None or flags & PF_X:
            print(f"{path}: executable stack (PT_GNU_STACK {'missing' if flags is None else hex(flags)})")
            bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env python3
"""Finds the game's accesses to the GBA's I/O registers in the linked program and writes their
addresses into it, so that the program patches them at start (source/os_3ds.c, "Patching").

    io_sites.py OBJDUMP PROGRAM.elf [--list]

Without this each instruction that touches a register raises a data abort the first time it runs,
and the console's kernel now and then freezes the whole console while delivering one. The registers
are at constant addresses, so most of those instructions can be told from the code: the values
the registers hold are followed through each function (constants from literals, moves, additions).
What is missed (an address passed to a function) is trapped and patched when it runs, as before; an
instruction found here by mistake goes back to the original one after a few plain accesses.
"""

import re
import struct
import subprocess
import sys

# Where include/gba/gba_hw.h puts them (WL4_3DS_IO_HOST), and as an address not translated.
IO_RANGES = ((0x08848000, 0x08848400), (0x04000000, 0x04000400))
FUNCTION = re.compile(r"^([0-9a-f]{8}) <(.+)>:$")
LINE = re.compile(r"^\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)$")
CONDITIONS = ("eq|ne|cs|cc|mi|pl|vs|vc|hi|ls|ge|lt|gt|le")
REGISTERS = {f"r{i}": i for i in range(13)}
REGISTERS.update({"sl": 10, "fp": 11, "ip": 12, "sp": 13, "lr": 14, "pc": 15})
MEMORY = re.compile(r"^(ldr|str)(ex)?(b|h|sb|sh|d)?(%s)?$" % CONDITIONS)
ALU = re.compile(r"^(mov|add|sub|orr|bic)(s)?(%s)?$" % CONDITIONS)
BRANCH = re.compile(r"^b(%s)?$" % CONDITIONS)
# Functions that take the registers' addresses from tables: there every byte access through a pointer
# counts. The ones to ordinary memory go back to the original instruction soon.
POINTER_TABLES = {"CgbSound"}
CALL = re.compile(r"^blx?(%s)?$" % CONDITIONS)


def registers(text):
    return [REGISTERS[t] for t in re.findall(r"[a-z]+\d*", text) if t in REGISTERS]


def through_pointer(word, op):
    m = MEMORY.match(op)
    return m and m[3] == "b" and not m[2] and word >> 16 & 15 not in (13, 15) and word & 0xFFF == 0 and not word >> 25 & 1


def functions(objdump, elf):
    text = subprocess.run([objdump, "-d", "--section=.text", elf], check=True, capture_output=True, text=True).stdout
    code, words, name = [], {}, None
    for line in text.splitlines():
        m = LINE.match(line)
        if m:
            address, word = int(m[1], 16), int(m[2], 16)
            words[address] = word
            code.append((address, word, m[3], m[4].split("@")[0].strip()))
        elif FUNCTION.match(line):
            if code:
                yield name, code, words
            name, code = FUNCTION.match(line)[2], []
    if code:
        yield name, code, words


def step(state, address, word, op, args, words):
    """The state after one instruction, and the address it reads or writes (or None)."""
    state = dict(state)
    m = MEMORY.match(op)
    if m:
        rd = (word >> 12) & 15
        rn = (word >> 16) & 15
        half = (word >> 25) & 7 == 0
        immediate = bool(word >> 22 & 1) if half else not word >> 25 & 1
        offset = ((word >> 4 & 0xF0) | (word & 0xF)) if half else word & 0xFFF
        if not word >> 23 & 1:
            offset = -offset
        before = bool(word >> 24 & 1)
        base = address + 8 if rn == 15 else state.get(rn)
        target = None
        if base is not None and not m[2]:
            # A register offset is an index into the registers: the page is what counts.
            target = base + (offset if immediate and before else 0)
        if not before or word >> 21 & 1:
            if base is not None and immediate and rn != 15:
                state[rn] = (base + offset) & 0xFFFFFFFF
            else:
                state.pop(rn, None)
        # A constant kept on the stack for a while (CgbSound's register pointers): by its offset, as
        # the stack pointer moves only where a function starts and ends.
        slot = ("stack", offset) if rn == 13 and immediate and before and not word >> 21 & 1 and not m[2] else None
        if slot and m[1] == "str" and not m[4]:
            if not m[3] and rd in state:
                state[slot] = state[rd]
            else:
                state.pop(slot, None)
        if m[1] == "ldr":
            state.pop(rd, None)
            if slot in state and not m[3] and not m[4]:
                state[rd] = state[slot]
            if m[3] == "d":
                state.pop(rd + 1, None)
            if rn == 15 and not m[3] and target in words:
                state[rd] = words[target]
        elif m[2]:
            state.pop(rd, None)
        return state, target
    if CALL.match(op):
        for r in (0, 1, 2, 3, 12, 14):
            state.pop(r, None)
        return state, None
    m = ALU.match(op)
    if m:
        rd, rn = (word >> 12) & 15, (word >> 16) & 15
        value = None
        if word >> 25 & 1:
            rotate = (word >> 8 & 15) * 2
            operand = ((word & 0xFF) >> rotate | (word & 0xFF) << (32 - rotate)) & 0xFFFFFFFF if rotate else word & 0xFF
        else:
            operand = state.get(word & 15) if not word & 0xFF0 else None
        if operand is not None:
            left = state.get(rn)
            if m[1] == "mov":
                value = operand
            elif left is not None:
                value = {"add": left + operand, "sub": left - operand, "orr": left | operand,
                         "bic": left & ~operand}[m[1]] & 0xFFFFFFFF
        if m[3] and state.get(rd) != value:
            value = None
        if value is None:
            state.pop(rd, None)
        else:
            state[rd] = value
        return state, None
    if op.startswith(("cmp", "cmn", "tst", "teq", "nop", "push", "stm", "b", "v", "pld", "msr", "svc", ".word")):
        if "!" in args and op.startswith("stm"):
            for r in registers(args)[:1]:
                state.pop(r, None)
        if op.startswith("vmov") or op.startswith("vmrs"):
            for r in registers(args):
                state.pop(r, None)
        return state, None
    if op.startswith(("pop", "ldm")):
        for r in range(16):
            if word >> r & 1:
                state.pop(r, None)
        if "!" in args:
            state.pop((word >> 16) & 15, None)
        return state, None
    # Anything else: whatever register it names may have changed.
    for r in registers(args):
        state.pop(r, None)
    return state, None


def merge(old, new):
    # What a register may hold, not what it must: a constant known on one of the paths stays. A
    # wrong guess costs nothing lasting, a missed access costs an exception.
    return {**new, **old}


def io_sites(code, words, tables):
    index = {c[0]: i for i, c in enumerate(code)}
    states = {0: {}}
    work, found = [0], set()
    # Code only reached through a jump table: after the rest is done, it starts with what was known
    # at the jump before it.
    jumps = {}
    scan = 0
    while True:
        while work:
            i = work.pop()
            address, word, op, args = code[i]
            state, target = step(states[i], address, word, op, args, words)
            if target is not None and any(low <= target < high for low, high in IO_RANGES):
                found.add(address)
            elif tables and through_pointer(word, op):
                found.add(address)
            following = []
            branch = BRANCH.match(op)
            if branch:
                to = index.get(int(args.split()[0], 16)) if args else None
                if to is not None:
                    following.append(to)
            ends = (branch and not branch[1]) or op in ("bx", ".word") or (
                op.startswith(("pop", "ldm")) and word >> 15 & 1 and word >> 28 == 14) or (
                op in ("ldr", "mov", "add") and (word >> 12) & 15 == 15 and word >> 28 == 14 and op != ".word")
            if (word >> 12) & 15 == 15 and op.startswith(("add", "ldr")):
                jumps[i] = state
            if not ends and i + 1 < len(code):
                following.append(i + 1)
            for j in following:
                merged = merge(states[j], state) if j in states else state
                if j not in states or merged != states[j]:
                    states[j] = merged
                    work.append(j)
        while scan < len(code) and (scan in states or code[scan][2] == ".word"):
            scan += 1
        if scan == len(code):
            return found
        states[scan] = dict(jumps[max(j for j in jumps if j < scan)]) if any(j < scan for j in jumps) else {}
        work.append(scan)


def main():
    objdump, elf = sys.argv[1], sys.argv[2]
    names, sites = {}, []
    all_words = None
    for name, code, words in functions(objdump, elf):
        all_words = words
        # Literals can sit after the function they belong to, so all are read first.
        names[code[0][0]] = name, code
    for name, code in names.values():
        sites += io_sites(code, all_words, name in POINTER_TABLES)
    sites.sort()
    if "--list" in sys.argv:
        for site in sites:
            print("%08x" % site)
        return
    symbols = subprocess.run([objdump, "-t", elf], check=True, capture_output=True, text=True).stdout
    table = next(l.split() for l in symbols.splitlines() if l.endswith(" Os3dsIoSites"))
    address, size = int(table[0], 16), int(table[-2], 16)
    if (len(sites) + 1) * 4 > size:
        sys.exit("io_sites.py: %d sites do not fit in Os3dsIoSites (source/os_3ds.c)" % len(sites))
    with open(elf, "r+b") as f:
        header = f.read(52)
        offset, = struct.unpack_from("<I", header, 28)
        entry, count = struct.unpack_from("<HH", header, 42)
        for i in range(count):
            f.seek(offset + i * entry)
            kind, at, virtual, _, in_file, _, _, _ = struct.unpack("<8I", f.read(32))
            if kind == 1 and virtual <= address < virtual + in_file:
                f.seek(at + address - virtual)
                f.write(struct.pack("<%dI" % (len(sites) + 1), len(sites), *sites))
                print("    %d I/O accesses to patch at start" % len(sites))
                return
    sys.exit("io_sites.py: Os3dsIoSites is not in the file")


if __name__ == "__main__":
    main()

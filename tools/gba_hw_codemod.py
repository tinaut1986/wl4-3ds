#!/usr/bin/env python3
"""Wraps every constant GBA RAM/hardware address in the game sources in GBA_HW().

The 3DS port keeps EWRAM, IWRAM, I/O, palette, VRAM, OAM and SRAM away from their real
addresses (include/gba/gba_hw.h), so a constant such as `(vu16 *)0x04000008` or
`DmaCopy16(3, src, 0x6011000, size)` has to be translated. GBA_HW() is the identity on the
GBA and the PC, so the GBA build and the PC port are unchanged.

An integer literal is wrapped when its value is an address inside the part of a region the
hardware has (EWRAM, IWRAM, I/O, palette, VRAM, OAM, SRAM; mirrors and out-of-range values such
as fill patterns are left alone) and it is not already the argument of GBA_HW(). Comments, strings,
character constants and preprocessor conditionals (#if/#elif) are left alone. The script is
idempotent: running it again changes nothing.

    tools/gba_hw_codemod.py [--check] [paths...]   (default: src include)

--check lists what would change and exits 1 if anything would.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SKIP = {
    os.path.join("include", "gba", "gba_hw.h"),
}
SKIP_DIRS = {
    os.path.join("include", "data"),
    os.path.join("src", "data"),
}

TOKEN = re.compile(
    r"""
    (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<string>"(?:\\.|[^"\\\n])*")
  | (?P<char>'(?:\\.|[^'\\\n])*')
  | (?P<number>\b(?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*\b)
  | (?P<ident>\b[A-Za-z_][A-Za-z0-9_]*\b)
  | (?P<newline>\n)
  | (?P<other>.)
    """,
    re.S | re.X,
)


# The part of each region the hardware has. A literal past it (0x03FF03FF, a fill value;
# 0x037F0000, a compare on a shifted position) is a number, not an address.
REGION_SIZE = {0x02: 0x40000, 0x03: 0x8000, 0x04: 0x400, 0x05: 0x400, 0x06: 0x18000,
               0x07: 0x400, 0x0E: 0x10000}


def is_gba_address(value):
    size = REGION_SIZE.get(value >> 24)
    return size is not None and (value & 0xFFFFFF) < size


def literal_value(text):
    digits = text.rstrip("uUlL")
    if digits.lower().startswith("0x"):
        return int(digits, 16)
    if digits.startswith("0") and len(digits) > 1:
        return int(digits, 8)
    return int(digits)


def rewrite(source):
    out = []
    changes = []
    line = 1
    line_start = True
    in_conditional = False  # inside a #if/#elif line (continuations included)
    prev_idents = []  # the last two significant tokens, to see `GBA_HW (`
    for m in TOKEN.finditer(source):
        kind = m.lastgroup
        text = m.group()
        if kind == "newline":
            if not (out and out[-1].endswith("\\")):
                in_conditional = False
            out.append(text)
            line += 1
            line_start = True
            continue
        if kind == "other" and text in " \t\r":
            out.append(text)
            continue
        if line_start and text == "#":
            rest = source[m.end():m.end() + 16].lstrip()
            in_conditional = rest.startswith(("if", "elif"))
        line_start = False
        if kind in ("comment", "string", "char"):
            out.append(text)
            line += text.count("\n")
            continue
        if kind == "number" and not in_conditional:
            value = literal_value(text)
            wrapped = prev_idents[-2:] == ["GBA_HW", "("]
            if is_gba_address(value) and not wrapped:
                out.append("GBA_HW(%s)" % text)
                changes.append((line, text))
                prev_idents.append(text)
                continue
        out.append(text)
        prev_idents.append(text)
        if len(prev_idents) > 4:
            del prev_idents[0]
    return "".join(out), changes


def files(paths):
    for p in paths:
        full = os.path.join(ROOT, p)
        if os.path.isfile(full):
            yield os.path.relpath(full, ROOT)
            continue
        for dirpath, dirnames, filenames in os.walk(full):
            rel_dir = os.path.relpath(dirpath, ROOT)
            if rel_dir in SKIP_DIRS:
                dirnames[:] = []
                continue
            for name in sorted(filenames):
                if name.endswith((".c", ".h")):
                    rel = os.path.join(rel_dir, name)
                    if rel not in SKIP:
                        yield rel


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("paths", nargs="*", default=["src", "include"])
    args = ap.parse_args()
    total = 0
    for rel in files(args.paths):
        path = os.path.join(ROOT, rel)
        with open(path, "r", encoding="utf-8", errors="surrogateescape", newline="") as f:
            source = f.read()
        new, changes = rewrite(source)
        if not changes:
            continue
        total += len(changes)
        if args.check:
            for line, text in changes:
                print("%s:%d: %s" % (rel, line, text))
        else:
            with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
                f.write(new)
            print("%s: %d" % (rel, len(changes)))
    print("total: %d" % total, file=sys.stderr)
    return 1 if (args.check and total) else 0


if __name__ == "__main__":
    sys.exit(main())

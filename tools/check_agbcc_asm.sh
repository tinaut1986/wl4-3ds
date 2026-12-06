#!/bin/sh
# Compiles every C file of the GBA build with agbcc into assembly, so that a change to
# shared code can be checked to leave the GBA build unchanged without the ROM:
#
#   tools/check_agbcc_asm.sh OUTDIR          # assembly of the working tree into OUTDIR
#   diff -r BEFORE AFTER                      # empty: the GBA build is unchanged
#
# Typical use: run it on the commit before the change and on the change, then diff.
# Needs tools/agbcc/agbcc and tools/agbcc/old_agbcc (build them with `make -C
# tools/agbcc/gcc` and `make -C tools/agbcc/gcc old`; binutils are not needed for this).
# The few files that include assets extracted from the ROM get empty stand-ins for them:
# both runs use the same stand-ins, so the comparison still holds for the code.
set -eu

out=${1:?usage: $0 OUTDIR}
root=$(cd "$(dirname "$0")/.." && pwd)
agbcc=$root/tools/agbcc/agbcc
old_agbcc=$root/tools/agbcc/old_agbcc
version=${VERSION:-us}
case $version in
    us) vdef=-DVERSION_US ;;
    jp) vdef=-DVERSION_JP ;;
    *) echo "VERSION must be us or jp" >&2; exit 1 ;;
esac

stubs=$(mktemp -d)
trap 'rm -rf "$stubs"' EXIT
grep -rhoE '#include "data/[^"]+"' "$root/src" | sed -E 's/#include "(.*)"/\1/' | sort -u |
while read -r inc; do
    if [ ! -e "$root/include/$inc" ]; then
        mkdir -p "$stubs/$(dirname "$inc")"
        : > "$stubs/$inc"
    fi
done

mkdir -p "$out"
fail=0
cd "$root"
for c in $(find src -type f -name '*.c' | sort); do
    rel=${c#src/}
    s=$out/${rel%.c}.s
    mkdir -p "$(dirname "$s")"
    cc1=$agbcc
    flags="-O2 -mthumb-interwork -fhex-asm -fprologue-bugfix -Wall"
    case $rel in
        m4a.c) cc1=$old_agbcc; flags="-O2 -mthumb-interwork -fhex-asm -Wall" ;;
        sram.c) flags="-O1 -mthumb-interwork -fhex-asm -Wall" ;;
    esac
    if ! cc -E -Iinclude -I"$stubs" -nostdinc $vdef "$c" 2>/dev/null | "$cc1" $flags -o "$s" 2>/dev/null; then
        echo "agbcc failed: $c" >&2
        fail=1
    fi
done
exit $fail

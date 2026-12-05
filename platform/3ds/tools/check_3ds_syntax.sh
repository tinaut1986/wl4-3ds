#!/bin/sh
# Compiles the 3DS frontend and the shared runtime the way the 3DS build does, with clang's ARM
# target and the headers of newlib, libctru, citro3d and citro2d, without devkitARM. Syntax and
# types only. CTR_HEADERS names a directory holding clones of devkitPro's newlib, libctru,
# citro3d and citro2d (fetched once with --fetch).
#
#   platform/3ds/tools/check_3ds_syntax.sh [--fetch]
set -u
root=$(cd "$(dirname "$0")/../../.." && pwd)
sdk=${CTR_HEADERS:-$HOME/.cache/ctr-headers}
if [ "${1:-}" = "--fetch" ]; then
    mkdir -p "$sdk" && cd "$sdk" || exit 1
    [ -d newlib ] || { git clone -q --depth 1 --filter=blob:none --sparse https://github.com/devkitPro/newlib &&
        git -C newlib sparse-checkout set newlib/libc/include newlib/libc/machine/arm newlib/libc/sys/arm libgloss/libsysbase; }
    for r in libctru citro3d citro2d; do [ -d $r ] || git clone -q --depth 1 https://github.com/devkitPro/$r; done
    cd "$root"
fi
cd "$root"
n=$sdk/newlib/newlib/libc
fail=0
for c in platform/3ds/source/*.c platform/3ds/source/gpu/*.c port/src/audio.c port/src/bios.c port/src/frame.c port/src/game_thread.c \
         port/src/gba_functions.c port/src/gba_io.c port/src/gba_runtime.c port/src/md5.c port/src/rom.c \
         port/src/rom_validate.c port/src/save.c; do
    # devkitARM's GCC makes int32_t long, as clang's ARM target does not: say so, to catch the
    # u32 (unsigned int) / uint32_t (unsigned long) mix-ups GCC reports.
    clang --target=armv6k-none-eabihf -mfloat-abi=hard -fsyntax-only \
        -U__UINT32_TYPE__ -D'__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ -D'__INT32_TYPE__=long int' -std=gnu11 -Wall -Wno-unused-parameter \
        -D__3DS__ -DARM11 -DPORTABLE -DWL4_3DS -DVERSION_US -DWL4_3DS_VERSION='"check"' -DWL4_3DS_CHANNEL='"dev"' \
        -isystem platform/3ds/tools/syntax_sysroot_3ds -isystem "$n/include" -isystem "$n/machine/arm" -I "$sdk/libctru/libctru/include" \
        -I "$sdk/citro3d/include" -I "$sdk/citro2d/include" \
        -Iinclude -Iport/include -Iport/third_party/minicoro -Iplatform/3ds/source -Iplatform/3ds/source/gpu "$c" 2>&1 |
        grep -E "error|warning" && fail=1
done
[ $fail -eq 0 ] && echo "3DS syntax check: OK"
exit $fail

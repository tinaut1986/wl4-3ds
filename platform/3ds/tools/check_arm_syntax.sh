#!/bin/sh
# Compiles the game code the way the 3DS build does (32-bit ARM, PORTABLE + WL4_3DS) without
# devkitARM: clang's own ARM target, syntax and semantics only, no object files. Catches
# 64-bit assumptions, GBA_HW() mistakes and missing includes before CI does.
#
#   platform/3ds/tools/check_arm_syntax.sh [files...]   (default: every game source)
set -u
root=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$root"
if [ $# -eq 0 ]; then
    set -- $(find src -type f -name '*.c' ! -path 'src/data/*' | sort) \
        src/data/color_fading_pointers.c src/data/stage_end_pointers.c src/data/tile_fn_pointers.c
fi
fail=0
for c in "$@"; do
    clang --target=armv6k-none-eabihf -mfloat-abi=hard -mtp=soft -fsyntax-only \
        -U__UINT32_TYPE__ -D'__UINT32_TYPE__=long unsigned int' -U__INT32_TYPE__ -D'__INT32_TYPE__=long int' \
        -std=gnu89 -funsigned-char -fno-strict-aliasing -fwrapv \
        -DPORTABLE -DWL4_3DS -DVERSION_US -Iinclude -Iport/include -isystem platform/3ds/tools/syntax_sysroot \
        -Werror=return-type -Werror=implicit-function-declaration \
        -Wno-incompatible-pointer-types -Wno-incompatible-function-pointer-types \
        -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-void-pointer-to-int-cast \
        -Wno-int-to-void-pointer-cast -Wno-unused-value -Wno-parentheses-equality \
        "$c" 2>&1 | grep -E "error:" && fail=1
done
[ $fail -eq 0 ] && echo "ARM syntax check: OK"
exit $fail

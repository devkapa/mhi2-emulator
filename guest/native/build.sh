#!/bin/sh
# the stand-ins for the unit's video and sound drivers: build.sh <out folder>. Needs clang and an ARM linker (ld.lld or arm-none-eabi-ld).
set -eu
h=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); o=$1; mkdir -p "$o"
LD="${ARMLD:-}"; for l in ld.lld arm-none-eabi-ld ld.lld-18 ld.lld-17 ld.lld-16 ld.lld-14; do [ -n "$LD" ] || ! command -v $l > /dev/null || LD=$l; done; [ -n "$LD" ] || { echo "need ld.lld or arm-none-eabi-ld" >&2; exit 1; }
CC="${ARMCC:-clang} --target=armv7-unknown-none-eabi -mfloat-abi=soft -march=armv7-a -marm -O2 -fPIC -fno-builtin -ffreestanding -mno-unaligned-access -std=gnu11 -Wall -Wextra -Wno-unused-function -Werror"
$CC -c "$h/aeabi.c" -o "$o/aeabi.o"
# only the names of the unit's own libraries, for the one that is loaded without a program that already needs them
: > "$o/none.c"; $CC -c "$o/none.c" -o "$o/none.o"; for n in c socket; do $LD -shared -soname lib$n.so.3 --hash-style=sysv -o "$o/stub-$n.so" "$o/none.o"; done
for n in nvss_video nvaudio netcard acpchip btradio; do $CC -c "$h/$n.c" -o "$o/$n.o"; $LD -shared -soname lib$n.so -z max-page-size=4096 --hash-style=sysv -o "$o/lib$n.so" "$o/$n.o" "$o/aeabi.o" $([ $n != btradio ] || echo --no-as-needed "$o/stub-c.so" "$o/stub-socket.so"); done

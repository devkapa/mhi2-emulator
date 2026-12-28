#!/bin/sh
# build.sh <out folder>: libGLESv2.so with everything, libEGL.so and libdisplayinit.so that only point to it
set -eu; h=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); o=$1; mkdir -p "$o"
CC="clang --target=armv7-unknown-none-eabi -mfloat-abi=soft -march=armv7-a -marm -O2 -fPIC -fno-builtin -ffreestanding -mno-unaligned-access -std=gnu11 -Wall -Wextra -Wno-unused-function -Wno-multichar"
$CC -c "$h/gpu.c" -o "$o/gpu.o"; $CC -c "$h/../../native/aeabi.c" -o "$o/aeabi.o"; : > "$o/none.c"; $CC -c "$o/none.c" -o "$o/none.o"
L="ld.lld -shared -z max-page-size=4096 --hash-style=sysv"
$L -soname libGLESv2.so -o "$o/libGLESv2.so" "$o/gpu.o" "$o/aeabi.o"
for n in EGL displayinit; do $L -soname lib$n.so --no-as-needed -o "$o/lib$n.so" "$o/none.o" "$o/libGLESv2.so"; done

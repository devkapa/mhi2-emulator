#!/bin/sh
# Builds the processor emulation: unicorn/build.sh <output folder>; then UNICORN=<output folder> for app/build.sh and emu.sh.
# It is Unicorn 2.1.4 with mhi2.patch (see README.md here). Needs cmake and a C compiler; fetches the source from GitHub and checks it, or
# takes SOURCE=<unicorn-2.1.4.tar.gz>. ARCHS=<x86_64 or arm64> for the other kind of Mac.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); mkdir -p "${1:?output folder}"; out=$(CDPATH= cd -- "$1" && pwd); w="$out/work"; rm -rf "$w"; mkdir -p "$w" "$out/lib"
sum=ea8863f095a0136388694e5a6063afd9bb7650e30243dd6251af59c5ce5601f4; t="$w/u.tar.gz"
if [ -n "${SOURCE:-}" ]; then cp "$SOURCE" "$t"; else curl -fsSL -o "$t" https://github.com/unicorn-engine/unicorn/archive/refs/tags/2.1.4.tar.gz; fi
got=$( (sha256sum "$t" 2>/dev/null || shasum -a 256 "$t") | cut -c1-64); [ "$got" = $sum ] || { echo "the source is not the expected one: $got" >&2; exit 1; }
cd "$w"; tar xzf u.tar.gz; cd unicorn-2.1.4; patch -s -p1 < "$here/mhi2.patch"
set -- -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DUNICORN_ARCH=arm -DUNICORN_BUILD_TESTS=OFF -DUNICORN_INSTALL=OFF
case "$(uname -s)" in Darwin) set -- "$@" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 "-DCMAKE_OSX_ARCHITECTURES=${ARCHS:-$(uname -m)}";; MINGW*|MSYS*) set -- -G "MinGW Makefiles" -DCMAKE_C_COMPILER=gcc "$@";; esac
cmake -S . -B b "$@" > "$w/log" 2>&1 && cmake --build b --parallel "${JOBS:-6}" >> "$w/log" 2>&1 || { tail -40 "$w/log" >&2; exit 1; }
[ -f b/libunicorn.a ] || { ls b >&2; exit 1; }
cp b/libunicorn.a "$out/lib/"; rm -rf "$out/include"; cp -R include "$out/include"; cd "$out"; rm -rf "$w"; echo "$out"

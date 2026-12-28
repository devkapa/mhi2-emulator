#!/bin/sh
# The Audi HMI of an MHI2 unit (de.audi.atip, 800x480) on a Mac. See README.md, "Audi".
#   emu-audi.sh [window [port]]       the MMI in a browser page, with the buttons and the knob
#   emu-audi.sh pictures [seconds]    runs it once and saves the last pictures as PNG
# Settings: those of emu.sh (CAR=<file>: only what differs from car.properties and guest/audi/car.add), PYTHON=<a Python 3 with numpy>
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); export EMU_DIR="${EMU_DIR:-$here/work}" EFSAT="${EFSAT:-0x3600000}" DEVF_X="${DEVF_X--x1}"; mkdir -p "$EMU_DIR"; EMU_DIR=$(CDPATH= cd -- "$EMU_DIR" && pwd); T=$EMU_DIR; mode=${1:-window}; PY=${PYTHON:-python3}
die() { echo "$*" >&2; exit 1; }
case $mode in window) n=${2:-8480}; sec=86400; live=/dev/ser1;; pictures) n=${2:-40}; sec=$n; live=;; *) sed -n '2,5p' "$0"; exit 2;; esac
case $n$sec in *[!0-9]*|0*) die "not a number: $n";; esac
[ "${#n}" -le 5 ] && [ "$n" -le 65535 ] || die "too large: $n"
case $T in *[[:space:]]*) die "EMU_DIR must not contain a space: $T";; esac
"$PY" -c 'import sys,numpy; sys.exit(sys.version_info<(3,8))' 2>/dev/null || die "need Python 3.8 or newer with numpy: set PYTHON=<it>"
"$here/emu.sh" prepare
J="${JDK:-$(/usr/libexec/java_home -v 1.8 2>/dev/null || true)}"; O="-source 1.3 -target 1.3 -nowarn -Xlint:-options -encoding UTF-8"
rm -rf "$T/acls"; mkdir -p "$T/acls"   # the stand-in car of the VW HMI, without its OpenGL display (Screen, Tape)
"$J/bin/javac" $O -classpath "$T/cls/stubs" -d "$T/acls" "$here"/guest/emu/Car.java "$here"/guest/emu/Devices.java "$here"/guest/emu/Dab.java "$here"/guest/audi/emu/Screen.java
(cd "$T/acls" && "$J/bin/jar" cf0 "$T/audi.jar" .)
sh "$here/guest/audi/native/build.sh" "$T/gl"
{ cat "$here/car.properties"; echo; cat "$here/guest/audi/car.add"; [ -z "${CAR:-}" ] || { echo; cat "$CAR"; }; } > "$T/audi.properties"
{ echo "HMISEC=$sec; LIVE=$live"; cat "$here/guest/audi/hmi.sh"; } > "$T/audi.sh"
g=/dev/shmem; export SECS=$((sec+45)) FILES="$g/libGLESv2.so=$T/gl/libGLESv2.so $g/libEGL.so=$T/gl/libEGL.so $g/libdisplayinit.so=$T/gl/libdisplayinit.so $g/emu.jar=$T/audi.jar $g/car.properties=$T/audi.properties ${FILES:-}"
[ "$mode" = pictures ] || exec "$PY" "$here/tools/mmiwindow.py" "$T" "$n" sh "$here/emu.sh" run "$T/audi.sh"
AV="$T/audi.av" "$here/emu.sh" run "$T/audi.sh" > "$T/audi.txt" 2>&1 || die "stopped, see $T/audi.txt"
rm -rf "$T/audi-pictures"; "$PY" "$here/tools/hwgdraw.py" "$T/audi.av" "$T/audi-pictures" 24

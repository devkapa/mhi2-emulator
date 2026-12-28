#!/bin/sh
# The main processor of a Harman MHI2 head unit (Tegra 3, QNX 6.5) on a Mac. See README.md.
#   emu.sh prepare | shell | run <script.sh> | java <class> [args] | loadall | hmi [seconds]
# Settings (environment): FW=<unpacked firmware, the folder that holds app, efs-sys, mifs-stage1, mifs-stage2>, EMU_DIR=<work folder>,
#   UNICORN=<folder of the Python package unicorn 2.1>, JDK=<a JDK 8>, JAR=<a jar put in front of the HMI>, CLASSES=<jar for "java">,
#   RADIO=1 (Bluetooth, Wi-Fi access point, firewall and card also for "run" and "shell"),
#   PLAY=<driver script>, CAR=<car.properties>, BEFORE=<unit shell script run before the HMI>, SHOW="<unit files printed at the end>",
#   NET=<tcp:mac port:unit port,udp:...> (network to the Mac; ports of the unit opened on 127.0.0.1; NET=up for none),
#   AV=<file for the picture and sound of the unit's programs>, OUT=<file that gets what a "run" script writes to /dev/mnand0t201>,
#   CARD=<folder to put into the unit as an SD card>, CARDOUT=<folder for what the unit writes to it>, UNIT=<file that keeps the unit's storage
#   between runs>, EFSAT=<place of the system flash in the NOR, default 0x1000000>, DEVF_X=-x1 (that flash was formatted with ECC),
#   FILES="<unit path>=<file> ..." (more files for the unit), EVERY=<save each n-th picture, default 1>, SECS=<time limit for shell/java/loadall>
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); T="${EMU_DIR:-$here/work}"; FW="${FW:-$here/firmware}"; mode=${1:-help}; [ $# -gt 0 ] && shift
die() { echo "$*" >&2; exit 1; }
img() { set -- "$FW/$1"/*/default/"$2"; [ -f "$1" ] || die "missing $1 (set FW)"; echo "$1"; }
case $mode in prepare|shell|run|java|loadall|hmi) ;; *) sed -n '2,13p' "$here/emu.sh"; exit 2;; esac
UC="${UNICORN:-$(python3 -c 'import unicorn,os;print(os.path.dirname(unicorn.__file__))' 2>/dev/null || true)}"
UL="$UC/lib/libunicorn.a"; [ -f "$UL" ] || UL="$UC/lib/libunicorn.2.dylib"; [ -f "$UL" ] || die "need Unicorn 2.1 (Python package 'unicorn'): set UNICORN=<its folder>"
app=$(img app app.img); efs=$(img efs-sys efs-system.img); s1=$(img mifs-stage1 mifs-stage1.img); s2=$(img mifs-stage2 mifs-stage2.img)
mkdir -p "$T"
newer() { t=$1; shift; [ -f "$t" ] || return 0; for f in "$@"; do [ "$f" -nt "$t" ] && return 0; done; return 1; }
newer "$T/mmxemu" "$here/src/mmxemu.c" "$here/src/emmc.h" "$here/src/nor.h" "$here/src/net.h" "$here/src/av.h" "$here/src/card.h" "$here/src/os.h" "$UL" &&
  cc -O2 -Wall -Wno-unused -I"$UC/include" "$here/src/mmxemu.c" -o "$T/mmxemu" "$UL" -Wl,-rpath,"$UC/lib"
newer "$T/glreplay" "$here/src/glreplay.c" && cc -O2 -Wall "$here/src/glreplay.c" -o "$T/glreplay" -framework OpenGL -lz
if [ "$mode" = prepare ] || newer "$T/boot.ifs" "$s1" "$s2" "$here/guest/boot.sh"; then
  cc -O2 -Wall "$here/tools/unlzoz.c" -o "$T/unlzoz"; "$T/unlzoz" "$s2" "$T/stage2.ifs"
  python3 -I -c 'import sys,zlib;open(sys.argv[2],"wb").write(zlib.decompressobj().decompress(open(sys.argv[1],"rb").read()[0x800:]))' "$s1" "$T/stage1.ifs"
  sed "s/STAGE2SIZE/$(wc -c < "$T/stage2.ifs" | tr -d ' ')/" "$here/guest/boot.sh" > "$T/boot.sh"
  python3 -I "$here/tools/mkifs.py" "$T/stage1.ifs" "$T/boot.ifs" "usr/sbin/startup.sh=$T/boot.sh"
fi
if [ "$mode" != shell ] && [ "$mode" != run ] && newer "$T/emu.jar" "$here"/guest/emu/*.java; then
  J="${JDK:-$(/usr/libexec/java_home -v 1.8 2>/dev/null || true)}"; [ -x "$J/bin/javac" ] || die "need a JDK 8 (the unit runs Java 1.3 class files): set JDK=<its folder>"
  case "$("$J/bin/javac" -version 2>&1)" in *" 1."[5-8]*) ;; *) die "$J is not a JDK 8 (newer ones cannot make the unit's Java 1.3 class files): set JDK=<its folder>";; esac
  rm -rf "${T:?}/cls"; mkdir -p "$T/cls/stubs" "$T/cls/emu"
  "$J/bin/javac" -source 1.3 -target 1.3 -nowarn -Xlint:-options -encoding UTF-8 -d "$T/cls/stubs" $(find "$here/guest/stubs" -name '*.java')
  "$J/bin/javac" -source 1.3 -target 1.3 -nowarn -Xlint:-options -encoding UTF-8 -classpath "$T/cls/stubs" -d "$T/cls/emu" "$here"/guest/emu/*.java
  (cd "$T/cls/emu" && "$J/bin/jar" cf0 "$T/emu.jar" .)
fi
[ "$mode" = prepare ] && exit 0
nat=${NATIVE:-$T/native} # the stand-ins for the network card, video and sound drivers
[ -n "${NATIVE:-}" ] || ! newer "$nat/libnetcard.so" "$here"/guest/native/* || sh "$here/guest/native/build.sh" "$nat"
sec=${SECS:-55}; g=$mode; { echo "NET=${NET:-}; DEVF_X=${DEVF_X:-}"; cat "$here/guest/common.sh"; } > "$T/unit-$mode.sh"
[ "$mode" = shell ] || [ "$mode" = run ] || set -- "$@" -- "/dev/shmem/emu.jar=$T/emu.jar"
[ -z "${JAR:-}" ] || set -- "$@" "/dev/shmem/ct.jar=$JAR"
case $mode in
 shell) sec=${SECS:-3600}; set -- --;;
 run) [ -f "${1:-}" ] || die "run <script.sh>"; r=$1; set -- --;;
 loadall) [ -n "${JAR:-}" ] || die "loadall needs JAR=<jar>"; g=java; echo 'CALL="emu.LoadAll /dev/shmem/ct.jar"' >> "$T/unit-$mode.sh";;
 java) call=""; while [ "$1" != -- ]; do call="$call $1"; shift; done; [ -n "$call" ] || die "java <class> [args]"
   echo "CALL='$call'" >> "$T/unit-$mode.sh"; [ -z "${CLASSES:-}" ] || set -- "$@" "/dev/shmem/t.jar=$CLASSES";;
 hmi) sec=100; [ "$1" = -- ] || { sec=$1; shift; }; [ "$sec" -ge 60 ] || die "the HMI needs at least 60 seconds"
   echo "SECONDS_TO_RUN=$sec; SHOW='${SHOW:-}'" >> "$T/unit-$mode.sh"; set -- "$@" "/dev/shmem/car.properties=$T/car.properties"
   cat "${CAR:-$here/car.properties}" > "$T/car.properties"
   if [ -n "${MEMORY:-}" ]; then touch "$MEMORY"; { echo; cat "$MEMORY"; echo "memory=true"; } >> "$T/car.properties"; fi
   [ -z "${PLAY:-}" ] || set -- "$@" "/dev/shmem/car.play=$PLAY"
   [ -z "${BEFORE:-}" ] || set -- "$@" "/dev/shmem/before.sh=$BEFORE";;
esac
for f in "$nat"/*.so; do set -- "$@" "/dev/shmem/${f##*/}=$f"; done
for f in ${FILES:-}; do set -- "$@" "$f"; done
shift; if [ "$mode" = run ]; then cat "$r"; else cat "$here/guest/$g.sh"; fi > "$T/tail.sh"; { [ "$mode" != hmi ] && [ -z "${RADIO:-}" ] || { echo C=/dev/shmem; cat "$here/guest/radio.sh"; }; cat "$T/tail.sh"; } >> "$T/unit-$mode.sh"; python3 -I "$here/tools/mkblob.py" "$T/$mode.blob" "$T/unit-$mode.sh" "$@"
set -- -s "$sec" -n "$efs@${EFSAT:-0x1000000}" -b "$T/$mode.blob" -d "$app" -l "$T/stage2.ifs@0x92000000" "$T/boot.ifs"
[ "$mode" = shell ] || [ "$mode" = hmi ] || set -- -e "EMU done" "$@"
[ -z "${CARD:-}" ] || set -- -c "$CARD" -C "${CARDOUT:-$T/card}" "$@"
[ -z "${UNIT:-}" ] || set -- -w "$UNIT" "$@"
[ -z "${AV:-}" ] || set -- -v "$AV" "$@"
[ "$mode" != run ] || [ -z "${OUT:-}" ] || set -- -o "$OUT" "$@"
[ -z "${NET:-}" ] || { for f in $(echo "$NET" | tr , " "); do [ "$f" = up ] || set -- -f "$f" "$@"; done; set -- -n0 "$@"; }
[ "$mode" = hmi ] || exec "${ENGINE:-$T/mmxemu}" "$@"
echo "running the HMI for $sec seconds; its messages go to $T/hmi.txt"
"$T/mmxemu" -o "$T/hmi.tape" "$@" < /dev/null > "$T/hmi.txt" 2> "$T/hmi.err" || die "stopped, see $T/hmi.err"
if [ -n "${MEMORY:-}" ]; then   # the newest value of each key, for the next run
  { cat "$MEMORY"; tr -d '\r' < "$T/hmi.txt" | sed -nE 's#^\[car\] memory ([0-9]+/-?[0-9]+=([0-9a-f][0-9a-f])*)$#persistence.\1#p'; } | awk -F= '{ v[$1] = $0 } END { for (k in v) print v[k] }' | sort > "$T/memory.new"
  cat "$T/memory.new" > "$MEMORY"
fi
rm -rf "${T:?}/pictures"; mkdir "$T/pictures"; "$T/glreplay" "$T/hmi.tape" "$T/pictures/hmi" "${EVERY:-1}"
grep -a "^\[car\] \(driver\|screen\|tape\)" "$T/hmi.txt" || true; [ -z "${SHOW:-}" ] || sed -n '/^## /,/^EMU done/p' "$T/hmi.txt"
echo "$(ls "$T/pictures" | wc -l | tr -d ' ') pictures in $T/pictures"

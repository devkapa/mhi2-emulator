#!/bin/sh
# The main processor of a Harman MHI2 head unit (Tegra 3, QNX 6.5) on a Mac. See README.md.
#   emu.sh prepare | shell | java <class> [args] | loadall | hmi [seconds]
# Settings (environment): FW=<unpacked firmware, the folder that holds app, efs-sys, mifs-stage1, mifs-stage2>, EMU_DIR=<work folder>,
#   UNICORN=<folder of the Python package unicorn 2.1>, JDK=<a JDK 8>, JAR=<a jar put in front of the HMI>, CLASSES=<jar for "java">,
#   PLAY=<driver script>, CAR=<car.properties>, BEFORE=<unit shell script run before the HMI>, SHOW="<unit files printed at the end>",
#   EVERY=<save each n-th picture, default 1>, SECS=<time limit for shell/java/loadall>
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); T="${EMU_DIR:-$here/work}"; FW="${FW:-$here/firmware}"; mode=${1:-help}; [ $# -gt 0 ] && shift
die() { echo "$*" >&2; exit 1; }
img() { set -- "$FW/$1"/*/default/"$2"; [ -f "$1" ] || die "missing $1 (set FW)"; echo "$1"; }
case $mode in prepare|shell|java|loadall|hmi) ;; *) sed -n '2,8p' "$here/emu.sh"; exit 2;; esac
UC="${UNICORN:-$(python3 -c 'import unicorn,os;print(os.path.dirname(unicorn.__file__))' 2>/dev/null || true)}"
[ -f "$UC/lib/libunicorn.2.dylib" ] || die "need Unicorn 2.1 (Python package 'unicorn'): set UNICORN=<its folder>"
app=$(img app app.img); efs=$(img efs-sys efs-system.img); s1=$(img mifs-stage1 mifs-stage1.img); s2=$(img mifs-stage2 mifs-stage2.img)
mkdir -p "$T"
newer() { t=$1; shift; [ -f "$t" ] || return 0; for f in "$@"; do [ "$f" -nt "$t" ] && return 0; done; return 1; }
newer "$T/mmxemu" "$here/src/mmxemu.c" "$here/src/emmc.h" "$here/src/nor.h" &&
  cc -O2 -Wall -Wno-unused -I"$UC/include" "$here/src/mmxemu.c" -o "$T/mmxemu" "$UC/lib/libunicorn.2.dylib" -Wl,-rpath,"$UC/lib"
newer "$T/glreplay" "$here/src/glreplay.c" && cc -O2 -Wall "$here/src/glreplay.c" -o "$T/glreplay" -framework OpenGL -lz
if [ "$mode" = prepare ] || newer "$T/boot.ifs" "$s1" "$s2" "$here/guest/boot.sh"; then
  cc -O2 -Wall "$here/tools/unlzoz.c" -o "$T/unlzoz"; "$T/unlzoz" "$s2" "$T/stage2.ifs"
  python3 -I -c 'import sys,zlib;open(sys.argv[2],"wb").write(zlib.decompressobj().decompress(open(sys.argv[1],"rb").read()[0x800:]))' "$s1" "$T/stage1.ifs"
  sed "s/STAGE2SIZE/$(wc -c < "$T/stage2.ifs" | tr -d ' ')/" "$here/guest/boot.sh" > "$T/boot.sh"
  python3 -I "$here/tools/mkifs.py" "$T/stage1.ifs" "$T/boot.ifs" "usr/sbin/startup.sh=$T/boot.sh"
fi
if [ "$mode" != shell ] && newer "$T/emu.jar" "$here"/guest/emu/*.java; then
  J="${JDK:-$(/usr/libexec/java_home -v 1.8 2>/dev/null || true)}"; [ -x "$J/bin/javac" ] || die "need a JDK 8 (the unit runs Java 1.3 class files): set JDK=<its folder>"
  rm -rf "${T:?}/cls"; mkdir -p "$T/cls/stubs" "$T/cls/emu"
  "$J/bin/javac" -source 1.3 -target 1.3 -nowarn -Xlint:-options -encoding UTF-8 -d "$T/cls/stubs" $(find "$here/guest/stubs" -name '*.java')
  "$J/bin/javac" -source 1.3 -target 1.3 -nowarn -Xlint:-options -encoding UTF-8 -classpath "$T/cls/stubs" -d "$T/cls/emu" "$here"/guest/emu/*.java
  (cd "$T/cls/emu" && "$J/bin/jar" cf0 "$T/emu.jar" .)
fi
[ "$mode" = prepare ] && exit 0
sec=${SECS:-55}; g=$mode; cat "$here/guest/common.sh" > "$T/$mode.sh"
[ "$mode" = shell ] || set -- "$@" -- "/dev/shmem/emu.jar=$T/emu.jar"
[ -z "${JAR:-}" ] || set -- "$@" "/dev/shmem/ct.jar=$JAR"
case $mode in
 shell) sec=${SECS:-3600}; set -- --;;
 loadall) [ -n "${JAR:-}" ] || die "loadall needs JAR=<jar>"; g=java; echo 'CALL="emu.LoadAll /dev/shmem/ct.jar"' >> "$T/$mode.sh";;
 java) call=""; while [ "$1" != -- ]; do call="$call $1"; shift; done; [ -n "$call" ] || die "java <class> [args]"
   echo "CALL='$call'" >> "$T/$mode.sh"; [ -z "${CLASSES:-}" ] || set -- "$@" "/dev/shmem/t.jar=$CLASSES";;
 hmi) sec=100; [ "$1" = -- ] || { sec=$1; shift; }; [ "$sec" -ge 60 ] || die "the HMI needs at least 60 seconds"
   echo "SECONDS_TO_RUN=$sec; SHOW='${SHOW:-}'" >> "$T/$mode.sh"; set -- "$@" "/dev/shmem/car.properties=${CAR:-$here/car.properties}"
   [ -z "${PLAY:-}" ] || set -- "$@" "/dev/shmem/car.play=$PLAY"
   [ -z "${BEFORE:-}" ] || set -- "$@" "/dev/shmem/before.sh=$BEFORE";;
esac
shift; cat "$here/guest/$g.sh" >> "$T/$mode.sh"; python3 -I "$here/tools/mkblob.py" "$T/$mode.blob" "$T/$mode.sh" "$@"
set -- -s "$sec" -n "$efs@0x1000000" -b "$T/$mode.blob" -d "$app" -l "$T/stage2.ifs@0x92000000" "$T/boot.ifs"
[ "$mode" = hmi ] || exec "$T/mmxemu" "$@"
echo "running the HMI for $sec seconds; its messages go to $T/hmi.txt"
"$T/mmxemu" -o "$T/hmi.tape" "$@" < /dev/null > "$T/hmi.txt" 2> "$T/hmi.err" || die "stopped, see $T/hmi.err"
rm -rf "${T:?}/pictures"; mkdir "$T/pictures"; "$T/glreplay" "$T/hmi.tape" "$T/pictures/hmi" "${EVERY:-1}"
grep -a "^\[car\] \(driver\|screen\|tape\)" "$T/hmi.txt" || true; [ -z "${SHOW:-}" ] || sed -n '/^## /,/^EMU done/p' "$T/hmi.txt"
echo "$(ls "$T/pictures" | wc -l | tr -d ' ') pictures in $T/pictures"

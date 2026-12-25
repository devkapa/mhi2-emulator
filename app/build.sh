#!/bin/sh
# Builds the program with the window: app/build.sh <output folder>
# Needs a C compiler, Python 3, a JDK 8 (JDK=<folder>) and UNICORN=<output folder of unicorn/build.sh> (else the Python package unicorn 2.1, slower). CC=<compiler> for another one.
# EMUJAR=<file> takes a finished emu.jar instead of building it (then no JDK is needed), NATIVE=<folder> the finished stand-in drivers of
# guest/native/build.sh (else clang and ld.lld are needed: they are ARM code for the unit).
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd); out=${1:?output folder}; mkdir -p "$out/build"; b=$(CDPATH= cd -- "$out/build" && pwd); PY=${PYTHON:-python3}; CC=${CC:-cc}
UC="${UNICORN:-$($PY -c 'import unicorn,os;print(os.path.dirname(unicorn.__file__))')}"
if [ -z "${EMUJAR:-}" ]; then
  J="${JDK:-${JAVA_HOME:-}}"; [ -x "$J/bin/javac" ] || [ -x "$J/bin/javac.exe" ] || { echo "need a JDK 8: set JDK=<its folder>" >&2; exit 1; }
  o="-source 1.3 -target 1.3 -nowarn -Xlint:-options -encoding UTF-8"; rm -rf "$b/cls"; mkdir -p "$b/cls/stubs" "$b/cls/emu"; cd "$here"
  "$J/bin/javac" $o -d "$b/cls/stubs" $(find guest/stubs -name '*.java'); "$J/bin/javac" $o -classpath "$b/cls/stubs" -d "$b/cls/emu" guest/emu/*.java
  (cd "$b/cls/emu" && "$J/bin/jar" cf0 "$b/emu.jar" .); EMUJAR="$b/emu.jar"
fi
cd "$here"; [ -n "${NATIVE:-}" ] || { NATIVE="$b/native"; sh guest/native/build.sh "$NATIVE"; }; "$PY" tools/embed.py "$b/assets.h" page_html=app/page.html phone_js=app/phone.js media_js=app/media.js carplay_js=app/carplay.js map_js=app/map.js cluster_js=app/cluster.js real_js=app/real.js radio_sh=guest/radio.sh $(for n in netcard nvss_video nvaudio acpchip btradio; do echo "${n}_so=$NATIVE/lib$n.so"; done) boot_sh=guest/boot.sh common_sh=guest/common.sh hmi_sh=guest/hmi.sh shell_sh=guest/shell.sh car_properties=car.properties emu_jar="$EMUJAR"
f="-O2 -Wall -Wno-unused -I$b -Isrc -I$UC/include"
case "$($CC -dumpmachine)" in
 *darwin*|*apple*) # a double-clickable application; Unicorn is linked in
  a="$out/MHI2 emulator.app/Contents"; mkdir -p "$a/MacOS"; export MACOSX_DEPLOYMENT_TARGET=11.0; $CC $f ${ARCH:-} src/app.c "$UC/lib/libunicorn.a" -o "$a/MacOS/mhi2-emulator"
  $CC -fobjc-arc -O2 -Wall ${ARCH:-} src/phone_mac.m -framework Foundation -framework IOBluetooth -o "$a/MacOS/mhi2-phone"; codesign -s - -f "$a/MacOS/mhi2-phone" 2>/dev/null || true
  sed "s/VERSION/${VERSION:-0}/" app/Info.plist > "$a/Info.plist"; codesign -s - -f "$out/MHI2 emulator.app" 2>/dev/null || true; echo "$out/MHI2 emulator.app";;
 *mingw*) l="$UC/lib/libunicorn.a"; [ -f "$l" ] || { l="$out/unicorn.dll"; cp "$UC/lib/unicorn.dll" "$l"; }; $CC $f src/app.c "$l" -o "$out/mhi2-emulator.exe" -static -lpthread -lws2_32 -lwinmm -lole32 -lshell32 -lcomdlg32 -luuid; echo "$out/mhi2-emulator.exe";;
 *) l="$UC/lib/libunicorn.so.2"; if [ -f "$UC/lib/libunicorn.a" ]; then l="$UC/lib/libunicorn.a"; else cp "$l" "$out/"; fi; $CC $f src/app.c "$l" -o "$out/mhi2-emulator" '-Wl,-rpath,$ORIGIN' -lpthread -lm; echo "$out/mhi2-emulator";;
esac

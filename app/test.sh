#!/bin/sh
# Checks a finished program without any firmware: app/test.sh <output folder of build.sh>
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); cd "$1"
p="./mhi2-emulator"; [ -x "$p" ] || p="./mhi2-emulator.exe"; [ -x "$p" ] || p="./MHI2 emulator.app/Contents/MacOS/mhi2-emulator"
"$p" --selftest "$here/selftest/selftest.bin" | grep "self-test ok"   # the emulated board runs a program
d=$(mktemp -d); MHI2_EMU_DIR="$d" "$p" --no-browser --port 8790 > "$d/out" 2>&1 & u=http://127.0.0.1:8790; sleep 4
k=$(curl -sf $u/ | sed -n 's/.*KEY="\([0-9a-f]*\)".*/\1/p'); [ ${#k} = 32 ]
c() { curl -s -o "$d/body" -w '%{http_code}' "$@"; }
[ "$(c $u/api/state)" = 403 ]; [ "$(c -H 'Host: elsewhere.example' $u/)" = 403 ]                 # nobody but the page
[ "$(c -H "X-Key: $k" $u/api/state)" = 200 ]; grep -q '"idle"' "$d/body"
printf 'firmware=/nowhere\nmode=hmi' | c -X POST -H "X-Key: $k" --data-binary @- $u/api/start > /dev/null; sleep 4
[ "$(c -H "X-Key: $k" $u/api/state)" = 200 ]; grep -q '"stopped"' "$d/body"; grep -q "was not found" "$d/body"   # a wrong folder is named, not a crash
c -X POST -H "X-Key: $k" --data-binary x $u/api/stop > /dev/null; sleep 5                             # starts itself again, clean, same page
[ "$(c -H "X-Key: $k" $u/api/state)" = 200 ]; grep -q '"idle"' "$d/body"
c -X POST -H "X-Key: $k" --data-binary x $u/api/quit > /dev/null; sleep 3
if c $u/ > /dev/null; then echo "it did not quit"; exit 1; fi; echo "window ok"

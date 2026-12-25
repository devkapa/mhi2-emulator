#!/bin/sh
# src/unpack.h against 7-Zip, with made-up files (no firmware): tools/unpacktest/run.sh [work folder]. Needs 7zz (or Z7=<7-Zip>), Python 3, a C compiler
# with the address sanitizer (SAN= for one without).
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd); w=${1:-$(mktemp -d)}; mkdir -p "$w"; cd "$w"; rm -rf tree pk o; mkdir -p tree/MHI2_X/empty tree/MHI2_X/RCC/x pk
${CC:-cc} -g -O1 ${SAN--fsanitize=address,undefined} -Wno-unused -I"$here/src" "$here/tools/unpacktest/t.c" -o t ${LIBS:-}
${PYTHON:-python3} - <<'P'
import os,random
B='tree/MHI2_X/'
def mk(p,n,s):
    os.makedirs(os.path.dirname(B+p),exist_ok=True); r=random.Random(s); w=[bytes(r.randrange(256) for _ in range(r.randrange(3,90))) for _ in range(400)]; o=bytearray()
    while len(o)<n: o+=r.choice(w) if r.random()<.9 else (bytes(r.randrange(1,3000)) if r.random()<.5 else bytes(r.getrandbits(8) for _ in range(r.randrange(1,2000))))
    open(B+p,'wb').write(o[:n])
for k,(a,b,n) in enumerate([('app','app.img',9000001),('efs-sys','efs-system.img',2097152),('mifs-stage1','mifs-stage1.img',700000),('mifs-stage2','mifs-stage2.img',3000000)]):
    mk(f'MMX2/{a}/50/default/{b}',n,k); mk(f'MMX2/{a}/61/default/{b}',50000,k+10); mk(f'MMX2P/{a}/2/default/{b}',60000,k+20)
mk('RCC/x/a.bin',400000,40); mk('metainfo2.txt',3000,41); open(B+'RCC/x/zero.txt','w').close(); open(B+'MMX2/app/50/default/none.txt','w').close()
P
cp t tree/MHI2_X/RCC/x/tool.exe
z() { f=$1; shift; (cd tree; "${Z7:-7zz}" a -bso0 -bsp0 "$@" "../pk/$f" .); }
z def.7z; z ultra.7z -mx=9 -md=256m; z lzma.7z -m0=lzma; z lc8.7z -m0=lzma:lc=8:lp=0:pb=0; z lp3.7z -m0=lzma2:lc=1:lp=3:pb=4; z nosolid.7z -ms=off; z store.7z -mx=0; z plainhdr.7z -mhc=off
z blocks.7z -m0=lzma2:c=1m:d=256k -mmt=8; z parts.7z -mx=1 -v2m; z n.zip -tzip; z s.zip -tzip -mx=0; z zp.zip -tzip -v3m
z pw.7z -psecret; z pwh.7z -psecret -mhe=on; z pw.zip -tzip -psecret; z ppmd.7z -m0=ppmd; z lz.zip -tzip -mm=lzma; (cd tree; "${Z7:-7zz}" a -bso0 -bsp0 ../pk/part.7z MHI2_X/RCC)
bad=0; for f in def.7z ultra.7z lzma.7z lc8.7z lp3.7z nosolid.7z store.7z plainhdr.7z blocks.7z parts.7z.001 n.zip s.zip zp.zip.001; do
  rm -rf o; r=$(./t "pk/$f" o 2>err || true); for x in app/app.img efs-sys/efs-system.img mifs-stage1/mifs-stage1.img mifs-stage2/mifs-stage2.img; do cmp -s "o/${x%/*}/0/default/${x#*/}" "tree/MHI2_X/MMX2/${x%/*}/50/default/${x#*/}" || r="$r, $x differs"; done
  echo "$f: $r"; [ "$r" = ok ] || { bad=1; head -5 err; }; done
no() { r=$(./t "$1" o 2>err || true); case "$r" in no:*"$2"*) echo "$1: refused, $2";; *) echo "$1: WRONG: $r"; head -5 err; bad=1;; esac; }
no pk/pw.7z password; no pk/pwh.7z password; no pk/pw.zip password; no pk/ppmd.7z "not know"; no pk/lz.zip "not know"; no pk/part.7z "has no app"; no tree/MHI2_X/metainfo2.txt "not a .7z"; no /nowhere "cannot read"
rm pk/parts.7z.003; no pk/parts.7z.001 damaged
# cut off and changed packages: never a crash, never a wrong image called good
${PYTHON:-python3} - <<'P' || bad=1
import random,subprocess,sys,filecmp,os
X=os.path.abspath('t'+('.exe' if os.name=='nt' else ''))
r=random.Random(1); n=0; bad=0; T={'app/0/default/app.img':'app/50/default/app.img','efs-sys/0/default/efs-system.img':'efs-sys/50/default/efs-system.img','mifs-stage1/0/default/mifs-stage1.img':'mifs-stage1/50/default/mifs-stage1.img','mifs-stage2/0/default/mifs-stage2.img':'mifs-stage2/50/default/mifs-stage2.img'}
for f in ['def.7z','plainhdr.7z','lzma.7z','n.zip']:
    d=open('pk/'+f,'rb').read()
    for k in range(24):
        b=bytearray(d)
        if k<4: b=b[:r.randrange(len(b))]
        elif k<14 and f!='def.7z': i=r.randrange(len(b)-600,len(b)); b[i]^=1<<r.randrange(8)
        else: i=r.randrange(len(b)); b[i]^=1<<r.randrange(8)
        open('pk/hurt','wb').write(b); p=subprocess.run([X,'pk/hurt','o'],capture_output=True,timeout=60); n+=1; good=p.stdout==b'ok\n'
        if p.stderr or not (good or p.stdout.startswith(b'no: ')) or (good and not all(filecmp.cmp('o/'+a,'tree/MHI2_X/MMX2/'+c,False) for a,c in T.items())): bad+=1; print(f,k,p.stdout[:200],p.stderr[:600])
print(n,'damaged packages,',bad,'handled wrongly'); sys.exit(bad>0)
P
[ $bad = 0 ] && echo "unpack ok" || { echo "unpack FAILED"; exit 1; }

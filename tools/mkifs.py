# scratch copy of the first-stage image with named files replaced in place (never larger than the original)
import sys,struct
src,dst=sys.argv[1:3]; d=bytearray(open(src,'rb').read()); H=-1
while 1: # the image header, not the startup program's copy of the word
    H=d.find(b'imagefs',H+1); assert H>=0,'no image file system'
    n,ds,do=struct.unpack_from('<III',d,H+8)
    if H%4==0 and do<ds<=n<=len(d)-H: break
dsz=struct.unpack_from('<I',d,H+12)[0]; doff=struct.unpack_from('<I',d,H+16)[0]
ent={}; p=H+doff
while p<H+dsz:
    size=struct.unpack_from('<H',d,p)[0]
    if not size: break
    mode=struct.unpack_from('<I',d,p+8)[0]
    if mode&0xf000==0x8000:
        off,sz=struct.unpack_from('<II',d,p+24); name=bytes(d[p+32:p+size]).split(b'\0')[0].decode(); ent[name]=(p,off,sz)
    p+=size
for a in sys.argv[3:]:
    n,f=a.split('=',1); e,off,sz=ent[n]; b=open(f,'rb').read(); room=(sz+0xfff)&~0xfff
    assert len(b)<=room,(n,len(b),room); d[H+off:H+off+len(b)]=b; struct.pack_into('<I',d,e+28,len(b)); print(n,sz,'->',len(b))
open(dst,'wb').write(d)

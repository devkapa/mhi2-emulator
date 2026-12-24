# script + files for the guest: sector 0..63 script, then the files; the script copies them out with dd
import sys
out,script=sys.argv[1:3]; body=open(script,'rb').read(); pre=b'mkf(){ dd if=/dev/mnand0t200 of=$1 bs=512 skip=$2 count=$3 2>/dev/null; }\n'; pos=64; data=b''
for a in sys.argv[3:]:
    n,f=a.split('=',1); b=open(f,'rb').read(); s=(len(b)+511)//512; pre+=b'mkf %s %d %d\n'%(n.encode(),pos,s); data+=b.ljust(s*512,b"\n" if n.endswith((".json",".properties",".play",".txt",".sh")) else b"\0"); pos+=s
h=pre+body+b'\nexit\n'; assert len(h)<=32768; open(out,'wb').write(h.ljust(32768,b'\n')+data)

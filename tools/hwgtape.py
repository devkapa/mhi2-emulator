# lists what the Audi HMI sent to the stand-in graphics library: hwgtape.py <file.av>
import sys,struct,collections
T={40:'call',41:'tex',42:'sub',43:'shader',44:'name',45:'draw',46:'swap',47:'log'}
def records(f):
    with open(f,'rb') as d:   # a file or a pipe
        while len(h:=d.read(16))==16:
            m,t,s,n=struct.unpack('<4I',h)
            if m!=0x31564148 or n>1<<24: raise ValueError('not a recording, or damaged')
            if len(b:=d.read(n))<n: return
            yield t,s,b
if __name__=='__main__':
    c=collections.Counter(); k=0
    for t,s,b in records(sys.argv[1]):
        c[T.get(t,t),s if t in(40,) else 0]+=1
        if t==43: print('shader',s,len(b)); open(f'{sys.argv[1]}.{s}.nvb','wb').write(b)
        elif t==44 and s in(1,2): print(('','attr','uniform')[s],struct.unpack('<Ii',b[:8]),b[8:].split(b'\0')[0])
        elif t==44 and s==0: print('new shader',struct.unpack('<II',b))
        elif t in(41,42) and k<60: k+=1; print(T[t],struct.unpack('<8I',b[:32]))
        elif t==46: print('swap',struct.unpack('<2I',b))
        elif t==40 and s in (2,10,15): print('call',s,struct.unpack('<6I',b))
    print(c)

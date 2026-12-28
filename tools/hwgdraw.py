# draws what the Audi HMI sent to the stand-in graphics library: hwgdraw.py <file.av> <out folder> [last n frames]
import sys,struct,os,zlib,collections
import numpy as np
from hwgtape import records
F32=np.float32
def png(p,a):
    a=np.clip(a[::-1,:,:3]*255+.5,0,255).astype(np.uint8); h,w,_=a.shape
    r=b''.join(b'\0'+a[y].tobytes() for y in range(h)); c=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(p,'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+c(b'IDAT',zlib.compress(r,6))+c(b'IEND',b''))
def pixels(b,w,h,fmt,ty,row):
    o=np.ones((h,w,4),F32)
    if not row: return o*0
    if ty in(0x8363,0x8033,0x8034):
        v=np.frombuffer(b,np.uint8,row*h).reshape(h,row)[:,:w*2].copy().view('<u2').astype(np.uint32)
        if ty==0x8363: ch=(v>>11&31)/31,(v>>5&63)/63,(v&31)/31,np.ones_like(v)
        elif ty==0x8033: ch=(v>>12&15)/15,(v>>8&15)/15,(v>>4&15)/15,(v&15)/15
        else: ch=(v>>11&31)/31,(v>>6&31)/31,(v>>1&31)/31,(v&1)
        return np.stack(ch,2).astype(F32)
    k={0x1908:4,0x80E1:4,0x1907:3,0x190A:2}.get(fmt,1); v=np.frombuffer(b,np.uint8,row*h).reshape(h,row)[:,:w*k].reshape(h,w,k)/F32(255)
    if fmt==0x1908: return v.astype(F32)
    if fmt==0x80E1: return v[:,:,[2,1,0,3]].astype(F32)
    if fmt==0x1907: o[:,:,:3]=v
    elif fmt==0x190A: o[:,:,:3]=v[:,:,:1]; o[:,:,3]=v[:,:,1]
    elif fmt==0x1906: o[:]=v # colours are premultiplied
    else: o[:,:,:3]=v
    return o
FAC={0:lambda s,d:0,1:lambda s,d:1,0x300:lambda s,d:s,0x301:lambda s,d:1-s,0x302:lambda s,d:s[...,3:],0x303:lambda s,d:1-s[...,3:],0x304:lambda s,d:d[...,3:],0x305:lambda s,d:1-d[...,3:],0x306:lambda s,d:d,0x307:lambda s,d:1-d,0x308:lambda s,d:np.minimum(s[...,3:],1-d[...,3:])}
class Gpu:
    def __init__(g): g.scr=np.zeros((480,800,4),F32); g.tex={}; g.par={}; g.fb={}; g.fbo=0; g.unit=0; g.bound={}; g.prog=0; g.uni={}; g.names={}; g.loc={}; g.on=set(); g.bf=(1,0); g.cc=np.zeros(4,F32); g.mask=[1]*4; g.sc=(0,0,800,480); g.vp=(0,0,800,480); g.straight=set()
    def target(g): return g.scr if not g.fbo else g.tex.get(g.fb.get(g.fbo))
    def box(g,t):
        h,w=t.shape[:2]; x0,y0,x1,y1=0,0,w,h
        if 0x0C11 in g.on: x,y,a,b=g.sc; x0,y0,x1,y1=max(0,x),max(0,y),max(0,min(w,x+a)),max(0,min(h,y+b))
        return x0,y0,x1,y1
    def call(g,s,b):
        v=struct.unpack('<6i',b); u=struct.unpack('<6I',b)
        if s==1: g.bound[g.unit]=u[0]
        elif s==2: g.fbo=u[0]
        elif s==3: g.bf=u[:2]
        elif s==4 and u[0]&0x4000:
            t=g.target()
            if t is not None: x0,y0,x1,y1=g.box(t); m=[i for i in range(4) if g.mask[i]]; t[y0:y1,x0:x1,m]=g.cc[m]
        elif s==5: g.cc=np.array(struct.unpack('<4f',b[:16]),F32)
        elif s==6: g.mask=u[:4]
        elif s==7: g.tex.pop(u[0],None); g.par.pop(u[0],None); g.bound={k:x for k,x in g.bound.items() if x!=u[0]}
        elif s==8: g.on.discard(u[0])
        elif s==9: g.on.add(u[0])
        elif s==10: g.fb[u[0]]=u[1]; g.straight.discard(u[1])   # drawn into: already multiplied
        elif s==11: g.sc=v[:4]
        elif s==12: g.par.setdefault(g.bound.get(g.unit,0),{})[u[0]]=u[1]
        elif s==13: g.uni[v[0]]=v[1]
        elif s==14: g.prog=u[0]
        elif s==15: g.vp=v[:4]
        elif s==16: g.unit=u[0]
    def name(g,s,b):
        if s in(1,2): p,l=struct.unpack('<Ii',b[:8]); g.names[(p if s==2 else 0,b[8:].split(b'\0')[0].decode())]=l
        elif s>=8: g.uni[s-8]=np.frombuffer(b,F32,16).reshape(4,4).T
    def u(g,n,d=None): return g.uni.get(g.names.get((g.prog,n)),d)
    def draw(g,b):
        t=g.target()
        if t is None: return
        mode,cnt,nv=struct.unpack_from('<3I',b); o=12; hs=[struct.unpack_from('<10I',b,o+40*i) for i in range(8)]; o+=320; ix=np.frombuffer(b,'<u2',cnt,o).astype(int); o+=(cnt*2+3)&~3; A=[]
        for h in hs:
            on,sz,ty,nm,st,by=h[:6]
            if by:
                dt,q=({0x1406:('<f4',1),0x140C:('<i4',65536),0x1402:('<i2',32767 if nm else 1),0x1403:('<u2',65535 if nm else 1),0x1401:('u1',255 if nm else 1),0x1400:('i1',127 if nm else 1)})[ty]
                a=np.ndarray((nv,sz),dt,b,o,(st,np.dtype(dt).itemsize)).astype(F32)/q; o+=(by+3)&~3; f=np.tile(np.array([0,0,0,1],F32),(nv,1)); f[:,:sz]=a
            else: f=np.tile(np.array(struct.unpack('<4f',struct.pack('<4I',*h[6:])),F32),(nv,1))
            A.append(f)
        L=lambda n:A[g.names[(0,n)]]; I=np.eye(4,dtype=F32)
        P=L('a_vertex')@(g.u('u_projectionMatrix',I)@g.u('u_modelviewMatrix',I)).T; T=L('a_texCoords') # the unit's vertex shader has no texture matrix, although the library sets one
        C=L('a_color')
        X=(P[:,0]/P[:,3]+1)/2*g.vp[2]+g.vp[0]; Y=(P[:,1]/P[:,3]+1)/2*g.vp[3]+g.vp[1]
        tid=g.bound.get(g.u('u_sampler',0) or 0,0); tx=g.tex.get(tid); par=g.par.get(tid,{})
        tri=[(ix[i],ix[i+1],ix[i+2]) for i in range(0,cnt-2,3)] if mode==4 else [(ix[i],ix[i+1],ix[i+2]) if i%2==0 else (ix[i+1],ix[i],ix[i+2]) for i in range(cnt-2)] if mode==5 else [(ix[0],ix[i],ix[i+1]) for i in range(1,cnt-1)] if mode==6 else []
        bx0,by0,bx1,by1=g.box(t)
        for a,bb,c in tri:
            xs,ys=X[[a,bb,c]],Y[[a,bb,c]]
            if not np.isfinite(xs).all() or not np.isfinite(ys).all(): continue
            x0,x1=max(bx0,int(np.floor(xs.min()))),min(bx1,int(np.ceil(xs.max()))); y0,y1=max(by0,int(np.floor(ys.min()))),min(by1,int(np.ceil(ys.max())))
            ar=(xs[1]-xs[0])*(ys[2]-ys[0])-(xs[2]-xs[0])*(ys[1]-ys[0])
            if x0>=x1 or y0>=y1 or abs(ar)<1e-6: continue
            px=np.arange(x0,x1)+.5; py=(np.arange(y0,y1)+.5)[:,None]; e=lambda i,j:((xs[j]-xs[i])*(py-ys[i])-(ys[j]-ys[i])*(px-xs[i]))/ar
            w0,w1,w2=e(1,2),e(2,0),e(0,1); s=1 if ar>0 else -1
            def edge(w,i,j): dx,dy=(xs[j]-xs[i])*s,(ys[j]-ys[i])*s; return (w>1e-6)|((abs(w)<=1e-6)&((dy>0)|((dy==0)&(dx<0))))
            m=edge(w0,1,2)&edge(w1,2,0)&edge(w2,0,1)
            if not m.any(): continue
            W=np.stack([w0[m],w1[m],w2[m]],1).astype(F32); src=W@C[[a,bb,c]]
            if tx is not None:
                tc=W@T[[a,bb,c]]; H,V=tx.shape[:2]; fx,fy=tc[:,0]*V,tc[:,1]*H
                wr=lambda i,n,p:np.mod(i,n) if par.get(p)==0x2901 else np.clip(i,0,n-1)
                if par.get(0x2800)==0x2600: tv=tx[wr(np.floor(fy).astype(int),H,0x2803),wr(np.floor(fx).astype(int),V,0x2802)]
                else:
                    fx-=.5; fy-=.5; ix0,iy0=np.floor(fx).astype(int),np.floor(fy).astype(int); ax,ay=(fx-ix0)[:,None],(fy-iy0)[:,None]; S=lambda yy,xx:tx[wr(yy,H,0x2803),wr(xx,V,0x2802)]
                    tv=(S(iy0,ix0)*(1-ax)+S(iy0,ix0+1)*ax)*(1-ay)+(S(iy0+1,ix0)*(1-ax)+S(iy0+1,ix0+1)*ax)*ay
                src=src*tv
                if tid in g.straight: src[:,:3]*=tv[:,3:] # u_premultiplied is never set: the unit's shader multiplies pictures by their alpha
            r=t[y0:y1,x0:x1]; dst=r[m]
            if 0x0BE2 in g.on: src=src*FAC[g.bf[0]](src,dst)+dst*FAC[g.bf[1]](src,dst)
            src=np.clip(src,0,1)
            for i in range(4):
                if not g.mask[i]: src[:,i]=dst[:,i]
            r[m]=src
    def feed(g,t,s,b):
        if t==40: g.call(s,b)
        elif t==44: g.name(s,b)
        elif t==45: g.draw(b)
        elif t in(41,42):
            i,x,y,w,h,fm,ty,row=struct.unpack('<8I',b[:32]); p=pixels(b[32:],w,h,fm,ty,row); q=g.tex.get(i)
            if t==41: (g.straight.discard if fm==0x1906 else g.straight.add)(i)
            if t==41: g.tex[i]=p
            elif q is not None and y+h<=q.shape[0] and x+w<=q.shape[1]: q[y:y+h,x:x+w]=p
def main(f,out,last=6):
    g=Gpu(); k=0; end=collections.deque(maxlen=last)
    for t,s,b in records(f):
        if t!=46: g.feed(t,s,b)
        else:
            k+=1
            end.append((k,g.scr.copy()))
    if not k: raise SystemExit('the HMI has not drawn anything')
    os.makedirs(out,exist_ok=True)
    for i,a in end: png(f'{out}/k{i:04d}.png',a)
    print(k,'frames')
if __name__=='__main__': main(sys.argv[1],sys.argv[2],int(sys.argv[3]) if len(sys.argv)>3 else 6)

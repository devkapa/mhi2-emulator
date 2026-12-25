// The network. The unit's own "virtual PCIe Ethernet" driver (devnp-mib-mmx.so) runs unchanged; this is the card it talks to: two rings of
// descriptors in memory both sides see, and one doorbell. Behind it a small gateway: the unit is 10.173.189.1 (as on its own Wi-Fi), this
// computer 10.173.189.2. The unit reaches this computer's own ports (127.0.0.1) and nothing else; -f tcp:<port here>:<port of the unit>
// (or udp:) opens a port of the unit on 127.0.0.1, port here 0 = any free one. The gateway has its own thread; two rings carry the frames.
#define NCARD 0x7f100000u // the shared memory; the doorbell is in the page before (NBELL)
#define NBELL 0x7f001000u
#define NCSZ 0x10000u
#define NIRQ 131
#define NRX 256
#define NTX 256
#ifndef _WIN32
#include <poll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
typedef int nsock; typedef struct pollfd npoll; typedef socklen_t nlen;
#define NBAD(s) ((s)<0)
#define nclose close
#define npolls(p,n,t) poll(p,n,t)
static int nagain(void){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR;} static void nonblock(nsock s){fcntl(s,F_SETFL,O_NONBLOCK);fcntl(s,F_SETFD,FD_CLOEXEC);}
#else
typedef SOCKET nsock; typedef WSAPOLLFD npoll; typedef int nlen;
#define NBAD(s) ((s)==INVALID_SOCKET)
#define nclose closesocket
#define SHUT_WR SD_SEND
static int npolls(npoll*p,int n,int t){if(!n){Sleep(t);return 0;}return WSAPoll(p,n,t);}
static int nagain(void){int e=WSAGetLastError();return e==WSAEWOULDBLOCK||e==WSAECONNRESET;} static void nonblock(nsock s){u_long y=1;ioctlsocket(s,FIONBIO,&y);}
#endif
#define NB(p) ((void*)(p))
#define RN (1u<<20)
typedef struct{uint8_t b[RN];volatile uint32_t h,t;}ring; static ring n_tx,n_rx; // from the unit, to the unit: length (2 bytes), frame
static int neton; static uint8_t*ncard; static uint32_t rfree(ring*r){return RN-(__atomic_load_n(&r->t,__ATOMIC_ACQUIRE)-__atomic_load_n(&r->h,__ATOMIC_ACQUIRE));}
static void rcopy(ring*r,uint32_t at,void*d,uint32_t n,int in){uint32_t o=at%RN,k=n<RN-o?n:RN-o;if(in){memcpy(r->b+o,d,k);memcpy(r->b,(uint8_t*)d+k,n-k);}else{memcpy(d,r->b+o,k);memcpy((uint8_t*)d+k,r->b,n-k);}}
static int rput(ring*r,void*d,uint16_t n){uint32_t t=r->t;if(rfree(r)<n+2u)return 0;rcopy(r,t,&n,2,1);rcopy(r,t+2,d,n,1);__atomic_store_n(&r->t,t+2+n,__ATOMIC_RELEASE);return 1;}
static int rget(ring*r,uint8_t*d){uint32_t h=r->h;uint16_t n;if(h==__atomic_load_n(&r->t,__ATOMIC_ACQUIRE))return 0;rcopy(r,h,&n,2,0);rcopy(r,h+2,d,n,0);__atomic_store_n(&r->h,h+2+n,__ATOMIC_RELEASE);return n;}

// ---- the card, seen from the unit; runs in the engine's thread. A descriptor: 7 words: address, length, whole length, -, state, -, -
static uint32_t nrxi; static double nbeat,nirq;
static uint32_t*nw(uint32_t o){return (uint32_t*)(ncard+o);}
static uint8_t*nmem_(uint32_t a,uint32_t n){a&=0x0fffffff;return a+(uint64_t)n<=ramsz?ram+a:0;} // the unit gives addresses of its first 256 MB
static void ncardinit(void){ memset(ncard,0,NCSZ); *nw(24)=0x400; *nw(28)=NRX; *nw(48)=0x400+NRX*28; *nw(52)=NTX; *nw(68)=NTX-1; *nw(0)=1; }
static void nbell(void){ // frames of the unit
  static uint8_t f[4096]; uint32_t i=(*nw(68)+1)%NTX; for(int g=0;g<NTX;g++){ uint32_t*d=nw(0x400+NRX*28+i*28); if(!(d[4]&0x80000000u)||d[4]&0x40000000u)break;
    uint32_t n=0,parts=d[4]&0xffff; if(!parts||parts>NTX)parts=1; for(uint32_t k=0;k<parts;k++){uint32_t*q=nw(0x400+NRX*28+(i+k)%NTX*28),l=q[1];uint8_t*s=nmem_(q[0],l);if(s&&n+l<=sizeof f){memcpy(f+n,s,l);n+=l;}if(k)q[4]=0;}
    if(n>=14)rput(&n_tx,f,n); d[4]|=0x40000000u; i=(i+parts)%NTX; *nw(68)=(i+NTX-1)%NTX; } }
static int ncardin(void){ // frames for the unit; 1 = tell it
  int any=0; if(!(*nw(4)&2)){nrxi=0;return 0;} static uint8_t f[4096]; static int have; for(;;){ uint32_t*d=nw(0x400+nrxi*28); if(!(d[4]&0x80000000u)||d[4]&0x40000000u)break; if(!have&&!(have=rget(&n_rx,f)))break;
    uint8_t*b=nmem_(d[0],have);if(b)memcpy(b,f,have);d[1]=d[2]=have;have=0;__atomic_thread_fence(__ATOMIC_RELEASE);d[4]|=0x40000000u;nrxi=(nrxi+1)%NRX;any=1;}
  double t=now(); if(t-nbeat>0.05){nbeat=t;++*nw(16);} if(!any&&t-nirq>0.002&&nw(0x400+(nrxi+NRX-1)%NRX*28)[4]&0x40000000u)any=1; // still not taken: ask again
  if(any)nirq=t; return any; }

// ---- the gateway
#define GW 0x0aadbd02u
#define ME 0x0aadbd01u
static const uint8_t gwmac[6]={2,0,0,0,0,2}; static uint8_t memac[6]={2,0,0,0,0,1}; static int ipup;
static uint16_t g16(const uint8_t*p){return p[0]<<8|p[1];} static uint32_t g32(const uint8_t*p){return (uint32_t)p[0]<<24|p[1]<<16|p[2]<<8|p[3];}
static void p16(uint8_t*p,uint32_t v){p[0]=v>>8;p[1]=v;} static void p32(uint8_t*p,uint32_t v){p16(p,v>>16);p16(p+2,v);}
static int ntrace; static void show(const char*w,const uint8_t*b,int n){if(!ntrace)return;fprintf(stderr,"[%s %d:",w,n);for(int i=0;i<n&&i<60;i++)fprintf(stderr," %02x",b[i]);fprintf(stderr,"]\n");}
static uint32_t csum(const uint8_t*p,int n,uint32_t s){for(;n>1;n-=2,p+=2)s+=g16(p);if(n)s+=p[0]<<8;while(s>>16)s=(s&0xffff)+(s>>16);return s;}
static void ether(int type,uint8_t*f,int n){memcpy(f,memac,6);memcpy(f+6,gwmac,6);p16(f+12,type);while(n<46)f[14+n++]=0;show("here",f,n+14);rput(&n_rx,f,n+14);}
static uint16_t ipid;
#define HD 34 // Ethernet and IP headers, free in front of what ipout gets
static void ipout(int pr,uint8_t*f,int n){uint8_t*b=f+14;memset(b,0,20);b[0]=0x45;p16(b+2,n+20);p16(b+4,++ipid);b[8]=64;b[9]=pr;p32(b+12,GW);p32(b+16,ME);p16(b+10,~csum(b,20,0));ether(0x800,f,n+20);}
static uint32_t pseudo(int pr,int n){uint8_t p[12];p32(p,GW);p32(p+4,ME);p[8]=0;p[9]=pr;p16(p+10,n);return csum(p,12,0);}
// TCP. The unit drops a frame when it is short of buffers: three equal answers or a silence start again at the first unanswered byte.
// o = bytes for the unit not yet acknowledged, top = the highest number ever sent
#define MSS 1448
#define OBUF 131072
#define IBUF 65535
typedef struct{nsock fd;int st;uint16_t gp,pp;uint32_t una,nxt,rcv;uint32_t wnd;uint32_t top;int on,sent,eof,fin,gfin,dup;double at;uint8_t o[OBUF];uint8_t*in;int inn;}tcb; // st 0 free, 1 connecting, 2 open
static tcb C_[64]; static struct{nsock fd;int udp,gp,here;struct sockaddr_in last;int lp;}F_[300]; static int nf; static uint16_t eph=40000;
static struct{nsock fd;int on;uint16_t gp,pp;double at;}Us[32];
#define AIR 5290 // the simulated Bluetooth: a phone that connects here waits until the unit's radio calls out, so the unit's firewall for the Wi-Fi stays out of it
static nsock air;static int airon;
static nsock airget(void){if(!airon)return socket(AF_INET,SOCK_STREAM,0);char b;airon=0;int k=recv(air,NB(&b),1,MSG_PEEK);if(k==0||(k<0&&!nagain())){nclose(air);return socket(AF_INET,SOCK_STREAM,0);}airon=2;return air;}
static void tcpout(tcb*c,int fl,const uint8_t*d,int n,uint32_t seq){uint8_t b[HD+24+MSS];uint8_t*t=b+HD;int h=fl&2?24:20;memset(t,0,h);p16(t,c->pp);p16(t+2,c->gp);p32(t+4,seq);if(fl&16)p32(t+8,c->rcv);
  t[12]=h/4<<4;t[13]=fl;int w=IBUF-c->inn;if(w>60000)w=60000;p16(t+14,w);if(fl&2){t[20]=2;t[21]=4;p16(t+22,MSS);} if(n)memcpy(t+h,d,n);p16(t+16,~csum(t,h+n,pseudo(6,h+n)));ipout(6,b,h+n);}
static void drop(tcb*c,int rst){if(rst)tcpout(c,20,0,0,c->nxt);if(!NBAD(c->fd))nclose(c->fd);free(c->in);c->in=0;c->st=0;}
static tcb*fresh(nsock fd,int gp,int pp){for(int i=0;i<64;i++)if(!C_[i].st){tcb*c=&C_[i];uint8_t*in=malloc(IBUF);memset(c,0,offsetof(tcb,o));c->inn=0;c->in=in;c->fd=fd;c->gp=gp;c->pp=pp;c->nxt=c->una=c->top=1000u*(eph+1);nonblock(fd);int y=1;setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,NB(&y),sizeof y);c->at=now();return c;}return 0;}
static struct sockaddr_in lo(int port){struct sockaddr_in a;memset(&a,0,sizeof a);a.sin_family=AF_INET;a.sin_port=htons(port);a.sin_addr.s_addr=htonl(0x7f000001);return a;}
static void again_(tcb*c){c->sent=0;c->nxt=c->una;c->fin=0;c->dup=0;c->at=now();}
static void push(tcb*c){ // send what fits in the unit's window
  while(c->st==2&&c->sent<c->on&&(uint32_t)c->sent<c->wnd&&rfree(&n_rx)>65536){int n=c->on-c->sent;if(n>MSS)n=MSS;if((uint32_t)(c->sent+n)>c->wnd)n=c->wnd-c->sent;tcpout(c,24,c->o+c->sent,n,c->una+c->sent);c->sent+=n;c->nxt=c->una+c->sent;if((int)(c->nxt-c->top)>0)c->top=c->nxt;c->at=now();}
  if(c->st==2&&c->eof&&!c->fin&&c->sent==c->on){tcpout(c,17,0,0,c->nxt);c->nxt++;if((int)(c->nxt-c->top)>0)c->top=c->nxt;c->fin=1;c->at=now();} }
static void drain(tcb*c){while(c->inn){int k=send(c->fd,NB(c->in),c->inn,0);if(k<=0){if(k<0&&!nagain())drop(c,1);return;}int full=c->inn>IBUF/2;memmove(c->in,c->in+k,c->inn-k);c->inn-=k;if(full&&c->inn<=IBUF/2)tcpout(c,16,0,0,c->nxt);} if(c->gfin==1){shutdown(c->fd,SHUT_WR);c->gfin=2;}}
static void tcpin(uint8_t*t,int n){ if(n<20)return;int h=t[12]>>2,fl=t[13];if(h<20||h>n)return;uint16_t gp=g16(t),pp=g16(t+2);uint32_t seq=g32(t+4),ack=g32(t+8);n-=h;t+=h;uint32_t wnd=g16(t-h+14);
  tcb*c=0;for(int i=0;i<64;i++)if(C_[i].st&&C_[i].gp==gp&&C_[i].pp==pp)c=&C_[i];
  if(!c){ if(fl&4)return; if((fl&18)==2){nsock s=pp==AIR?airget():socket(AF_INET,SOCK_STREAM,0);struct sockaddr_in a=lo(pp);int up=pp==AIR?airon==2:!NBAD(s)&&connect(s,(void*)&a,sizeof a)==0;if(pp==AIR)airon=0;if(up&&(c=fresh(s,gp,pp))){c->rcv=seq+1;c->wnd=wnd;tcpout(c,18,0,0,c->nxt);c->top=++c->nxt;c->st=1;return;}if(!NBAD(s))nclose(s);}
    static tcb x;x.gp=gp;x.pp=pp;x.rcv=seq+n+!!(fl&3);x.inn=0;x.nxt=ack;tcpout(&x,20,0,0,x.nxt);return; }
  if(fl&4){drop(c,0);return;} c->at=now();
  if(c->st==1){ if((fl&18)==18&&ack==c->nxt){c->rcv=seq+1;c->una=ack;c->wnd=wnd;c->st=2;tcpout(c,16,0,0,c->nxt);push(c);return;} if((fl&18)==16&&ack==c->nxt){c->una=ack;c->st=2;}else return; }
  if(fl&16){uint32_t k=ack-c->una;if(k&&k<=c->top-c->una){uint32_t d=k>(uint32_t)c->on?(uint32_t)c->on:k;memmove(c->o,c->o+d,c->on-d);c->on-=d;c->sent-=d;if(c->sent<0)c->sent=0;c->una=ack;c->dup=0;if((int)(c->nxt-ack)<0){c->nxt=ack;c->fin=k>d;}} else if(!k&&!n&&!(fl&3)&&c->sent&&wnd==c->wnd&&++c->dup==3)again_(c); c->wnd=wnd;}
  int got=n||(fl&1); if(got&&seq==c->rcv&&!c->gfin){int r=IBUF-c->inn;int k=n<r?n:r;memcpy(c->in+c->inn,t,k);c->inn+=k;c->rcv+=k;if((fl&1)&&k==n){c->rcv++;c->gfin=1;}drain(c);if(!c->st)return;}
  if(got)tcpout(c,16,0,0,c->nxt); push(c); if(c->gfin&&c->fin&&c->una==c->nxt)drop(c,0); }
static void udpout(int gp,int pp,uint8_t*b,int n){uint8_t*u=b+HD;p16(u,pp);p16(u+2,gp);p16(u+4,n+8);p16(u+6,0);uint16_t s=~csum(u,n+8,pseudo(17,n+8));p16(u+6,s?s:0xffff);ipout(17,b,n+8);}
static void udpin(uint8_t*u,int n){ if(n<8)return;uint16_t gp=g16(u),pp=g16(u+2);
  for(int i=0;i<nf;i++)if(F_[i].udp&&F_[i].gp==gp&&F_[i].lp==pp){sendto(F_[i].fd,NB(u+8),n-8,0,(void*)&F_[i].last,sizeof F_[i].last);return;}
  int k=-1;for(int i=0;i<32;i++){if(Us[i].on&&Us[i].gp==gp&&Us[i].pp==pp){k=i;break;}if(!Us[i].on&&(k<0||Us[k].on))k=i;else if(k<0||(Us[k].on&&Us[i].at<Us[k].at))k=i;}
  if(Us[k].on&&(Us[k].gp!=gp||Us[k].pp!=pp)){nclose(Us[k].fd);Us[k].on=0;}
  if(!Us[k].on){nsock s=socket(AF_INET,SOCK_DGRAM,0);if(NBAD(s))return;struct sockaddr_in a=lo(0);bind(s,(void*)&a,sizeof a);a=lo(pp);connect(s,(void*)&a,sizeof a);nonblock(s);Us[k].fd=s;Us[k].on=1;Us[k].gp=gp;Us[k].pp=pp;} Us[k].at=now();send(Us[k].fd,NB(u+8),n-8,0);}
static void ipin(uint8_t*b,int n){ if(n<20||b[0]>>4!=4)return;int h=(b[0]&15)*4,l=g16(b+2);if(l>n||h>l)return;if(g32(b+16)!=GW||(g16(b+6)&0x3fff))return;uint8_t*p=b+h;l-=h;
  if(b[9]==1&&l>=8&&p[0]==8){uint8_t r[1520];if(l>1480)return;memcpy(r+HD,p,l);r[HD]=0;p16(r+HD+2,0);p16(r+HD+2,~csum(r+HD,l,0));ipout(1,r,l);} else if(b[9]==6)tcpin(p,l); else if(b[9]==17)udpin(p,l); }
static void pkt(uint8_t*f,int n){ show("unit",f,n); if(n<34)return; int ty=g16(f+12); memcpy(memac,f+6,6); if(!ipup&&(ty==0x806||ty==0x800)){ipup=1;fprintf(stderr,"[network up: unit 10.173.189.1, this computer 10.173.189.2]\n");}
  if(ty==0x800)ipin(f+14,n-14); else if(ty==0x806&&n>=42&&g16(f+20)==1&&g32(f+38)==GW){uint8_t r[64];memset(r,0,sizeof r);memcpy(r+14,f+14,6);p16(r+20,2);memcpy(r+22,gwmac,6);p32(r+28,GW);memcpy(r+32,f+22,10);ether(0x806,r,28);} }
static void*netrun(void*x){ static uint8_t b[65600];
#ifndef _WIN32
  signal(SIGPIPE,SIG_IGN);
#endif
  static npoll p[420]; static int w[420];
  for(;;){ int c; while(rfree(&n_rx)>RN/2&&(c=rget(&n_tx,b)))pkt(b,c);
    int np=0,nw=0; if(ipup)for(int i=0;i<nf;i++){p[np].fd=F_[i].fd;p[np].events=POLLIN;p[np].revents=0;w[np++]=i;} nw=np;
    for(int i=0;i<64;i++){tcb*k=&C_[i];if(!k->st)continue;if(now()-k->at>.3&&k->st==2&&(k->sent||k->fin)){again_(k);push(k);} if(k->st==1&&now()-k->at>15){drop(k,0);continue;}
      int ev=(k->st==2&&!k->eof&&k->on<OBUF?POLLIN:0)|(k->inn?POLLOUT:0);if(ev){p[np].fd=k->fd;p[np].events=ev;p[np].revents=0;w[np++]=i;}}
    int uw=np;for(int i=0;i<32&&np<420;i++)if(Us[i].on){p[np].fd=Us[i].fd;p[np].events=POLLIN;p[np].revents=0;w[np++]=i;}
    npolls(p,np,1); if(rfree(&n_rx)<RN/2)continue;
    for(int q=0;q<np;q++){if(!p[q].revents)continue;int i=w[q];uint8_t u[2100];
      if(q<nw){ if(F_[i].udp){nlen sl=sizeof F_[i].last;int k=recvfrom(F_[i].fd,NB(u+HD+8),1472,0,(void*)&F_[i].last,&sl);if(k>=0){F_[i].lp=ntohs(F_[i].last.sin_port);udpout(F_[i].gp,F_[i].lp,u,k);}}
        else{nsock s=accept(F_[i].fd,0,0);tcb*k;if(!NBAD(s)&&F_[i].gp==AIR){if(airon)nclose(air);air=s;airon=1;nonblock(s);}else if(!NBAD(s)){if(++eph<40000)eph=40000;k=fresh(s,F_[i].gp,eph);if(!k){nclose(s);continue;}k->st=1;tcpout(k,2,0,0,k->nxt);k->top=++k->nxt;}} }
      else if(q<uw){tcb*k=&C_[i];if(!k->st)continue;if(p[q].revents&POLLOUT)drain(k);if(k->st&&(p[q].revents&(POLLIN|POLLHUP|POLLERR))&&!k->eof&&k->on<OBUF){int r=recv(k->fd,NB(k->o+k->on),OBUF-k->on,0);if(r>0)k->on+=r;else if(r==0||!nagain())k->eof=1;push(k);}}
      else{int k=recv(Us[i].fd,NB(u+HD+8),1472,0);if(k>=0)udpout(Us[i].gp,Us[i].pp,u,k);else if(!nagain()){nclose(Us[i].fd);Us[i].on=0;}} }
    for(int i=0;i<64;i++)if(C_[i].st==2)push(&C_[i]); } return 0; }
static int fwd1(int u,int a,int b){nsock f=socket(AF_INET,u?SOCK_DGRAM:SOCK_STREAM,0);int y=1;(void)y;if(NBAD(f))return -1;
#ifndef _WIN32
  setsockopt(f,SOL_SOCKET,SO_REUSEADDR,&y,sizeof y);
#endif
  struct sockaddr_in l=lo(a);nlen z=sizeof l;if(nf==300||bind(f,(void*)&l,sizeof l)||(!u&&listen(f,16))){fprintf(stderr,"port %d on this computer is in use\n",a);nclose(f);return -1;}
  nonblock(f);getsockname(f,(void*)&l,&z);F_[nf].fd=f;F_[nf].udp=u;F_[nf].here=ntohs(l.sin_port);F_[nf++].gp=b;return 0;}
static int nethere(int u,int gp){for(int i=0;i<nf;i++)if(F_[i].udp==u&&F_[i].gp==gp)return F_[i].here;return 0;} // the port here that leads to a port of the unit
static int netfwd(const char*s){int a,b,u=!strncmp(s,"udp:",4);const char*q=s+(!strncmp(s,"tcp:",4)||u?4:0); // a:b one port, a-b the same range on both sides, *a-b the range on any free ports here
  if(*q=='*'){if(sscanf(q,"*%d-%d",&a,&b)!=2)return -1;for(;a<=b;a++)if(fwd1(u,0,a))return -1;return 0;}
  if(sscanf(q,"%d:%d",&a,&b)==2)return fwd1(u,a,b); if(sscanf(q,"%d-%d",&a,&b)!=2)return -1; for(;a<=b;a++)if(fwd1(u,a,a))return -1; return 0;}
static void netstart(void){pthread_t t;neton=1;ntrace=!!getenv("NETTRACE");pthread_create(&t,0,netrun,0);pthread_detach(t);}

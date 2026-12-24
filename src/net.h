// The network: the unit's own pppd on the first serial port, and this small gateway at the other end of the wire.
// The unit is 10.0.2.15, the Mac 10.0.2.2. It reaches the Mac's own ports (127.0.0.1) and nothing else; -f tcp:<mac port>:<unit port>
// (or udp:) opens a port of the unit on the Mac's 127.0.0.1. Runs in its own thread; two rings carry the bytes of the wire.
#include <poll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#define RN 65536
typedef struct{uint8_t b[RN];volatile uint32_t h,t;}ring; static ring n_tx,n_rx; // from the unit, to the unit
static int neton; static uint32_t rfree(ring*r){return RN-1-(__atomic_load_n(&r->t,__ATOMIC_ACQUIRE)-__atomic_load_n(&r->h,__ATOMIC_ACQUIRE));}
static int rput(ring*r,uint8_t c){uint32_t t=r->t;if(t-__atomic_load_n(&r->h,__ATOMIC_ACQUIRE)>=RN-1)return 0;r->b[t%RN]=c;__atomic_store_n(&r->t,t+1,__ATOMIC_RELEASE);return 1;}
static int rget(ring*r){uint32_t h=r->h;if(h==__atomic_load_n(&r->t,__ATOMIC_ACQUIRE))return -1;int c=r->b[h%RN];__atomic_store_n(&r->h,h+1,__ATOMIC_RELEASE);return c;}
#define GW 0x0a000202u
#define ME 0x0a00020fu
static uint16_t g16(const uint8_t*p){return p[0]<<8|p[1];} static uint32_t g32(const uint8_t*p){return (uint32_t)p[0]<<24|p[1]<<16|p[2]<<8|p[3];}
static void p16(uint8_t*p,uint32_t v){p[0]=v>>8;p[1]=v;} static void p32(uint8_t*p,uint32_t v){p16(p,v>>16);p16(p+2,v);}
static uint16_t fcs(uint16_t f,uint8_t c){f^=c;for(int i=0;i<8;i++)f=f&1?f>>1^0x8408:f>>1;return f;}
static int ntrace; static void show(const char*w,const uint8_t*b,int n);
static void frame(int proto,const uint8_t*d,int n){ show("mac",d,n); // the caller made sure there is room (2*n+20)
  uint8_t h[4]={0xff,3,proto>>8,proto};uint16_t f=0xffff;rput(&n_rx,0x7e);
  #define OUT(c) do{uint8_t x=(c);if(x<0x20||x==0x7d||x==0x7e){rput(&n_rx,0x7d);x^=0x20;}rput(&n_rx,x);}while(0)
  for(int i=0;i<4;i++){f=fcs(f,h[i]);OUT(h[i]);} for(int i=0;i<n;i++){f=fcs(f,d[i]);OUT(d[i]);} f=~f;OUT(f&255);OUT(f>>8);rput(&n_rx,0x7e);}
static uint32_t csum(const uint8_t*p,int n,uint32_t s){for(;n>1;n-=2,p+=2)s+=g16(p);if(n)s+=p[0]<<8;while(s>>16)s=(s&0xffff)+(s>>16);return s;}
static int ipup; static uint16_t ipid;
static void ipout(int pr,uint8_t*b,int n){ // b has 20 bytes free in front of the n bytes of payload
  memset(b,0,20);b[0]=0x45;p16(b+2,n+20);p16(b+4,++ipid);b[8]=64;b[9]=pr;p32(b+12,GW);p32(b+16,ME);p16(b+10,~csum(b,20,0));frame(0x21,b,n+20);}
static uint32_t pseudo(int pr,int n){uint8_t p[12];p32(p,GW);p32(p+4,ME);p[8]=0;p[9]=pr;p16(p+10,n);return csum(p,12,0);}
// TCP: the wire loses nothing, so this only resends after a long silence. out = bytes for the unit not yet acknowledged
#define MSS 1000
#define OBUF 32768
typedef struct{int fd,st;uint16_t gp,pp;uint32_t una,nxt,rcv;uint32_t wnd;int on,sent,eof,fin,gfin;double at;uint8_t o[OBUF];uint8_t*in;int inn;}tcb; // st 0 free, 1 connecting, 2 open
static tcb C_[64]; static struct{int fd,udp,gp;struct sockaddr_in last;int lp;}F_[300]; static int nf; static uint16_t eph=40000;
static struct{int fd;uint16_t gp,pp;}Us[32];
static void tcpout(tcb*c,int fl,const uint8_t*d,int n,uint32_t seq){uint8_t b[20+24+MSS];uint8_t*t=b+20;int h=fl&2?24:20;memset(t,0,h);p16(t,c->pp);p16(t+2,c->gp);p32(t+4,seq);if(fl&16)p32(t+8,c->rcv);
  t[12]=h/4<<4;t[13]=fl;int w=RN-1-c->inn;if(w>60000)w=60000;p16(t+14,w);if(fl&2){t[20]=2;t[21]=4;p16(t+22,MSS);} if(n)memcpy(t+h,d,n);p16(t+16,~csum(t,h+n,pseudo(6,h+n)));ipout(6,b,h+n);}
static void drop(tcb*c,int rst){if(rst)tcpout(c,20,0,0,c->nxt);if(c->fd>=0)close(c->fd);free(c->in);c->in=0;c->st=0;}
static tcb*fresh(int fd,int gp,int pp){for(int i=0;i<64;i++)if(!C_[i].st){tcb*c=&C_[i];uint8_t*in=malloc(RN);memset(c,0,sizeof*c);c->in=in;c->fd=fd;c->gp=gp;c->pp=pp;c->nxt=c->una=1000u*(eph+1);fcntl(fd,F_SETFL,O_NONBLOCK);int y=1;setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&y,sizeof y);c->at=now();return c;}return 0;}
static struct sockaddr_in lo(int port){struct sockaddr_in a;memset(&a,0,sizeof a);a.sin_family=AF_INET;a.sin_port=htons(port);a.sin_addr.s_addr=htonl(0x7f000001);return a;}
static void push(tcb*c){ // send what fits in the unit's window
  while(c->st==2&&c->sent<c->on&&(uint32_t)c->sent<c->wnd&&rfree(&n_rx)>8192){int n=c->on-c->sent;if(n>MSS)n=MSS;if((uint32_t)(c->sent+n)>c->wnd)n=c->wnd-c->sent;tcpout(c,24,c->o+c->sent,n,c->una+c->sent);c->sent+=n;c->nxt=c->una+c->sent;c->at=now();}
  if(c->st==2&&c->eof&&!c->fin&&c->sent==c->on){tcpout(c,17,0,0,c->nxt);c->nxt++;c->fin=1;c->at=now();} }
static void drain(tcb*c){while(c->inn){ssize_t k=write(c->fd,c->in,c->inn);if(k<=0){if(k<0&&errno!=EAGAIN){drop(c,1);}return;}memmove(c->in,c->in+k,c->inn-k);c->inn-=k;} if(c->gfin==1){shutdown(c->fd,SHUT_WR);c->gfin=2;}}
static void tcpin(uint8_t*t,int n){ if(n<20)return;int h=t[12]>>2,fl=t[13];if(h<20||h>n)return;uint16_t gp=g16(t),pp=g16(t+2);uint32_t seq=g32(t+4),ack=g32(t+8);n-=h;t+=h;uint32_t wnd=g16(t-h+14);
  tcb*c=0;for(int i=0;i<64;i++)if(C_[i].st&&C_[i].gp==gp&&C_[i].pp==pp)c=&C_[i];
  if(!c){ if(fl&4)return; if((fl&18)==2){int s=socket(AF_INET,SOCK_STREAM,0);struct sockaddr_in a=lo(pp);if(connect(s,(void*)&a,sizeof a)==0&&(c=fresh(s,gp,pp))){c->rcv=seq+1;c->wnd=wnd;tcpout(c,18,0,0,c->nxt);c->nxt++;c->st=1;return;}close(s);}
    tcb x;x.gp=gp;x.pp=pp;x.rcv=seq+n+!!(fl&3);x.inn=0;x.nxt=ack;tcpout(&x,20,0,0,x.nxt);return; }
  if(fl&4){drop(c,0);return;} c->at=now();
  if(c->st==1){ if((fl&18)==18&&ack==c->nxt){c->rcv=seq+1;c->una=ack;c->wnd=wnd;c->st=2;tcpout(c,16,0,0,c->nxt);push(c);return;} if((fl&18)==16&&ack==c->nxt){c->una=ack;c->st=2;}else return; }
  if(fl&16){uint32_t k=ack-c->una;if(k&&k<=c->nxt-c->una){uint32_t d=k>(uint32_t)c->on?(uint32_t)c->on:k;memmove(c->o,c->o+d,c->on-d);c->on-=d;c->sent-=d;if(c->sent<0)c->sent=0;c->una=ack;} c->wnd=wnd;}
  int got=n||(fl&1); if(got&&seq==c->rcv&&!c->gfin){int r=RN-1-c->inn;int k=n<r?n:r;memcpy(c->in+c->inn,t,k);c->inn+=k;c->rcv+=k;if((fl&1)&&k==n){c->rcv++;c->gfin=1;}drain(c);if(!c->st)return;}
  if(got)tcpout(c,16,0,0,c->nxt); push(c); if(c->gfin&&c->fin&&c->una==c->nxt)drop(c,0); }
static void udpout(int gp,int pp,uint8_t*b,int n){uint8_t*u=b+20;p16(u,pp);p16(u+2,gp);p16(u+4,n+8);p16(u+6,0);uint16_t s=~csum(u,n+8,pseudo(17,n+8));p16(u+6,s?s:0xffff);ipout(17,b,n+8);}
static void udpin(uint8_t*u,int n){ if(n<8)return;uint16_t gp=g16(u),pp=g16(u+2);
  for(int i=0;i<nf;i++)if(F_[i].udp&&F_[i].gp==gp&&F_[i].lp==pp){sendto(F_[i].fd,u+8,n-8,0,(void*)&F_[i].last,sizeof F_[i].last);return;}
  int k=-1;for(int i=0;i<32;i++){if(Us[i].fd>0&&Us[i].gp==gp&&Us[i].pp==pp){k=i;break;}if(!Us[i].fd&&k<0)k=i;} if(k<0)return;
  if(!Us[k].fd){int s=socket(AF_INET,SOCK_DGRAM,0);struct sockaddr_in a=lo(0);bind(s,(void*)&a,sizeof a);a=lo(pp);connect(s,(void*)&a,sizeof a);fcntl(s,F_SETFL,O_NONBLOCK);Us[k].fd=s;Us[k].gp=gp;Us[k].pp=pp;} send(Us[k].fd,u+8,n-8,0);}
static void ipin(uint8_t*b,int n){ if(n<20||b[0]>>4!=4)return;int h=(b[0]&15)*4,l=g16(b+2);if(l>n||h>l)return;if(g32(b+16)!=GW||(g16(b+6)&0x3fff))return;uint8_t*p=b+h;l-=h;
  if(b[9]==1&&l>=8&&p[0]==8){uint8_t r[1520];if(l>1500)return;memcpy(r+20,p,l);r[20]=0;p16(r+22,0);p16(r+22,~csum(r+20,l,0));ipout(1,r,l);} else if(b[9]==6)tcpin(p,l); else if(b[9]==17)udpin(p,l); }
// PPP: accept what pppd asks for when it is understood, refuse the rest, ask for nothing special
static void ctl(int proto,int code,int id,const uint8_t*d,int n){uint8_t b[1600];b[0]=code;b[1]=id;p16(b+2,n+4);memcpy(b+4,d,n);frame(proto,b,n+4);}
static void ncp(int proto,uint8_t*p,int n){ if(n<4||g16(p+2)<4||g16(p+2)>n)return;int code=p[0],id=p[1],l=g16(p+2)-4;uint8_t*o=p+4;
  if(code==1){uint8_t bad[256],nak[8];int nb=0,nn=0;for(int i=0;i+1<l&&o[i+1]>=2&&i+o[i+1]<=l;i+=o[i+1]){int t=o[i],z=o[i+1];
      if(proto==0xc021?(t==1||t==2||t==5):(t==3&&z==6)){if(proto==0x8021&&g32(o+i+2)!=ME){nak[0]=3;nak[1]=6;p32(nak+2,ME);nn=6;}}else if(nb+z<256){memcpy(bad+nb,o+i,z);nb+=z;}}
    if(nb)ctl(proto,4,id,bad,nb);else if(nn)ctl(proto,3,id,nak,nn);else{ctl(proto,2,id,o,l);if(proto==0x8021)ipup|=1;else ipup=0;
    uint8_t a[6]={3,6};p32(a+2,GW);if(proto==0xc021)ctl(proto,1,1,a,0);else if(!(ipup&2))ctl(proto,1,1,a,6);}}
  else if(code==2&&proto==0x8021){ipup|=2;if(ipup==3)fprintf(stderr,"[network up: unit 10.0.2.15, Mac 10.0.2.2]\n");} else if(code==5){ctl(proto,6,id,o,l);ipup=0;} else if(code==9&&proto==0xc021){p32(o,0);ctl(proto,10,id,o,l);} }
static void show(const char*w,const uint8_t*b,int n){if(!ntrace)return;fprintf(stderr,"[%s %d:",w,n);for(int i=0;i<n&&i<40;i++)fprintf(stderr," %02x",b[i]);fprintf(stderr,"]\n");}
static void pkt(uint8_t*b,int n){ show("unit",b,n); if(n>=2&&b[0]==0xff&&b[1]==3){b+=2;n-=2;} if(n<2)return;int pr;if(b[0]&1){pr=b[0];b++;n--;}else{pr=g16(b);b+=2;n-=2;}
  if(pr==0x21)ipin(b,n);else if(pr==0xc021||pr==0x8021)ncp(pr,b,n);else{uint8_t r[1600];if(n>1500)return;p16(r,pr);memcpy(r+2,b,n);static int id;ctl(0xc021,8,++id,r,n+2);} }
static void*netrun(void*x){ static uint8_t b[4096];int n=0,esc=0; signal(SIGPIPE,SIG_IGN);
  for(;;){ int c; while(rfree(&n_rx)>16384&&(c=rget(&n_tx))>=0){ if(c==0x7e){if(n>=4){uint16_t f=0xffff;for(int i=0;i<n;i++)f=fcs(f,b[i]);if(f==0xf0b8)pkt(b,n-2);else show("bad",b,n);}n=0;esc=0;}else if(c==0x7d)esc=1;else if(n<(int)sizeof b){b[n++]=esc?c^0x20:c;esc=0;}else n=0; }
    struct pollfd p[420];int np=0,w[420],nw=0; if(ipup==3)for(int i=0;i<nf;i++){p[np]=(struct pollfd){F_[i].fd,POLLIN,0};w[np++]=i;} nw=np;
    for(int i=0;i<64;i++){tcb*k=&C_[i];if(!k->st)continue;if(now()-k->at>2&&k->st==2&&k->sent){k->sent=0;k->nxt=k->una;k->at=now();if(k->fin)k->fin=0;push(k);} if(k->st==1&&now()-k->at>15){drop(k,0);continue;}
      int ev=(k->st==2&&!k->eof&&k->on<OBUF?POLLIN:0)|(k->inn?POLLOUT:0);if(ev){p[np]=(struct pollfd){k->fd,ev,0};w[np++]=i;}}
    int uw=np;for(int i=0;i<32&&np<420;i++)if(Us[i].fd>0){p[np]=(struct pollfd){Us[i].fd,POLLIN,0};w[np++]=i;}
    poll(p,np,1); if(rfree(&n_rx)<16384)continue;
    for(int q=0;q<np;q++){if(!p[q].revents)continue;int i=w[q];uint8_t u[2100];
      if(q<nw){ if(F_[i].udp){socklen_t sl=sizeof F_[i].last;ssize_t k=recvfrom(F_[i].fd,u+28,1472,0,(void*)&F_[i].last,&sl);if(k>=0){F_[i].lp=ntohs(F_[i].last.sin_port);udpout(F_[i].gp,F_[i].lp,u,k);}}
        else{int s=accept(F_[i].fd,0,0);tcb*k;if(s>=0){if(++eph<40000)eph=40000;k=fresh(s,F_[i].gp,eph);if(!k){close(s);continue;}k->st=1;tcpout(k,2,0,0,k->nxt);k->nxt++;}} }
      else if(q<uw){tcb*k=&C_[i];if(!k->st)continue;if(p[q].revents&POLLOUT)drain(k);if(k->st&&(p[q].revents&(POLLIN|POLLHUP|POLLERR))&&!k->eof&&k->on<OBUF){ssize_t r=read(k->fd,k->o+k->on,OBUF-k->on);if(r>0)k->on+=r;else if(r==0||errno!=EAGAIN)k->eof=1;push(k);}}
      else{ssize_t k=recv(Us[i].fd,u+28,1472,0);if(k>=0)udpout(Us[i].gp,Us[i].pp,u,k);else if(errno!=EAGAIN){close(Us[i].fd);Us[i].fd=0;}} }
    for(int i=0;i<64;i++)if(C_[i].st==2)push(&C_[i]); } return 0; }
static int fwd1(int u,int a,int b){int f=socket(AF_INET,u?SOCK_DGRAM:SOCK_STREAM,0),y=1;setsockopt(f,SOL_SOCKET,SO_REUSEADDR,&y,sizeof y);struct sockaddr_in l=lo(a);
  if(nf==300||f<0||bind(f,(void*)&l,sizeof l)||(!u&&listen(f,16))){fprintf(stderr,"port %d: %s\n",a,strerror(errno));return -1;}F_[nf].fd=f;F_[nf].udp=u;F_[nf++].gp=b;return 0;}
static int netfwd(const char*s){int a,b,u=!strncmp(s,"udp:",4);const char*q=s+(!strncmp(s,"tcp:",4)||u?4:0); // a:b one port, a-b the same range on both sides
  if(sscanf(q,"%d:%d",&a,&b)==2)return fwd1(u,a,b); if(sscanf(q,"%d-%d",&a,&b)!=2)return -1; for(;a<=b;a++)if(fwd1(u,a,a))return -1; return 0;}
static void netstart(void){pthread_t t;neton=1;ntrace=!!getenv("NETTRACE");pthread_create(&t,0,netrun,0);pthread_detach(t);}

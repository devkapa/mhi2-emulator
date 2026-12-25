// mmxemu: enough of a Tegra 3 around Unicorn's Cortex-A9 to boot the head unit's own QNX 6.5 image (one core).
// Own code. Devices: GIC, A9 private and global timer, Tegra timers and microsecond counter, 16550-type UARTs, eMMC (emmc.h),
// network over a serial port (net.h),
// NOR flash (nor.h), picture and sound out (av.h); every other register just remembers what was written. Needs no firmware to build and contains none.
// With -DAPP this is the engine inside app.c: the console, the commands and the tape stay in memory.
#include "os.h"
#include <unicorn/unicorn.h>
#ifndef APP
static void fatal(int n){exit(n);} static void conout(int c){putchar(c);fflush(stdout);}
static int conin(void){
#ifdef _WIN32
  return -1;
#else
  uint8_t c; return read(0,&c,1)==1?c:-1;
#endif
}
#endif
#define RAMB 0x80000000u
static uc_engine *uc; static uint8_t *ram; static uint32_t ramsz=0x7ff00000;
static int trace, maxsec=20; static uint64_t blocks; static int stopreq;
static double pctr; static double t0; 
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
#define CK(x) do{uc_err e=(x);if(e){fprintf(stderr,"%s: %s\n",#x,uc_strerror(e));fatal(2);}}while(0)
static uint32_t rr(int r){uint32_t v=0;uc_reg_read(uc,r,&v);return v;} static void rw(int r,uint32_t v){uc_reg_write(uc,r,&v);}
static uint32_t cp15(int crn,int o1,int crm,int o2){uc_arm_cp_reg r={15,0,0,crn,crm,o1,o2,0};uc_reg_read(uc,UC_ARM_REG_CP_REG,&r);return (uint32_t)r.val;}
static void cp15w(int crn,int o1,int crm,int o2,uint32_t v){uc_arm_cp_reg r={15,0,0,crn,crm,o1,o2,v};uc_reg_write(uc,UC_ARM_REG_CP_REG,&r);}
#include "av.h"
#ifndef APP
static void avmic(uint8_t*d,uint32_t rate,uint32_t ch,uint32_t n){static double ph;int16_t*o=(int16_t*)d;for(uint32_t i=0;i+1<n/2/ch*ch+1&&i<n/2;i+=ch){int16_t x=(int16_t)(8000*__builtin_sin(ph));ph+=6.283185*440/rate;for(uint32_t c=0;c<ch;c++)o[i+c]=x;}}
#endif
// ---- GIC
static uint32_t raw[8],gen[8],soft[8],act[8]; static uint8_t prio[256]; static uint32_t gdc,gcc,pmr; static int run[32],nrun; static unsigned ack122;
static void line(int n,int on){ if(on) raw[n>>5]|=1u<<(n&31); else raw[n>>5]&=~(1u<<(n&31)); }
static int pend(void){ if(!(gdc&1)||!(gcc&3))return -1; int best=-1,bp=pmr; if(nrun&&prio[run[nrun-1]]<bp)bp=prio[run[nrun-1]];
  for(int i=0;i<8;i++){uint32_t p=(raw[i]|soft[i])&gen[i]&~act[i]; while(p){int n=i*32+__builtin_ctz(p);p&=p-1; if(prio[n]<bp){bp=prio[n];best=n;}}} return best; }
static uint32_t gicrd(uint32_t a){ uint32_t o=a-0x50040000;
  if(o==0x100)return gcc; if(o==0x104)return pmr; if(o==0x10c){int p=pend();if(p<0)return 1023;if(p==122)ack122++;act[p>>5]|=1u<<(p&31);soft[p>>5]&=~(1u<<(p&31));if(nrun<32)run[nrun++]=p;return p;} if(o==0x118){int p=pend();return p<0?1023:p;} if(o==0x114)return nrun?prio[run[nrun-1]]:0xff;
  o-=0x1000; if(o==0)return gdc; if(o==4)return 0x24; int i=(o&0x7f)>>2; if(i<8){ if(o>=0x100&&o<0x200)return gen[i]; if(o>=0x200&&o<0x300)return raw[i]|soft[i]; if(o>=0x300&&o<0x380)return act[i]; }
  if(o>=0x400&&o<0x500){uint32_t v;memcpy(&v,prio+(o&0xfc),4);return v>>((o&3)*8);} if(o>=0x800&&o<0x820)return 0x01010101; return 0; }
static void gicwr(uint32_t a,uint32_t v,unsigned sz){ uint32_t o=a-0x50040000;
  if(o==0x100){gcc=v;return;} if(o==0x104){pmr=v;return;} if(o==0x110){int n=v&0x3ff;if(n<256){act[n>>5]&=~(1u<<(n&31));for(int k=nrun-1;k>=0;k--)if(run[k]==n){memmove(run+k,run+k+1,(nrun-k-1)*sizeof*run);nrun--;break;}}return;}
  if(o<0x1000)return; o-=0x1000; if(o==0){gdc=v;return;} int i=(o&0x7f)>>2;
  if(o>=0x100&&o<0x180&&i<8)gen[i]|=v; else if(o>=0x180&&o<0x200&&i<8)gen[i]&=~v; else if(o>=0x200&&o<0x280&&i<8)soft[i]|=v; else if(o>=0x280&&o<0x300&&i<8)soft[i]&=~v;
  else if(o>=0x400&&o<0x500)memcpy(prio+(o&0xff),&v,sz>4?4:sz); else if(o==0xf00){int f=v>>24&3;if(f==2||(f==0&&(v>>16&1)))soft[0]|=1u<<(v&15);} }
// ---- timers: Tegra timers count microseconds; the private timer runs at PERIPH Hz
#define PERIPH 500e6
typedef struct{uint32_t base;int irq;uint32_t ptv;double start;int raw;}ttmr; static ttmr T[]={{0x60005000,32},{0x60005008,33},{0x60005050,73},{0x60005058,74}};
static void tupd(ttmr*t){ if(t->ptv>>31){double n=(now()-t->start)*1e6,per=(t->ptv&0x1fffffff)+1.0; if(n>=per){t->raw=1; if(t->ptv>>30&1){uint64_t k=(uint64_t)(n/per);t->start+=k*per*1e-6;}else t->ptv&=0x7fffffff;}} line(t->irq,t->raw); }
static uint32_t ptl,ptc,pts,ptat; static double ptst;
static uint32_t ptcnt(void){ if(!(ptc&1))return ptat; double n=(now()-ptst)*PERIPH/((ptc>>8&255)+1); if(n<=ptat)return ptat-(uint32_t)n; pts=1; n-=ptat; if(ptc&2){ptat=ptl;double per=ptl+1.0;n-=(uint64_t)(n/per)*per;ptst=now()-n*((ptc>>8&255)+1)/PERIPH;return ptl-(uint32_t)n;} ptat=0;ptst=now();return 0; }
static void ptupd(void){ ptcnt(); line(29,pts&&(ptc&4)); }
static double gst; static uint64_t gat,gcmp; static uint32_t gct,gsts,ginc; // global timer with comparator: the kernel's clock tick
static unsigned long long lostt; static unsigned nflush; // ticks behind the real time are caught up one by one; only a long gap (the computer slept) is dropped
static uint64_t gcnt(void){ return gct&1?gat+(uint64_t)((now()-gst)*PERIPH):gat; }
static void gset(uint64_t v){ gat=v; gst=now(); }
static void gupd(void){ uint64_t c=gcnt(); if((gct&3)==3&&c>=gcmp){ gsts=1; if((gct&8)&&ginc){uint64_t k=(c-gcmp)/ginc; if(k>2000){lostt+=k;gcmp+=k*ginc;} gcmp+=ginc;} } line(27,gsts&&(gct&4)); }
static void timers(void){ gupd();  for(int i=0;i<4;i++)tupd(&T[i]); ptupd(); }
// ---- UARTs
typedef struct{uint32_t base;int irq;uint8_t ier,lcr,mcr,scr;int thri;uint8_t q[256];int h,t;}uart;
#define NU 5
#define CON 3
static const char*endw; static double endat; // -e <text>: stop soon after the console has printed it
static uart U[]={{0x70006000,68},{0x70006040,69},{0x70006200,78},{0x70006300,122},{0x70006400,123}};
static uart*uat(uint32_t a){for(int i=0;i<NU;i++)if(a>=U[i].base&&a<U[i].base+0x40)return&U[i];return 0;}
static void uupd(uart*u){ line(u->irq,((u->ier&1)&&u->h!=u->t)||((u->ier&2)&&u->thri)); }
#include "net.h"
#ifdef UC_HAS_BUDGET
#define STOPNOW if(tbflush)uc_emu_stop(uc); // takes effect at the next block; plain Unicorn would run the access twice, its block hook looks at tbflush
#else
#define STOPNOW
#endif
#include "emmc.h"
#include "nor.h"
// ---- everything else: a register file that remembers writes
typedef struct{uint32_t a,v,n;}ent; static ent *H; static uint32_t HN=1u<<18; static uint8_t *seen;
static ent*reg(uint32_t a){uint32_t i=(a*2654435761u)>>14; for(;;i=(i+1)&(HN-1)){ if(!H[i].a||H[i].a==a){H[i].a=a;return&H[i];} }}
static uint64_t mrd(uc_engine*u_,uint64_t off,unsigned sz,void*ud){ uint32_t a=(uint32_t)(uintptr_t)ud+(uint32_t)off; uart*u; uint32_t v;
  if(a>=0x50040100&&a<0x50040200)return gicrd(a); if(a>=0x50041000&&a<0x50042000)return gicrd(a);
  if(a==0x50040004)return 0; // SCU: one core
  if(a>=0x50040200&&a<0x50040220){uint64_t g=gcnt(); switch(a&0x1f){case 0:return (uint32_t)g;case 4:return g>>32;case 8:return gct;case 0xc:gupd();return gsts;case 0x10:return (uint32_t)gcmp;case 0x14:return gcmp>>32;case 0x18:return ginc;}return 0;}
  if(a==0x50040600)return ptl; if(a==0x50040604)return ptcnt(); if(a==0x50040608)return ptc; if(a==0x5004060c){ptcnt();return pts;}
  if(a==0x60005010)return (uint32_t)((now()-t0)*1e6);
  for(int i=0;i<4;i++){if(a==T[i].base)return T[i].ptv; if(a==T[i].base+4){tupd(&T[i]);double n=(now()-T[i].start)*1e6;uint32_t p=T[i].ptv&0x1fffffff;return (T[i].raw?1u<<30:0)|((T[i].ptv>>31)&&n<p?p-(uint32_t)n:0);}}
  if((u=uat(a))){switch(a-u->base){case 0:if(u->lcr&0x80)return 0;if(u->h!=u->t){uint8_t c=u->q[u->h++&255];u->h&=255;uupd(u);return c;}return 0;case 4:return u->lcr&0x80?0:u->ier;
     case 8:if((u->ier&1)&&u->h!=u->t)return 0xc4;if((u->ier&2)&&u->thri){u->thri=0;uupd(u);return 0xc2;}return 0xc1;case 0xc:return u->lcr;case 0x10:return u->mcr;case 0x14:return 0x60|(u->h!=u->t);case 0x18:return 0xb0;case 0x1c:return u->scr;}return 0;}
  if(nor&&a>=NORB&&a<NORB+NORSZ)return norrd(a-NORB,sz);
  if(dsk&&a>=SDB&&a<SDB+0x200)return sdrd(a-SDB,sz);
  v=reg(a)->v;
  if(a>=0x60006000&&a<0x60007000){uint32_t o=a&0xfff; if(o==0x5c)v=0x5b4; /* 12 MHz crystal count */ else if(o>=0x80&&o<0x100&&!(o&3)&&(v>>30&1))v|=1u<<27; }
  if(a==0x50043730||a==0x5004377c||a==0x500437bc||a==0x500437fc)v=0; // L2 maintenance done
  if(a==0x50043000)v=0x410000c8;
  if(trace){ent*e=reg(a);if(e->n<3){e->n++;fprintf(stderr,"[rd %08x=%x pc %08x]\n",a,v,rr(UC_ARM_REG_PC));}}
  return v; }
static void mwr(uc_engine*u_,uint64_t off,unsigned sz,uint64_t v64,void*ud){ uint32_t a=(uint32_t)(uintptr_t)ud+(uint32_t)off,v=(uint32_t)v64; uart*u;
  if((a>=0x50040100&&a<0x50040200)||(a>=0x50041000&&a<0x50042000)){gicwr(a,v,sz);return;}
  if(a>=0x50040200&&a<0x50040220){uint64_t g=gcnt(); switch(a&0x1f){case 0:gset((g&~0xffffffffull)|v);break;case 4:gset((g&0xffffffffull)|(uint64_t)v<<32);break;case 8:gset(g);gct=v;break;case 0xc:gsts&=~v;break;case 0x10:gcmp=(gcmp&~0xffffffffull)|v;break;case 0x14:gcmp=(gcmp&0xffffffffull)|(uint64_t)v<<32;break;case 0x18:ginc=v;break;} gupd(); return;}
  if(a==0x50040600){ptl=v;ptat=v;ptst=now();return;} if(a==0x50040604){ptat=v;ptst=now();return;} if(a==0x50040608){ptat=ptcnt();ptst=now();ptc=v;ptupd();return;} if(a==0x5004060c){pts&=~v;ptupd();return;}
  for(int i=0;i<4;i++){if(a==T[i].base){T[i].ptv=v;T[i].start=now();tupd(&T[i]);return;} if(a==T[i].base+4){if(v>>30&1)T[i].raw=0;tupd(&T[i]);return;}}
  if((u=uat(a))){switch(a-u->base){case 0:if(!(u->lcr&0x80)){if(u==&U[CON]){conout(v&255);if(endw){static int m;m=(v&255)==(uint8_t)endw[m]?m+1:(v&255)==(uint8_t)endw[0];if(!endw[m]){m=0;endat=now()+0.3;}}}u->thri=1;uupd(u);}break;case 4:if(!(u->lcr&0x80)){if((v&2)&&!(u->ier&2))u->thri=1;u->ier=v;uupd(u);}break;case 0xc:u->lcr=v;break;case 0x10:u->mcr=v;break;case 0x1c:u->scr=v;break;}return;}
  if(nor&&a>=NORB&&a<NORB+NORSZ){norwr(a-NORB,v,sz);return;}
  if(dsk&&a>=SDB&&a<SDB+0x200){sdwr(a-SDB,v,sz);return;}
  if(a==DOOR){doorwr(v);return;} if(a==NBELL+84){nbell();return;}
  ent*e=reg(a); if(trace&&e->n<3){e->n++;fprintf(stderr,"[wr %08x=%x pc %08x]\n",a,v,rr(UC_ARM_REG_PC));}
  e->v=v;
  if(a>=0x60006000&&a<0x60007000){uint32_t o=a&0xfff; // clock enable / reset set+clear pairs
    static const struct{uint16_t s,c,r;}P[]={{0x320,0x324,0x10},{0x328,0x32c,0x14},{0x330,0x334,0x18},{0x440,0x444,0x360},{0x448,0x44c,0x364},{0x300,0x304,4},{0x308,0x30c,8},{0x310,0x314,0xc},{0x430,0x434,0x358},{0x438,0x43c,0x35c}};
    for(int i=0;i<10;i++){if(o==P[i].s)reg(0x60006000+P[i].r)->v|=v; if(o==P[i].c)reg(0x60006000+P[i].r)->v&=~v;} } }
// ---- exceptions
static int exc=-1,probing; static uint32_t excn[16],fva,ffsr; static uc_context *cpuctx; static size_t foff;
static uint32_t*cpustate(void){ if(!cpuctx)CK(uc_context_alloc(uc,&cpuctx)); uc_context_save(uc,cpuctx); return (uint32_t*)cpuctx; }
static void scan(void){ uint32_t*p=cpustate(); size_t n=uc_context_size(uc)/4; for(size_t o=8;o+1<n;o++) if(p[o]==0x5abcde0c&&p[o+1]==0&&p[o-1]&&p[o-1]<0x10000){foff=o;break;} }
static void intr(uc_engine*u_,uint32_t n,void*ud){ if(n<16)excn[n]++; if(n==13)return; if(probing)scan(); else if(n==3||n==4){uint32_t*p=cpustate()+foff;ffsr=p[-1];fva=p[0];} exc=n; uc_emu_stop(uc); }
static void enter(uint32_t mode,uint32_t vec,uint32_t lr){ uint32_t old=rr(UC_ARM_REG_CPSR),sc=cp15(1,0,0,0);
  uint32_t n=(old&~0x0600fc3fu)|mode|0x80; if(vec!=4&&vec!=8)n|=0x100; if(sc&(1u<<25))n|=0x200; if(sc&(1u<<30))n|=0x20;
  rw(UC_ARM_REG_CPSR,n); rw(UC_ARM_REG_SPSR,old); rw(UC_ARM_REG_LR,lr); rw(UC_ARM_REG_PC,((sc>>13&1)?0xffff0000u:cp15(12,0,0,0))+vec); }
static void fault(uint32_t*va,uint32_t*fsr){ *fsr=ffsr; *va=fva; }
static void deliver(int e){ uint32_t pc=rr(UC_ARM_REG_PC),va,fs; int th=rr(UC_ARM_REG_CPSR)>>5&1;
  switch(e){case 1:enter(0x1b,4,pc+(th?2:4));break;case 2:enter(0x13,8,pc);break;
   case 3:fault(&va,&fs);if(trace>1)fprintf(stderr,"[pabt va %08x fsr %x pc %08x]\n",va,fs,pc);cp15w(5,0,0,1,fs&0xffff);cp15w(6,0,0,2,va);enter(0x17,0xc,pc+4);break;
   case 4:fault(&va,&fs);if(trace>1)fprintf(stderr,"[dabt va %08x fsr %x pc %08x]\n",va,fs,pc);cp15w(5,0,0,0,fs&0xffff);cp15w(6,0,0,0,va);enter(0x17,0x10,pc+8);break;
   case 5:enter(0x12,0x18,pc+4);break;default:fprintf(stderr,"\n[exception %d pc %08x]\n",e,pc);stopreq=1;}}
static int irqw; // an interrupt is waiting for the CPU to unmask
static void blk(uc_engine*u_,uint64_t a,uint32_t s,void*ud){ if(irqw&&!(rr(UC_ARM_REG_CPSR)&0x80)){uc_emu_stop(uc);return;} if((++blocks&0x3fff)==0||tbflush) uc_emu_stop(uc); }
#ifdef UC_HAS_BUDGET // our Unicorn (unicorn/README.md) counts the blocks itself: `left` goes down by one per block, `spent` is asked below zero
#define RUN 0x4000
static int16_t*left; static void spent(uc_engine*u_,void*ud){ if(!irqw||tbflush||(uint16_t)-*left>RUN||!(rr(UC_ARM_REG_CPSR)&0x80)) uc_emu_stop(uc); }
static int runfor(void){ return *left=irqw||tbflush?0:RUN; }
#endif
static bool badm(uc_engine*u_,uc_mem_type t,uint64_t a,int s,int64_t v,void*ud){ fprintf(stderr,"\n[no such address: type %d pa/va %llx pc %08x]\n",t,(unsigned long long)a,rr(UC_ARM_REG_PC)); stopreq=1; return false; }
static void findfault(void){ // Unicorn has no public way to read a fault's address: fault on purpose, find the record in a saved CPU state
  uint32_t code=0xe5901010; // ldr r1,[r0,#16]
  uint32_t l1=RAMB+0x100000; for(int i=0;i<4096;i++){uint32_t d=(i==0x800)?(RAMB|0xc02):0;memcpy(ram+0x100000+i*4,&d,4);} memcpy(ram,&code,4);
  cp15w(2,0,0,0,l1);cp15w(3,0,0,0,1);cp15w(1,0,0,0,cp15(1,0,0,0)|1); rw(UC_ARM_REG_R0,0x5abcddfc); rw(UC_ARM_REG_CPSR,0x1d3);
  probing=1; uc_emu_start(uc,RAMB,0xfffffff0,0,1); probing=0; if(!foff){fprintf(stderr,"no fault record found (exception %d)\n",exc);fatal(3);} exc=-1; }
static void openuc(void){ CK(uc_open(UC_ARCH_ARM,UC_MODE_ARM,&uc)); CK(uc_ctl_set_cpu_model(uc,UC_CPU_ARM_CORTEX_A9)); CK(uc_mem_map_ptr(uc,RAMB,ramsz,UC_PROT_ALL,ram));
  uint32_t b[]={0,0x20000000,0x40000000,0x60000000}; if(!ncard){ncard=anon(NCSZ);ncardinit();} CK(uc_mem_map_ptr(uc,NCARD,NCSZ,UC_PROT_READ|UC_PROT_WRITE,ncard)); for(int i=0;i<4;i++)CK(uc_mmio_map(uc,b[i],i==3?NCARD-b[3]:0x20000000,mrd,(void*)(uintptr_t)b[i],mwr,(void*)(uintptr_t)b[i]));
  uc_hook h; CK(uc_hook_add(uc,&h,UC_HOOK_INTR,intr,0,1,0)); 
#ifdef UC_HAS_BUDGET
  CK(uc_budget(uc,spent,0,&left)); *left=RUN;
#else
  CK(uc_hook_add(uc,&h,UC_HOOK_BLOCK,blk,0,1,0));
#endif
  CK(uc_hook_add(uc,&h,UC_HOOK_MEM_INVALID,badm,0,1,0)); }
// Data from the storage went past Unicorn into memory: forget the code translated from those pages, and only that (forgetting everything made
// the unit translate its programs again after every read). Unicorn wants virtual addresses: with the MMU off they are the physical ones.
static void newcode(void){ uint32_t sc=cp15(1,0,0,0); tbflush=0; nflush++; cp15w(1,0,0,0,sc&~1u);
  for(uint32_t p=npl;p<=nph;p++)if(newpg[p]){uint32_t e=p;while(e<=nph&&newpg[e])newpg[e++]=0;uc_ctl_remove_cache(uc,(uint64_t)RAMB+((uint64_t)p<<12),(uint64_t)RAMB+((uint64_t)e<<12));p=e;}
  cp15w(1,0,0,0,sc); }
static const char*unitf,*cardout;
static void keepall(void){ if(unitf&&dsk)unit_save(unitf,dsk,dsecs); if(cardout&&card)fprintf(stderr,"[card: %d files new or changed]\n",card_save(cardout)); }
static void onterm(int s){endat=1e-9;}
#ifdef APP
#define main emulate
static
#endif
int main(int c,char**v){
#ifndef APP
 signal(SIGTERM,onterm);
#endif
 const char*img=0,*ldarg=0,*disk=0;int dump=0; for(int i=1;i<c;i++){if(!strcmp(v[i],"-t"))trace++;else if(!strcmp(v[i],"-s"))maxsec=atoi(v[++i]);else if(!strcmp(v[i],"-m"))ramsz=strtoul(v[++i],0,0)<<20;else if(!strcmp(v[i],"-e"))endw=v[++i];else if(!strcmp(v[i],"-n0")){neton=1;}else if(!strcmp(v[i],"-f")){neton=1;if(netfwd(v[++i]))return 2;}else if(!strcmp(v[i],"-d")){disk=v[++i];}else if(!strcmp(v[i],"-c")){if(card_make(v[++i])){fprintf(stderr,"cannot make a card from %s\n",v[i]);return 2;}}else if(!strcmp(v[i],"-C"))cardout=v[++i];else if(!strcmp(v[i],"-w"))unitf=v[++i];else if(!strcmp(v[i],"-o")){tapef=v[++i];tape=anon((size_t)TAPEN*512);}else if(!strcmp(v[i],"-v")){avf=fopen(v[++i],"wb");if(!avf)return 2;}else if(!strcmp(v[i],"-T"))tape=anon((size_t)TAPEN*512);else if(!strcmp(v[i],"-b")){FILE*b=fopen(v[++i],"rb");if(!b)return 2;fseek(b,0,SEEK_END);long z=ftell(b);rewind(b);blobn=(z+511)/512+2048;blob=calloc(blobn,512);fread(blob,1,z,b);fclose(b);}else if(!strcmp(v[i],"-n")){char p[1024];snprintf(p,sizeof p,"%s",v[++i]);char*at=strrchr(p,'@');if(!at)return 2;*at=0;nor_load(p,strtoul(at+1,0,0));}else if(!strcmp(v[i],"-nl"))norlog=60;else if(!strcmp(v[i],"-p"))pctr=atof(v[++i]);else if(!strcmp(v[i],"-dl"))sdlog=200;else if(!strcmp(v[i],"-l"))ldarg=v[++i];else img=v[i];}
  if(disk&&emmc_open(disk)){perror(disk);return 2;} if(disk&&unitf&&unit_load(unitf,dsk,dsecs))fprintf(stderr,"[%s belongs to another firmware: ignored]\n",unitf);
  ram=anon(ramsz);if(!ram){fprintf(stderr,"not enough memory for the unit's %u MB\n",ramsz>>20);return 2;}H=calloc(HN,sizeof*H);newpg=calloc((ramsz>>12)+2,1);
#ifndef UC_HAS_BUDGET // ours enters the unit's fault handlers by itself
 openuc(); findfault(); uc_context_free(cpuctx); cpuctx=0; uc_close(uc); memset(ram,0,0x110000);
#endif
 openuc();
  FILE*f=fopen(img,"rb");if(!f)return 2;size_t n=fread(ram+0xa00800,1,ramsz-0xa00800,f);fclose(f);
  
  if(ldarg){ char p[1024]; snprintf(p,sizeof p,"%s",ldarg); char*at=strrchr(p,'@'); if(!at)return 2; *at=0; uint32_t pa=strtoul(at+1,0,0); f=fopen(p,"rb"); if(!f)return 2; n=fread(ram+(pa-RAMB),1,ramsz-(pa-RAMB),f); fclose(f); fprintf(stderr,"[%s: %zx bytes at %08x]\n",p,n,pa); }
  { // what the boot loader leaves behind: an ATAG list with the command line (board number, no serials)
    static const char cl[]="nvsku=699-61858-0002-200 lp=0 SkuVer=A ProdInfo=699-61858-0002-200 ProdVer=A is_e1888=0 emmc_skipinit=0 "; uint32_t w=2+(sizeof cl+3)/4,*p=(uint32_t*)(ram+0x100);
    p[0]=2;p[1]=0x54410001;p+=2;p[0]=w;p[1]=0x54410009;memcpy(p+2,cl,sizeof cl);p[w]=0;p[w+1]=0; }
  { static const uint32_t r[][2]={ // clocks as a boot loader leaves them: 12 MHz crystal, PLLP 408, PLLC 600, PLLM 800, PLLX 1000 MHz, CPU on PLLX
      {0x60006050,0x800003f1},{0x600060a0,0x4001980c},{0x60006080,0x4002580c},{0x60006090,0x4003200c},{0x600060e0,0x4003e80c},{0x600060a4,0x0c035303},{0x600060a8,0x06030603},{0x60006084,0x2},{0x60006094,0x103},
      {0x60006020,0x20008888},{0x60006028,0x20004444},{0x60006030,0x10}}; for(unsigned i=0;i<sizeof r/8;i++)reg(r[i][0])->v=r[i][1]; }
  cp15w(1,0,1,2,0x00000c00); /* NSACR: floating point allowed */ cp15w(15,4,0,0,0x50040000); fprintf(stderr,"[CBAR %08x]\n",cp15(15,4,0,0));
  if(neton)netstart();
#if !defined APP && !defined _WIN32
  fcntl(0,F_SETFL,O_NONBLOCK);
#endif
  t0=now(); uint32_t pc=0x80a00800; long idle=0; rw(UC_ARM_REG_PC,pc);
  while(!stopreq&&now()-t0<maxsec&&!(endat&&now()>endat)){ pc=rr(UC_ARM_REG_PC); uint32_t cps=rr(UC_ARM_REG_CPSR); uint64_t b0=blocks; exc=-1;
#ifdef UC_HAS_BUDGET
    int n0=runfor();
#endif
    uc_err e=uc_emu_start(uc,pc|(cps>>5&1),0xfffffff0,0,0);
#ifdef UC_HAS_BUDGET
    blocks+=(uint16_t)(n0-*left);
#endif
    if(exc>=0)deliver(exc); else if(e==UC_ERR_INSN_INVALID){excn[1]++;if(trace>1)fprintf(stderr,"[undef pc %08x]\n",rr(UC_ARM_REG_PC));deliver(1);} else if(e){fprintf(stderr,"\n[stopped: %s pc %08x]\n",uc_strerror(e),rr(UC_ARM_REG_PC));break;}
    if(tbflush)newcode();
    timers(); {uart*u=&U[CON];static double lt;if((u->ier&2)&&!u->thri&&now()-lt>0.002){lt=now();u->thri=1;uupd(u);}} if(pctr&&now()-t0>pctr){static int k;if(k++<40)fprintf(stderr,"[pc %08x cpsr %08x lr %08x exc %d pend %d nrun %d top %d]\n",rr(UC_ARM_REG_PC),rr(UC_ARM_REG_CPSR),rr(UC_ARM_REG_LR),exc,pend(),nrun,nrun?run[nrun-1]:-1);}
    int ch; static double lin; double tn=now(); if(tn-lin>0.001&&((U[CON].t+1)&255)!=U[CON].h){lin=tn;if((ch=conin())>=0){U[CON].q[U[CON].t]=ch=='\n'?'\r':ch;U[CON].t=(U[CON].t+1)&255;uupd(&U[CON]);lin=0;}}
    if(neton&&ncardin())soft[NIRQ>>5]|=1u<<(NIRQ&31);
    irqw=pend()>=0; if(irqw&&!(rr(UC_ARM_REG_CPSR)&0x80)){deliver(5);irqw=0;}
    else if(!irqw&&exc<0&&blocks-b0<8){idle++;nap(100);} }
  fprintf(stderr,"\n[%.1f s, %llu blocks, idle %ld, pc %08x cpsr %08x lr %08x; undef %u svc %u pabt %u dabt %u smc %u; pend %d]\n",now()-t0,(unsigned long long)blocks,idle,rr(UC_ARM_REG_PC),rr(UC_ARM_REG_CPSR),rr(UC_ARM_REG_LR),excn[1],excn[2],excn[3],excn[4],excn[13],pend());
  fprintf(stderr,"[gic pmr %x prio122 %x prio27 %x prio63 %x gdc %x gcc %x nrun %d raw %08x %08x %08x %08x gen %08x %08x %08x %08x act %08x %08x %08x %08x acks122 %u]\n",pmr,prio[122],prio[27],prio[63],gdc,gcc,nrun,raw[0],raw[1],raw[2],raw[3],gen[0],gen[1],gen[2],gen[3],act[0],act[1],act[2],act[3],ack122);
  fprintf(stderr,"[lost ticks %llu, storage reads into new pages %u]\n",lostt,nflush);
  fprintf(stderr,"[console ier %x lcr %x mcr %x thri %d raw %d enabled %d active %d]\n",U[CON].ier,U[CON].lcr,U[CON].mcr,U[CON].thri,raw[3]>>26&1,gen[3]>>26&1,act[3]>>26&1);
  if(getenv("DUMP")&&(f=fopen(getenv("DUMP"),"wb")))fwrite(ram,1,ramsz,f); tape_save(); keepall(); return 0; }
#undef main


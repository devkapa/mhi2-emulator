// ---- NOR flash at 0x48000000: 64 MB, 16 bit, AMD command set (S29GL512 style). Changes stay in memory.
#define NORB 0x48000000u
#define NORSZ 0x4000000u
#define NORSEC 0x20000u
static uint8_t*nor; static int nst,nmode,nleft; static uint32_t nbuf; static int norlog=0;
static void nor_load(const char*f,uint32_t off){ if(!nor){nor=malloc(NORSZ);memset(nor,0xff,NORSZ);} FILE*x=fopen(f,"rb"); if(!x){perror(f);exit(2);} fread(nor+off,1,NORSZ-off,x); fclose(x); }
static uint16_t cfi(uint32_t w){ static const uint8_t q[]={'Q','R','Y',2,0,0x40,0,0,0,0,0,0x27,0x36,0,0,6,6,9,0x13,3,5,3,2,0x1a,1,0,6,0,1,0xff,1,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
   'P','R','I','1','3',0x14,2,1,0,8,0,0,2,0xb5,0xc5,5,1}; return w>=0x10&&w-0x10<sizeof q?q[w-0x10]:0; }
static uint32_t norrd(uint32_t o,unsigned sz){ uint32_t v=0; if(nmode==0){memcpy(&v,nor+o,sz);return v;}
  for(unsigned i=0;i<(sz+1)/2;i++){ uint32_t w=((o>>1)+i)&0xffff; uint16_t r=nmode==1?cfi(w&0xff):((w&0xff)==0?1:(w&0xff)==1?0x227e:(w&0xff)==0xe?0x2223:(w&0xff)==0xf?0x2201:0); v|=(uint32_t)r<<(16*i); } if(sz==1&&(o&1))v>>=8; return v; }
static void norw16(uint32_t o,uint16_t v){ uint32_t w=(o>>1)&0xfff; uint8_t c=v;
  if(nst==10){ *(uint16_t*)(nor+o)&=v; nst=0; return; } if(nst==11){ nleft=v+1; nst=12; return; } if(nst==12){ if(nleft>0){*(uint16_t*)(nor+o)&=v;nleft--;return;} nst=0; return; }
  if(c==0xf0){nmode=0;nst=0;return;} if(c==0x98&&(w&0xff)==0x55){nmode=1;nst=0;return;}
  if(nst==0&&c==0xaa&&(w&0x7ff)==0x555){nst=1;return;} if(nst==1&&c==0x55){nst=2;return;}
  if(nst==2){ if(c==0x90){nmode=2;nst=0;} else if(c==0xa0)nst=10; else if(c==0x80)nst=3; else if(c==0x25){nst=11;} else nst=0; return; }
  if(nst==3&&c==0xaa){nst=4;return;} if(nst==4&&c==0x55){nst=5;return;} if(nst==5){ if(c==0x30)memset(nor+(o&~(NORSEC-1)),0xff,NORSEC); nst=0; return; } nst=0; }
static void norwr(uint32_t o,uint32_t v,unsigned sz){ if(norlog>0){norlog--;fprintf(stderr,"[nor wr %x=%x/%u st %d]\n",o,v,sz,nst);} for(unsigned i=0;i<(sz+1)/2;i++)norw16(o+2*i,v>>(16*i)); }

#include "card.h"
// ---- eMMC behind a standard SD host controller. The disk is a partition table plus the unit's app image, mapped copy-on-write: writes stay in memory.
#define SDB 0x78000600u
#define SDIRQ 63
#define PSTART 2048u
static uint8_t *dsk,mbr[512],extcsd[512]; static uint64_t dsecs,nparts; static uint8_t sdr[0x200]; static uint32_t sdst; static int tbflush,sdlog; static uint8_t *newpg; static uint32_t npl,nph; // memory pages a read has filled: their translated code is old
static uint8_t pio[512*256]; static uint32_t piolen,piopos,piolba; static int piowr;
#define R32(o) (*(uint32_t*)(sdr+(o)))
#define R16(o) (*(uint16_t*)(sdr+(o)))
static uint8_t zsec[512];
static void part(int i,int type,uint32_t start,uint32_t n){ uint8_t*p=mbr+446+16*i; p[0]=i==0?0x80:0; p[4]=type; memcpy(p+8,&start,4); memcpy(p+12,&n,4); mbr[510]=0x55;mbr[511]=0xaa; }
static uint8_t*blob; static uint32_t blobn,blob0; // extra raw partition (type 200): a script and files for the guest
static uint8_t*tape; static uint32_t tape0; static const char*tapef; // extra raw partition (type 201, 256 MB): the guest's output, saved to a file at the end
#define TAPEN 0x80000u
static void tape_save(void){ if(!tape||!tapef)return; size_t n=(size_t)TAPEN*512; while(n&&!tape[n-1])n--; FILE*f=fopen(tapef,"wb"); if(!f){perror(tapef);return;} fwrite(tape,1,n+8<(size_t)TAPEN*512?n+8:n,f); fclose(f); fprintf(stderr,"[tape %zu bytes]\n",n); }
static int emmc_open(const char*f){ uint64_t size; dsk=mapcow(f,&size); if(!dsk)return -1;
  dsecs=size/512; part(0,177,PSTART,(uint32_t)dsecs); uint32_t t=PSTART+(uint32_t)dsecs+8192; if(blob){blob0=PSTART+(uint32_t)dsecs+2048;part(1,200,blob0,blobn);t=blob0+blobn+8192;} if(tape){tape0=t-6144;part(2,201,tape0,TAPEN);t=tape0+TAPEN+8192;} if(card){card0=t-6144;part(3,12,card0,cardn);t=card0+cardn+8192;} memcpy(extcsd+212,&t,4); extcsd[192]=5;extcsd[194]=2;extcsd[196]=3;extcsd[504]=1;extcsd[221]=1;extcsd[224]=1;extcsd[226]=1; return 0; }
static uint8_t*sec(uint32_t l){ if(l==0)return mbr; if(l>=PSTART&&l-PSTART<dsecs)return dsk+(uint64_t)(l-PSTART)*512; if(blob&&l>=blob0&&l-blob0<blobn)return blob+(uint64_t)(l-blob0)*512; if(tape&&l>=tape0&&l-tape0<TAPEN)return tape+(uint64_t)(l-tape0)*512; if(card&&l>=card0&&l-card0<cardn)return card+(uint64_t)(l-card0)*512; memset(zsec,0,512); return zsec; }
static uint8_t*wsec(uint32_t l){ if(l>=PSTART&&l-PSTART<dsecs)unit_wrote(l-PSTART); return sec(l); }
static void sdline(void){ uint32_t s=sdst; if(s>>16)s|=0x8000; line(SDIRQ,(s&R32(0x38))!=0); }
static void sdint(uint32_t b){ sdst|=b&R32(0x34); sdline(); }
static void xfer(uint8_t*src,uint32_t lba,uint32_t bs,uint32_t n,int rd){ // move n blocks by whichever DMA method the driver set up
  if(sdlog>0)fprintf(stderr,"[dma mode %u addr %08x adma %08x %s lba %x]\n",sdr[0x28]>>3&3,R32(0),R32(0x58),rd?"rd":"wr",lba);
  uint32_t left=bs*n,pos=0; uint32_t mode=sdr[0x28]>>3&3;
  if(!(R16(0xc)&1)){ if(left>sizeof pio)left=sizeof pio; piolen=left;piopos=0;piowr=!rd;piolba=lba; if(rd){for(uint32_t i=0;i<left;i+=512)memcpy(pio+i,src?src+i:sec(lba+i/512),bs<512?bs:512); sdint(0x20);}else sdint(0x10); return; }
  uint32_t desc=R32(0x58),seg=R32(0),slen=left; int more=0;
  while(left){ if(mode>=2){ do{ uint32_t*d=(uint32_t*)(ram+(desc-RAMB)); if(desc<RAMB||desc-RAMB>ramsz){fprintf(stderr,"[bad ADMA %08x]\n",desc);return;} uint32_t a=d[0]; int act=a>>4&3; desc+=8; if(act==3){desc=d[1];continue;} if(act==2){seg=d[1];slen=a>>16;if(!slen)slen=65536;more=!(a&2);break;} if(a&2){more=0;slen=0;break;} }while(1); if(!slen)break; }
    while(slen&&left){ uint32_t o=pos&511,c=512-o; if(c>slen)c=slen; if(c>left)c=left; uint8_t*g=ram+(seg-RAMB); if(seg<RAMB||seg-RAMB+c>ramsz){fprintf(stderr,"[bad DMA %08x]\n",seg);return;}
      uint8_t*s=src?src+(pos&~511u):rd?sec(lba+pos/512):wsec(lba+pos/512); if(rd){ if(memcmp(g,s+o,c)){ memcpy(g,s+o,c); uint32_t p=(seg-RAMB)>>12; if(!tbflush||p<npl)npl=p; if(!tbflush||p>nph)nph=p; newpg[p]=1; tbflush=1; } } else if(!src)memcpy(s+o,g,c); seg+=c;pos+=c;slen-=c;left-=c; }
    if(mode<2||!more)break; }
  R32(0)=seg; sdint(2); STOPNOW }
static void sdcmd(uint32_t cmd,uint32_t arg){ int ix=cmd>>8&63,data=cmd>>5&1; uint32_t bs=R16(4)&0xfff,n=(R16(0xc)&2)?R16(6):1; if(!(R16(0xc)&0x20))n=1; uint32_t st=0x900;
  if(sdlog>0){sdlog--;fprintf(stderr,"[mmc cmd%d arg %08x data %d bs %u n %u mode %x hc %x]\n",ix,arg,data,bs,n,R16(0xc),sdr[0x28]);}
  if((ix==8&&!data)||ix==55||ix==5||ix==41||ix==52){ sdint(1u<<16); return; }
  memset(sdr+0x10,0,16);
  switch(ix){ case 0:break; case 1:R32(0x10)=0xc0ff8080;break;
    case 2:case 10:{ static const uint8_t cid[16]={0x11,1,0,'E','M','U','0','0','1',1,0,0,0,1,0x1f,1}; for(int i=0;i<15;i++)sdr[0x10+i]=cid[14-i]; break; }
    case 9:{ uint8_t c[16]={0xd0,0x0f,0x00,0x32,0x0f,0x59,0x03,0xff,0xff,0xff,0xff,0xef,0x8a,0x40,0x40,1}; for(int i=0;i<15;i++)sdr[0x10+i]=c[14-i]; break; }
    case 6: if((arg>>24&3)==3)extcsd[arg>>16&255]=arg>>8; R32(0x10)=st;break;
    default:R32(0x10)=st; }
  sdint(1); if((cmd&3)==3&&!data)sdint(2); if(!data)return;
  if(ix==8)xfer(extcsd,0,bs,1,1); else if(ix==17||ix==18)xfer(0,arg,bs,n,1); else if(ix==24||ix==25)xfer(0,arg,bs,n,0); else{ static uint8_t z[4096]; xfer(z,0,bs,1,R16(0xc)>>4&1);} }
static uint32_t sdrd(uint32_t o,unsigned sz){ uint32_t w=o&~3u,v;
  switch(w){ case 0x20: v=0; if(piopos<piolen){memcpy(&v,pio+piopos,4);piopos+=4;if(piopos>=piolen)sdint(2);} return v;
    case 0x24: v=0x01ff0000|(piopos<piolen?(piowr?0x400:0x800):0); break; case 0x30: v=sdst|((sdst>>16)?0x8000:0); break;
    case 0x40: v=0x376cd08c&~(1u<<28); break; case 0xfc: v=0x00020000|((sdst&R32(0x38))?1:0); break;
    default: v=R32(w); if(w==0x2c&&(v&1))v|=2; }
  v>>=(o&3)*8; return sz==1?v&255:sz==2?v&0xffff:v; }
static void sdwr(uint32_t o,uint32_t v,unsigned sz){
  if((o&~3u)==0x20){ if(piopos<piolen&&piowr){memcpy(pio+piopos,&v,4);piopos+=4;if(piopos>=piolen){for(uint32_t i=0;i<piolen;i+=512)memcpy(wsec(piolba+i/512),pio+i,512);sdint(2);}} return; }
  if((o&~3u)==0x30){ sdst&=~(v<<((o&3)*8)); sdline(); return; }
  if(o>=0x1fc)return; memcpy(sdr+o,&v,sz);
  if(o<=0x2f&&o+sz>0x2f){ uint8_t r=sdr[0x2f]; if(r&1){memset(sdr,0,sizeof sdr);} if(r)sdst=0,piolen=piopos=0; sdr[0x2f]=0; }
  if((o&~3u)==0x34||(o&~3u)==0x38)sdline();
  if(o<=0xf&&o+sz>0xf&&o>=0xc)sdcmd(R16(0xe),R32(8)); }

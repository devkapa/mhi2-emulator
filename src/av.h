// Picture and sound of the unit's own programs: guest/native hands blocks over through one register (DOOR). They are kept in a ring for the
// window; with -v <file> they go to that file instead: "HAV1", type, stream, length, then the bytes.
#define DOOR 0x7f000000u
#define AVN (32u<<20)
static uint8_t*avb; static uint64_t avt; static FILE*avf; static void avmic(uint8_t*d,uint32_t rate,uint32_t ch,uint32_t n);
static void doorwr(uint32_t pa){ if(pa<RAMB||pa-RAMB>ramsz-16)return; uint32_t*h=(uint32_t*)(ram+(pa-RAMB)),n=h[3]; if(h[0]!=0x31564148||n>(4u<<20)||pa-RAMB+16+(uint64_t)n>ramsz)return;
  if(h[1]==19&&n==12){uint32_t k=h[6];if(pa-RAMB+16+(uint64_t)k<=ramsz)avmic((uint8_t*)(h+4),h[4],h[5],k);return;}
  if(avf){fwrite(h,1,16+n,avf);fflush(avf);return;} if(!avb)return;
  uint64_t t=avt; const uint8_t*s=(const uint8_t*)h; for(uint32_t k=0;k<16+n;){uint32_t o=(t+k)%AVN,m=16+n-k;if(m>AVN-o)m=AVN-o;memcpy(avb+o,s+k,m);k+=m;} __atomic_store_n(&avt,t+16+n,__ATOMIC_RELEASE); }

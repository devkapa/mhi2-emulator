// Emulator only. The door from a program in the unit to the window outside: a block of memory that is contiguous for the hardware,
// and one register of the emulated board that takes its address. The board copies the block before the write returns (src/av.h).
typedef unsigned char u8; typedef unsigned int u32; typedef unsigned long long u64;
extern void *mmap64(void *, u32, int, int, int, long long); extern int munmap(void *, u32); extern int mem_offset64(const void *, int, u32, long long *, u32 *);
extern int usleep(u32); extern int getpid(void); extern int clock_gettime(int, void *); extern void *memcpy(void *, const void *, u32); extern void *memset(void *, int, u32);
extern void *malloc(u32); extern void free(void *); extern u32 strlen(const char *);
#define DOOR 0x7f000000
enum { V_OPEN = 1, V_ATTR, V_DATA, V_CLOSE, A_OPEN = 16, A_DATA, A_CLOSE, A_MIC };
typedef struct { u32 magic, type, stream, len; u8 d[]; } block; // len bytes follow
typedef struct { volatile u32 *reg; block *b; u32 room, phys; } door;
static int door_open(door *k, u32 room) { long long at = 0; u32 n = 0;
  k->reg = mmap64(0, 4096, 0x100 | 0x200 | 0x800, 0x10000 | 1, -1, DOOR); if (k->reg == (void *)-1) return -1;
  k->b = mmap64(0, room, 0x100 | 0x200 | 0x800, 0x10000 | 0x80000 | 1, -1, 0); if (k->b == (void *)-1) { munmap((void *)k->reg, 4096); return -1; }
  k->room = room; if (mem_offset64(k->b, -1, room, &at, &n) || n < room) { munmap(k->b, room); munmap((void *)k->reg, 4096); return -1; } k->phys = (u32)at; return 0; }
static void door_close(door *k) { munmap(k->b, k->room); munmap((void *)k->reg, 4096); }
static u32 door_put(door *k, u32 type, u32 stream, const void *d, u32 n) { if (n + 16 > k->room) return 0; k->b->magic = 0x31564148; k->b->type = type; k->b->stream = stream; k->b->len = n; memcpy(k->b->d, d, n); k->reg[0] = k->phys; return 1; }
static u64 usnow(void) { int t[2]; clock_gettime(2, t); return (u64)(u32)t[0] * 1000000u + (u32)t[1] / 1000u; }

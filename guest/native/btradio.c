// Emulator only: takes the place of btstack with libbtiap.so in it, because there is no Bluetooth chip. The simulated phone calls on TCP port
// 5290 instead of over the air; its bytes go to /dev/shmem/wcar_iap2_bt, where iap2btd waits. It writes the same lines to btiap.log that
// install.sh looks for. The program called btstack here is a copy of the unit's own "sleep" that needs this library (see start below, run once
// from radio.sh) and does nothing else; it never returns to it. libbtiap.so itself can be loaded too: it sees a foreign btstack and stays quiet.
#include "door.h"
extern int socket(int, int, int), bind(int, const void *, u32), listen(int, int), accept(int, void *, void *), connect(int, const void *, u32), select(int, void *, void *, void *, void *), close(int), unlink(const char *), open(const char *, int, ...), access(const char *, int);
extern int memcmp(const void *, const void *, u32), read(int, void *, u32), write(int, const void *, u32); extern char *getenv(const char *);
#define LOG "/dev/shmem/btiap.log"
#define AIR "/dev/shmem/wcar_iap2_bt"
static void say(const char *s) { static char b[200]; u32 n = 17, k = strlen(s); int f = open(LOG, 1 | 8 | 0x100, 0644); memcpy(b, "[+0.000] [btiap] ", 17); memcpy(b + n, s, k); n += k; b[n++] = '\n'; if (f >= 0) { write(f, b, n); close(f); } write(1, "[radio] ", 8); write(1, s, k); write(1, "\n", 1); }
static u32 bits[8]; static int top; static void want(int f) { if (f < 0) return; bits[f >> 5] |= 1u << (f & 31); if (f >= top) top = f + 1; } static int has(int f) { return f >= 0 && (bits[f >> 5] >> (f & 31) & 1); }
static int pass(int f, int g) { static char b[4096]; int n = read(f, b, sizeof b), o = 0; if (n <= 0) return -1; if (g < 0) return 0; while (o < n) { int w = write(g, b + o, (u32)(n - o)); if (w <= 0) return -1; o += w; } return 0; }
unsigned char bt[0x8000]; // the one name libbtiap.so expects from btstack
static void make(const char *to) { static char b[65536]; int f = open("/bin/sleep", 0), n = f < 0 ? -1 : read(f, b, sizeof b), i; if (f >= 0) close(f); if (n <= 0 || n == sizeof b) return; for (i = 0; i + 10 <= n; i++) if (!memcmp(b + i, "libc.so.3", 10)) memcpy(b + i, "libb.so.3", 10); f = open(to, 1 | 0x100 | 0x200, 0755); if (f >= 0) { write(f, b, (u32)n); close(f); } }
__attribute__((constructor)) static void radio(void) { const char *mk = getenv("BTRADIO_MAKE"); if (mk) { make(mk); return; } struct { u8 len, fam; unsigned short port; u32 addr; u8 z[8]; } a; struct { u8 len, fam; char path[104]; } u; int l = -1, p = -1, e = -1, on = !access("/dev/shmem/btiap.active", 0);
  memset(&a, 0, sizeof a); a.len = sizeof a; a.fam = 2; a.port = (unsigned short)(5290 >> 8 | (5290 & 255) << 8); a.addr = 2u << 24 | 189u << 16 | 173u << 8 | 10; // this computer, 10.173.189.2
  if (on) { say("preload loaded (emulator)"); say("hash gate passed"); say("threads started (worker + rx pump)"); say("local BD_ADDR 02:00:00:00:00:FE"); say("local name: MHI2 emulator"); } else say("radio on, no iAP2 module asked for");
  for (;;) { int tv[2]; tv[0] = 0; tv[1] = 500000; top = 0; memset(bits, 0, sizeof bits); want(l); want(p); want(e); if (select(top, bits, 0, 0, tv) < 0) memset(bits, 0, sizeof bits);
    if (!access("/dev/shmem/wcar_btclose.req", 0)) { unlink("/dev/shmem/wcar_btclose.req"); if (p >= 0) { say("closing the link to the phone (asked by wcard_v2)"); close(p); p = -1; if (e >= 0) close(e); e = -1; if (l >= 0) close(l); l = -1; unlink(AIR); continue; } }
    if (!access("/dev/shmem/wcar_btconnect.req", 0)) { unlink("/dev/shmem/wcar_btconnect.req"); say("connect_out: the unit calls the phone"); }
    if (on && p < 0) { int n = socket(2, 1, 0); if (n < 0 || connect(n, &a, sizeof a)) { if (n >= 0) close(n); } // no phone is near
      else { p = n; say("ev OPEN_IND -> accepted"); memset(&u, 0, sizeof u); u.fam = 1; memcpy(u.path, AIR, sizeof AIR); u.len = sizeof AIR + 1; unlink(AIR); l = socket(1, 1, 0); if (bind(l, &u, sizeof u) || listen(l, 1)) say("no bridge"); else say("bridge listening on " AIR " (phone link up)"); } continue; }
    if (has(l)) { int n = accept(l, 0, 0); if (e >= 0) close(e); e = n; continue; }
    if (has(p) && e < 0) { usleep(50000); continue; }
    if ((has(p) && pass(p, e)) || (has(e) && pass(e, p))) { say("link to the phone ended"); if (p >= 0) close(p); if (e >= 0) close(e); if (l >= 0) close(l); p = e = l = -1; unlink(AIR); } } }

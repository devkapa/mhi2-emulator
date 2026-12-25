// Emulator only: stands where Nvidia's libnvaudio.so stands on the unit. Samples written to it go to the window; reading gives what the
// window's microphone sent, or silence. It takes and gives samples at the speed of the format, as the hardware does. No Nvidia code.
#include "door.h"
typedef struct { u32 frames, bytes, channels, periods, rate; u8 tagged, more[35]; } info; // 56 bytes
typedef struct { door k; info i; u32 id; u64 due; int told; } pcm;
#define AHEAD 40000 // microseconds the "hardware" holds
static u32 next;
static void tell(pcm *p) { u32 m[3] = { p->i.rate, p->i.channels, p->i.bytes }; door_put(&p->k, A_OPEN, p->id, m, sizeof m); p->told = 1; }
int nvaudio_pcm_open(pcm **h, const char *name) { pcm *p = malloc(sizeof *p); (void)name; if (!p) return 1; memset(p, 0, sizeof *p); if (door_open(&p->k, 1 << 16)) { free(p); return 1; }
  p->i.frames = 512; p->i.bytes = 2; p->i.channels = 2; p->i.periods = 4; p->i.rate = 48000; p->id = (u32)getpid() << 4 | (next++ & 15); *h = p; return 0; }
int nvaudio_pcm_info(pcm *p, info *i) { if (!p || !i) return 1; *i = p->i; return 0; }
int nvaudio_set_pcm_info(pcm *p, const u32 *w) { if (!p || !w || !w[0] || !w[1] || !w[2]) return 1; p->i.rate = w[0]; p->i.bytes = w[1]; p->i.channels = w[2]; p->told = 0; return 0; }
int nvaudio_create_metadata(pcm *p, const void *a, void *b) { (void)a; if (!p) return 1; memset(b, 0, 8); return 0; }
static void pace(pcm *p, u32 n, u32 ahead) { u32 f = p->i.bytes * p->i.channels; u64 t = usnow(); if (p->due < t) p->due = t; p->due += (u64)(n / f) * 1000000u / p->i.rate; if (p->due > t + ahead) usleep((u32)(p->due - t - ahead)); }
int nvaudio_pcm_write(pcm *p, const u8 *b, u32 n, const void *m, u32 wait) { (void)m; (void)wait; if (!p || !b || !n) return 1; if (!p->told) tell(p); if (!door_put(&p->k, A_DATA, p->id, b, n)) return 1; pace(p, n, AHEAD); return 0; }
int nvaudio_pcm_read(pcm *p, u8 *b, u32 n, u32 wait) { u32 m[3]; (void)wait; if (!p || !b || !n || n + 16 > p->k.room) return 1; m[0] = p->i.rate; m[1] = p->i.channels; m[2] = n; memset(p->k.b->d, 0, n); door_put(&p->k, A_MIC, p->id, m, 12); memcpy(b, p->k.b->d, n); pace(p, n, 0); return 0; }
int nvaudio_pcm_close(pcm *p) { if (!p) return 1; if (p->told) door_put(&p->k, A_CLOSE, p->id, "", 0); door_close(&p->k); free(p); return 0; }
int nvaudio_control_open(void **h) { *h = &next; return 0; }
int nvaudio_control_set_route(void *h, const void *m, int n) { (void)h; (void)m; (void)n; return 0; }
int nvaudio_control_close(void *h) { (void)h; return 0; }

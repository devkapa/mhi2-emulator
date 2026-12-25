// Emulator only: stands where Nvidia's libnvss_video.so stands on the unit. The unit's own programs hand it compressed video (H.264);
// it goes to the window, which decodes and shows it. The interface was read from the calls libairplay.so makes; no Nvidia code.
#include "door.h"
typedef struct { door k; u8 at[64]; } video; // at: 8 = place given, 12.. = source x y w h, 28.. = place on the screen x y w h, 60/61 = hidden given/hidden
#define BAD 0x80000001u
static void w(u32 *o, const u8 *p) { memcpy(o, p, 16); }
static void tell(video *v) { u32 m[9]; w(m, v->at + 12); w(m + 4, v->at + 28); m[8] = v->at[61]; door_put(&v->k, V_ATTR, 0, m, sizeof m); }
u32 NvSSVideoOpen(video **h, const void *how) { video *v = malloc(sizeof *v); if (!v || !h) return BAD; memset(v, 0, sizeof *v); if (door_open(&v->k, 1 << 20)) { free(v); return BAD; } v->at[61] = 1; door_put(&v->k, V_OPEN, 0, how, 24); *h = v; return 0; }
u32 NvSSVideoStreamConfigure(video *v, const u32 *c) { return v && c ? 0 : BAD; }
u32 NvSSVideoGetAttribs(video *v, void *a) { if (!v) return BAD; memcpy(a, v->at, 64); return 0; }
u32 NvSSVideoSetAttribs(video *v, const u8 *a) { if (!v) return BAD; if (a[8]) memcpy(v->at + 12, a + 12, 32); if (a[60]) v->at[61] = a[61]; tell(v); return 0; }
u32 NvSSVideoDecode(video *v, const void **p, int wait) { (void)wait; return v && p && door_put(&v->k, V_DATA, 0, p[0], (u32)p[1]) ? 0 : BAD; }
u32 NvSSVideoClose(video *v) { if (!v) return BAD; door_put(&v->k, V_CLOSE, 0, "", 0); door_close(&v->k); free(v); return 0; }
// Two calls libairplay.so makes into Nvidia's libKD.so; without graphics hardware the real ones fail, and this library comes first.
int kdInitializeNV(void) { return 0; }
int kdTerminateNV(void) { return 0; }

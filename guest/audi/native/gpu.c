// Emulator only: stands where Nvidia's EGL and OpenGL ES 2 libraries and Audi's libdisplayinit.so stand on the unit. Nothing is drawn here:
// every call goes through the door (../../native/door.h) to the computer outside, where tools/hwgdraw.py makes the picture. No Nvidia code.
#include "../../native/door.h"
extern int pthread_mutex_lock(void *), pthread_mutex_unlock(void *);
typedef unsigned short u16; typedef const void *ptr;
enum { G_CALL = 40, G_TEX, G_SUB, G_SHADER, G_NAME, G_DRAW, G_SWAP, G_LOG };
#define ROOM (3u << 20)
static struct { int count; u32 owner; } mu = { 0, 0x80000000 }; // PTHREAD_MUTEX_INITIALIZER of QNX 6.5
static door d; static int ready; static u32 ids = 1, vp[4] = { 0, 0, 800, 480 }, fbo, unit, bound[8], unpack = 4;
typedef struct { u32 on, size, type, norm, stride; const u8 *p; u32 v[4]; } attr; 
#define A0 { .v = { 0, 0, 0, 0x3F800000 } }
static attr at[8] = { A0, A0, A0, A0, A0, A0, A0, A0 };
static int enter(void) { pthread_mutex_lock(&mu); if (!ready) ready = door_open(&d, ROOM) ? -1 : 1; return ready > 0; }
static void leave(void) { pthread_mutex_unlock(&mu); }
static void put(u32 t, u32 s, ptr p, u32 n) { if (enter()) door_put(&d, t, s, p, n); leave(); }
static void call(u32 op, u32 a, u32 b, u32 c, u32 e, u32 f, u32 g) { u32 v[6] = { a, b, c, e, f, g }; put(G_CALL, op, v, sizeof v); }
enum { O_BINDTEX = 1, O_BINDFBO, O_BLEND, O_CLEAR, O_CLEARCOLOR, O_COLORMASK, O_DELTEX, O_DISABLE, O_ENABLE, O_FBTEX, O_SCISSOR, O_TEXPARAM, O_UNIFORM1I, O_USE, O_VIEWPORT, O_ACTIVE, O_ATTACH, O_LINK };
static u32 texel(u32 f, u32 t) { if (t == 0x8363 || t == 0x8033 || t == 0x8034) return 2; return f == 0x1908 || f == 0x80E1 ? 4 : f == 0x1907 ? 3 : f == 0x190A ? 2 : 1; }

void glActiveTexture(u32 u) { unit = (u - 0x84C0) & 7; call(O_ACTIVE, u - 0x84C0, 0, 0, 0, 0, 0); }
void glAttachShader(u32 p, u32 s) { call(O_ATTACH, p, s, 0, 0, 0, 0); }
void glBindBuffer(u32 t, u32 b) { (void)t; (void)b; }
void glBindFramebuffer(u32 t, u32 f) { (void)t; fbo = f; call(O_BINDFBO, f, 0, 0, 0, 0, 0); }
void glBindRenderbuffer(u32 t, u32 r) { (void)t; (void)r; }
void glBindTexture(u32 t, u32 x) { (void)t; bound[unit] = x; call(O_BINDTEX, x, 0, 0, 0, 0, 0); }
void glBlendFunc(u32 s, u32 q) { call(O_BLEND, s, q, 0, 0, 0, 0); }
u32 glCheckFramebufferStatus(u32 t) { (void)t; return 0x8CD5; }
void glClear(u32 m) { call(O_CLEAR, m, 0, 0, 0, 0, 0); }
void glClearColor(u32 r, u32 g, u32 b, u32 a) { call(O_CLEARCOLOR, r, g, b, a, 0, 0); }
void glClearStencil(int s) { (void)s; }
void glColorMask(u32 r, u32 g, u32 b, u32 a) { call(O_COLORMASK, r & 255, g & 255, b & 255, a & 255, 0, 0); }
u32 glCreateProgram(void) { return ids++; }
u32 glCreateShader(u32 t) { u32 s = ids++; put(G_NAME, 0, (u32[]){ s, t }, 8); return s; }
static void gen(int n, u32 *o) { while (n-- > 0) *o++ = ids++; }
void glGenFramebuffers(int n, u32 *o) { gen(n, o); } void glGenRenderbuffers(int n, u32 *o) { gen(n, o); } void glGenTextures(int n, u32 *o) { gen(n, o); }
void glDeleteFramebuffers(int n, const u32 *o) { for (; n-- > 0; o++) if (*o && *o == fbo) glBindFramebuffer(0x8D40, 0); } void glDeleteRenderbuffers(int n, const u32 *o) { (void)n; (void)o; }
void glDeleteProgram(u32 p) { (void)p; } void glDeleteShader(u32 s) { (void)s; }
void glDeleteTextures(int n, const u32 *o) { for (; n-- > 0; o++) { for (int i = 0; i < 8; i++) if (bound[i] == *o) bound[i] = 0; call(O_DELTEX, *o, 0, 0, 0, 0, 0); } }
void glDepthFunc(u32 f) { (void)f; } void glDepthMask(u32 f) { (void)f; }
void glDisable(u32 c) { call(O_DISABLE, c, 0, 0, 0, 0, 0); } void glEnable(u32 c) { call(O_ENABLE, c, 0, 0, 0, 0, 0); }
void glDisableVertexAttribArray(u32 i) { if (i < 8) at[i].on = 0; } void glEnableVertexAttribArray(u32 i) { if (i < 8) at[i].on = 1; }
void glVertexAttribPointer(u32 i, int size, u32 type, u32 norm, int stride, ptr p) { if (i < 8) { u32 b = type == 0x1406 || type == 0x140C ? 4 : type == 0x1402 || type == 0x1403 ? 2 : 1; at[i].size = size; at[i].type = type; at[i].norm = norm & 255; at[i].stride = stride ? (u32)stride : b * size; at[i].p = p; } }
void glVertexAttrib4f(u32 i, u32 a, u32 b, u32 c, u32 e) { if (i < 8) { at[i].v[0] = a; at[i].v[1] = b; at[i].v[2] = c; at[i].v[3] = e; } }
// one drawing: mode, count, vertices, then per attribute { on, size, type, norm, stride, bytes, v[4] }, the indices as 16 bit, the vertex bytes
void glDrawElements(u32 mode, int count, u32 type, ptr ix) {
  if (count <= 0 || !ix) return; u32 top = 0; for (int i = 0; i < count; i++) { u32 k = type == 0x1403 ? ((const u16 *)ix)[i] : ((const u8 *)ix)[i]; if (k > top) top = k; }
  if (enter()) { u32 *h = (u32 *)d.b->d, n; h[0] = mode; h[1] = count; h[2] = top + 1; h += 3; n = 12 + 8 * 40 + ((count * 2 + 3) & ~3u);
    for (int i = 0; i < 8; i++, h += 10) { u32 z = at[i].size * (at[i].type == 0x1406 || at[i].type == 0x140C ? 4 : at[i].type == 0x1402 || at[i].type == 0x1403 ? 2 : 1), b = at[i].on && at[i].p ? top * at[i].stride + z : 0; h[0] = at[i].on; h[1] = at[i].size; h[2] = at[i].type; h[3] = at[i].norm; h[4] = at[i].stride; h[5] = b; for (int k = 0; k < 4; k++) h[6 + k] = at[i].v[k]; n += (b + 3) & ~3u; }
    if (n + 16 <= d.room) { u16 *o = (u16 *)h; for (int i = 0; i < count; i++) o[i] = type == 0x1403 ? ((const u16 *)ix)[i] : ((const u8 *)ix)[i]; u8 *q = (u8 *)h + ((count * 2 + 3) & ~3u); h = (u32 *)d.b->d + 3;
      for (int i = 0; i < 8; i++, h += 10) if (h[5]) { memcpy(q, at[i].p, h[5]); q += (h[5] + 3) & ~3u; }
      d.b->magic = 0x31564148; d.b->type = G_DRAW; d.b->stream = 0; d.b->len = n; d.reg[0] = d.phys; } }
  leave(); }
void glFinish(void) { } void glFlush(void) { }
void glFramebufferRenderbuffer(u32 t, u32 a, u32 rt, u32 r) { (void)t; (void)a; (void)rt; (void)r; }
void glFramebufferTexture2D(u32 t, u32 a, u32 tt, u32 x, int l) { (void)t; (void)tt; (void)l; if (a == 0x8CE0) call(O_FBTEX, fbo, x, 0, 0, 0, 0); }
static int loc(u32 kind, u32 p, const char *s) { static struct { u32 p; char n[28]; } u[256]; static int un, an; u32 l = strlen(s); int r = -1; if (l > 27) l = 27;
  pthread_mutex_lock(&mu); int *n = kind ? &un : &an, base = kind ? 0 : 128; for (int i = 0; i < *n && r < 0; i++) { u32 k = 0; if (kind && u[base + i].p != p) continue; while (k < l && u[base + i].n[k] == s[k]) k++; if (k == l && !u[base + i].n[k]) r = i; }
  if (r < 0 && *n < 128) { r = (*n)++; u[base + r].p = p; memcpy(u[base + r].n, s, l); } pthread_mutex_unlock(&mu); { u8 m[44]; memset(m, 0, 44); ((u32 *)m)[0] = p; ((u32 *)m)[1] = r; memcpy(m + 8, s, l); put(G_NAME, 1 + kind, m, 44); } return r; }
int glGetAttribLocation(u32 p, const char *s) { return loc(0, p, s); } int glGetUniformLocation(u32 p, const char *s) { return loc(1, p, s); }
u32 glGetError(void) { return 0; }
void glGetIntegerv(u32 n, int *o) { if (n == 0x0BA2) memcpy(o, vp, 16); else *o = n == 0x0D33 ? 2048 : n == 0x8CA6 ? (int)fbo : n == 0x8069 ? (int)bound[unit] : n == 0x8872 || n == 0x8B4C || n == 0x8B4D ? 8 : n == 0x8869 ? 8 : 0; }
void glGetProgramInfoLog(u32 p, int m, int *l, char *s) { (void)p; if (l) *l = 0; if (m > 0 && s) *s = 0; }
void glGetProgramiv(u32 p, u32 n, int *o) { (void)p; *o = n == 0x8B84 ? 0 : 1; }
void glLinkProgram(u32 p) { call(O_LINK, p, 0, 0, 0, 0, 0); }
void glPixelStorei(u32 n, int v) { if (n == 0x0CF5) unpack = v; }
void glReadPixels(int x, int y, int w, int h, u32 f, u32 t, void *o) { (void)x; (void)y; if (w > 0 && h > 0) memset(o, 0, w * h * texel(f, t)); }
void glRenderbufferStorage(u32 t, u32 f, int w, int h) { (void)t; (void)f; (void)w; (void)h; }
void glScissor(int x, int y, int w, int h) { call(O_SCISSOR, x, y, w, h, 0, 0); }
void glShaderBinary(int n, const u32 *s, u32 f, ptr b, int l) { if (n > 0) put(G_SHADER, s[0], b, l); (void)f; }
static void image(u32 kind, int x, int y, int w, int h, u32 f, u32 t, const u8 *p) {
  u32 z = texel(f, t), row = (w * z + unpack - 1) & ~(unpack - 1), n; if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
  if (p && row * h + 48 > ROOM) { int s = (ROOM - 48) / row; if (kind == G_TEX) image(kind, 0, 0, w, h, f, t, 0); for (int o = 0; o < h; o += s) image(G_SUB, x, y + o, w, h - o < s ? h - o : s, f, t, p + o * row); return; }
  n = p ? row * h : 0;
  if (enter()) { u32 *q = (u32 *)d.b->d; q[0] = bound[unit]; q[1] = x; q[2] = y; q[3] = w; q[4] = h; q[5] = f; q[6] = t; q[7] = n ? row : 0; if (n) { memset((u8 *)q + 28 + n, 0, 4); memcpy(q + 8, p, n - row + w * z); /* the last row may end without its padding */ } d.b->magic = 0x31564148; d.b->type = kind; d.b->stream = 0; d.b->len = 32 + n; d.reg[0] = d.phys; } leave(); }
void glTexImage2D(u32 t, int l, int i, int w, int h, int b, u32 f, u32 ty, ptr p) { (void)t; (void)i; (void)b; if (!l) image(G_TEX, 0, 0, w, h, f, ty, p); }
void glTexSubImage2D(u32 t, int l, int x, int y, int w, int h, u32 f, u32 ty, ptr p) { (void)t; if (!l) image(G_SUB, x, y, w, h, f, ty, p); }
void glTexParameteri(u32 t, u32 n, int v) { (void)t; call(O_TEXPARAM, n, v, 0, 0, 0, 0); }
void glUniform1i(int l, int v) { call(O_UNIFORM1I, l, v, 0, 0, 0, 0); }
void glUniformMatrix4fv(int l, int n, u32 t, ptr v) { (void)t; if (l >= 0 && n > 0) put(G_NAME, 8 + l, v, 64); }
void glUseProgram(u32 p) { call(O_USE, p, 0, 0, 0, 0, 0); }
void glViewport(int x, int y, int w, int h) { vp[0] = x; vp[1] = y; vp[2] = w; vp[3] = h; call(O_VIEWPORT, x, y, w, h, 0, 0); }

static u32 wide = 800, high = 480; static int swaps;
u32 eglGetDisplay(ptr n) { (void)n; return 1; } int eglInitialize(u32 y, int *a, int *b) { (void)y; if (a) *a = 1; if (b) *b = 4; return 1; } int eglTerminate(u32 y) { (void)y; return 1; } u32 eglGetError(void) { return 0x3000; }
int eglChooseConfig(u32 y, const int *a, u32 *c, int n, int *o) { (void)y; (void)a; if (c && n > 0) c[0] = 1; *o = 1; return 1; }
u32 eglCreateContext(u32 y, u32 c, u32 s, const int *a) { (void)y; (void)c; (void)s; (void)a; return 0x100 + ids++; } int eglDestroyContext(u32 y, u32 c) { (void)y; (void)c; return 1; }
u32 eglCreateWindowSurface(u32 y, u32 c, u32 w, const int *a) { (void)y; (void)c; (void)w; (void)a; return 0x200; } int eglDestroySurface(u32 y, u32 s) { (void)y; (void)s; return 1; }
int eglMakeCurrent(u32 y, u32 a, u32 b, u32 c) { (void)y; (void)a; (void)b; (void)c; return 1; }
int eglQuerySurface(u32 y, u32 s, int n, int *o) { (void)y; (void)s; *o = n == 0x3057 ? (int)wide : n == 0x3056 ? (int)high : 0; return 1; }
int eglSwapBuffers(u32 y, u32 s) { u32 m[2]; (void)y; m[0] = ++swaps; m[1] = (u32)(usnow() / 1000); put(G_SWAP, s, m, 8); return 1; }
int display_init(void **a, void **b) { if (a) *a = (void *)1; if (b) *b = (void *)1; return 1; } void display_deinit(void *a, void *b) { (void)a; (void)b; }
int display_create_window(void *y, void *c, int w, int h, int id, void **win, void **kd) { (void)y; (void)c; wide = w; high = h; if (win) *win = (void *)id; if (kd) *kd = (void *)1; { u32 m[3] = { w, h, id }; put(G_LOG, 0, m, 12); } return 1; }
void display_destroy_window(void *w) { (void)w; }

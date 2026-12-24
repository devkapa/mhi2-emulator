// Draws the pictures the HMI made in the emulator: replays the OpenGL ES 2 calls its stand-in screen (guest/Screen.java, guest/Tape.java)
// wrote to the output partition, off screen, with the Mac's own OpenGL, and saves them as PNG files.
//   glreplay <tape> <output prefix> [every n-th frame, 0 = last one only]
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#define MAXW 1920
#define MAXH 1080
static int W = 1280, H = 640;                            // from the tape
#define MAXID 65536
static const uint8_t *p, *end;
static uint32_t u32(void) { uint32_t v = 0; if (p + 4 <= end) memcpy(&v, p, 4); p += 4; return v; }
static uint16_t u16(void) { uint16_t v = 0; if (p + 2 <= end) memcpy(&v, p, 2); p += 2; return v; }
typedef struct { char t; int i; float f; double d; const uint8_t *b; uint32_t n; } arg;
typedef struct { char name[48], sig[24]; int op; unsigned count, errs; } fn;
static fn F[1024];

static GLuint obj[MAXID];                                   // shaders and programs: guest name -> host name
typedef struct { int prog, loc; char name[96]; GLint host; } uni; static uni U[8192]; static int nu;
static int cur;                                             // guest program in use
static uint8_t *client[32];
typedef struct { int id; CGLContextObj c; GLuint fbo, tex, rb; int prog; } ctx; static ctx C[64]; static int nc; static ctx *now;
static int badshader;

static GLint loc(int l) { if (l < 0) return -1; for (int i = 0; i < nu; i++) if (U[i].prog == cur && U[i].loc == l) return U[i].host; return -1; }

static void context(int id) {
  if (now && now->id == id) return;
  for (int i = 0; i < nc; i++) if (C[i].id == id) { now = &C[i]; CGLSetCurrentContext(now->c); cur = now->prog; return; }
  if (nc == 64) return;
  CGLPixelFormatAttribute a[] = { kCGLPFAColorSize, 24, kCGLPFAAlphaSize, 8, kCGLPFAAllowOfflineRenderers, 0 }; CGLPixelFormatObj f; GLint n;
  now = &C[nc]; now->id = id; CGLChoosePixelFormat(a, &f, &n);
  if (CGLCreateContext(f, nc ? C[0].c : 0, &now->c)) { fprintf(stderr, "no OpenGL context\n"); exit(2); }
  nc++; CGLSetCurrentContext(now->c); cur = 0;
  now->tex = now->rb = 60000 + nc; // the guest numbers its own objects from 1
  glBindTexture(GL_TEXTURE_2D, now->tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glBindTexture(GL_TEXTURE_2D, 0);
  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, now->rb); glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, 0x88F0 /* depth24 stencil8 */, W, H); glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, 0);
  now->fbo = 60000 + nc; glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, now->fbo);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, now->tex, 0);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, now->rb); glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, now->rb);
  if (glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) != GL_FRAMEBUFFER_COMPLETE_EXT) fprintf(stderr, "window buffer incomplete\n");
  glViewport(0, 0, W, H); glScissor(0, 0, W, H); glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  glEnable(GL_POINT_SPRITE); glEnable(GL_VERTEX_PROGRAM_POINT_SIZE);
}

static void chunk(FILE *o, const char *t, const uint8_t *d, uint32_t n) { uint8_t b[4] = { n >> 24, n >> 16, n >> 8, n }; fwrite(b, 1, 4, o); fwrite(t, 1, 4, o); if (n) fwrite(d, 1, n, o); uint32_t c = crc32(crc32(0, (const Bytef *)t, 4), d, n); if (!n) c = crc32(0, (const Bytef *)t, 4); uint8_t e[4] = { c >> 24, c >> 16, c >> 8, c }; fwrite(e, 1, 4, o); }
static int png(const char *f, const uint8_t *rgba) {        // opaque: the car shows this layer over black
  static uint8_t raw[MAXH * (MAXW * 3 + 1)], z[MAXH * (MAXW * 3 + 1) + 4096]; uLongf zn = sizeof z; int used = 0;
  for (int y = 0; y < H; y++) { uint8_t *r = raw + y * (W * 3 + 1); *r++ = 0; const uint8_t *s = rgba + (H - 1 - y) * W * 4; for (int x = 0; x < W; x++, s += 4) { *r++ = s[0]; *r++ = s[1]; *r++ = s[2]; used += s[0] || s[1] || s[2]; } }
  compress2(z, &zn, raw, H * (W * 3 + 1), 6); FILE *o = fopen(f, "wb"); if (!o) { perror(f); return 0; }
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, o); uint8_t h[13] = { 0, 0, W >> 8, W & 255, 0, 0, H >> 8, H & 255, 8, 2, 0, 0, 0 }; chunk(o, "IHDR", h, 13); chunk(o, "IDAT", z, (uint32_t)zn); chunk(o, "IEND", h, 0); fclose(o); return used; }

static void source(GLuint s, const uint8_t *b, uint32_t n) { // GLSL ES -> GLSL 1.20: no precision words
  static const char pre[] = "#version 120\n#define lowp\n#define mediump\n#define highp\n"; char *t = malloc(n + sizeof pre + 1); size_t k = sizeof pre - 1; memcpy(t, pre, k);
  for (uint32_t i = 0; i < n;) { if (!memcmp(b + i, "precision ", n - i < 10 ? n - i : 10) || (n - i > 8 && !memcmp(b + i, "#version", 8))) { while (i < n && b[i] != '\n' && b[i] != ';') i++; if (i < n && b[i] == ';') i++; continue; } t[k++] = b[i++]; }
  t[k] = 0; const char *q = t; glShaderSource(s, 1, &q, 0); free(t); }

enum { NONE, SWAP, SURFACE, ATTRIB, UNIFORM,
#define X(n) n##_,
#define CALLS X(glCreateProgram) X(glCreateShader) X(glShaderSource) X(glCompileShader) X(glAttachShader) X(glBindAttribLocation) X(glLinkProgram) X(glUseProgram) X(glValidateProgram) X(glDeleteProgram) X(glDeleteShader) \
 X(glActiveTexture) X(glBindBuffer) X(glBindFramebufferEXT) X(glBindRenderbufferEXT) X(glBindTexture) X(glBlendColor) X(glBlendEquation) X(glBlendEquationSeparate) X(glBlendFunc) X(glBlendFuncSeparate) X(glBufferData) X(glBufferSubData) \
 X(glClear) X(glClearColor) X(glClearDepth) X(glClearStencil) X(glColorMask) X(glCompressedTexSubImage2D) X(glCompressedTexImage2D) X(glCullFace) X(glDeleteBuffers) X(glDeleteFramebuffersEXT) X(glDeleteRenderbuffersEXT) X(glDeleteTextures) X(glDepthFunc) X(glDepthMask) X(glDepthRange) \
 X(glDisable) X(glEnable) X(glDisableVertexAttribArray) X(glEnableVertexAttribArray) X(glDrawArrays) X(glDrawElements) X(glFramebufferRenderbufferEXT) X(glFramebufferTexture2DEXT) X(glFrontFace) X(glGenerateMipmapEXT) X(glLineWidth) X(glPixelStorei) X(glRenderbufferStorageEXT) X(glScissor) \
 X(glStencilFunc) X(glStencilMask) X(glStencilOp) X(glTexImage2D) X(glTexSubImage2D) X(glTexParameterf) X(glTexParameteri) X(glUniform1f) X(glUniform2f) X(glUniform3f) X(glUniform4f) X(glUniform1i) X(glUniform2i) X(glUniform3i) X(glUniform4i) X(glUniform1fv) X(glUniform2fv) X(glUniform3fv) X(glUniform4fv) X(glUniform1iv) \
 X(glUniformMatrix2fv) X(glUniformMatrix3fv) X(glUniformMatrix4fv) X(glVertexAttrib1f) X(glVertexAttrib2f) X(glVertexAttrib3f) X(glVertexAttrib4f) X(glVertexAttribPointer) X(glViewport)
CALLS
#undef X
};
static const struct { const char *n; int op; } OPS[] = { { "emuSwap", SWAP }, { "emuSurface", SURFACE }, { "emuAttrib", ATTRIB }, { "emuUniform", UNIFORM },
#define X(n) { #n, n##_ },
CALLS
};
static GLint internal(GLint f) { return f == 0x80E1 /* BGRA */ ? GL_RGBA : f; }

static void run(int op, arg *a) {
#define I(k) a[k].i
#define f(k) a[k].f
#define PTR(k) (a[k].t == 'B' ? (const void *)a[k].b : a[k].t == 'l' || a[k].t == 'i' ? (const void *)(intptr_t)a[k].i : 0)
#define FV(k) ((const GLfloat *)a[k].b)
#define E1(x) case x##_: x(I(0)); break;
#define E2(x) case x##_: x(I(0), I(1)); break;
#define E4(x) case x##_: x(I(0), I(1), I(2), I(3)); break;
  switch (op) {
  case ATTRIB: glBindAttribLocation(obj[I(0) & 65535], I(2), (const char *)a[1].b); break;
  case UNIFORM: if (nu < 8192) { U[nu].prog = I(0); U[nu].loc = I(2); snprintf(U[nu].name, sizeof U[nu].name, "%.*s", (int)a[1].n, a[1].b); U[nu++].host = -1; } break;
  case glCreateProgram_: obj[I(0) & 65535] = glCreateProgram(); break;
  case glCreateShader_: obj[I(1) & 65535] = glCreateShader(I(0)); break;
  case glShaderSource_: source(obj[I(0) & 65535], a[1].b, a[1].n); break;
  case glCompileShader_: { GLuint s = obj[I(0) & 65535]; GLint ok; glCompileShader(s); glGetShaderiv(s, GL_COMPILE_STATUS, &ok); if (!ok) { char l[2000] = ""; glGetShaderInfoLog(s, sizeof l, 0, l); if (badshader++ < 4) fprintf(stderr, "shader %d: %s\n", I(0), l); } break; }
  case glAttachShader_: glAttachShader(obj[I(0) & 65535], obj[I(1) & 65535]); break;
  case glBindAttribLocation_: break; // the ATTRIB records carry the final numbers
  case glLinkProgram_: { GLuint q = obj[I(0) & 65535]; GLint ok; glLinkProgram(q); glGetProgramiv(q, GL_LINK_STATUS, &ok); if (!ok) { char l[2000] = ""; glGetProgramInfoLog(q, sizeof l, 0, l); if (badshader++ < 4) fprintf(stderr, "program %d: %s\n", I(0), l); } for (int i = 0; i < nu; i++) if (U[i].prog == I(0)) U[i].host = glGetUniformLocation(q, U[i].name); break; }
  case glUseProgram_: cur = now->prog = I(0); glUseProgram(obj[I(0) & 65535]); break;
  case glValidateProgram_: case glDeleteProgram_: case glDeleteShader_: break;
  case glDeleteBuffers_: glDeleteBuffers(I(0), (const GLuint *)a[1].b); break;
  case glDeleteFramebuffersEXT_: glDeleteFramebuffersEXT(I(0), (const GLuint *)a[1].b); break;
  case glDeleteRenderbuffersEXT_: glDeleteRenderbuffersEXT(I(0), (const GLuint *)a[1].b); break;
  case glDeleteTextures_: glDeleteTextures(I(0), (const GLuint *)a[1].b); break;
  case glBindFramebufferEXT_: glBindFramebufferEXT(I(0), I(1) ? (GLuint)I(1) : now->fbo); break;
  E1(glActiveTexture) E2(glBindBuffer) E2(glBindRenderbufferEXT) E2(glBindTexture) E1(glBlendEquation) E2(glBlendEquationSeparate) E2(glBlendFunc) E4(glBlendFuncSeparate) E1(glClear) E1(glClearStencil) E4(glColorMask) E1(glCullFace) E1(glDepthFunc) E1(glDepthMask)
  E1(glDisable) E1(glDisableVertexAttribArray) E1(glEnableVertexAttribArray) E4(glFramebufferRenderbufferEXT) E1(glFrontFace) E1(glGenerateMipmapEXT) E2(glPixelStorei) E4(glScissor) E1(glStencilMask) E4(glViewport)
  case glEnable_: glEnable(I(0)); break;
  case glBlendColor_: glBlendColor(f(0), f(1), f(2), f(3)); break;
  case glClearColor_: glClearColor(f(0), f(1), f(2), f(3)); break;
  case glClearDepth_: glClearDepth(a[0].d); break;
  case glDepthRange_: glDepthRange(a[0].d, a[1].d); break;
  case glLineWidth_: glLineWidth(f(0)); break;
  case glBufferData_: glBufferData(I(0), I(1), a[2].t == 'B' && a[2].n >= (uint32_t)I(1) ? a[2].b : 0, I(3)); if (a[2].t == 'B' && a[2].n < (uint32_t)I(1)) glBufferSubData(I(0), 0, a[2].n, a[2].b); break;
  case glBufferSubData_: glBufferSubData(I(0), I(1), a[3].n < (uint32_t)I(2) ? (int)a[3].n : I(2), a[3].b); break;
  case glRenderbufferStorageEXT_: glRenderbufferStorageEXT(I(0), I(1) == 0x8D48 ? 0x88F0 : I(1) == 0x8D62 ? GL_RGB8 : I(1), I(2), I(3)); break;
  case glFramebufferTexture2DEXT_: glFramebufferTexture2DEXT(I(0), I(1), I(2), I(3), I(4)); break;
  case glStencilFunc_: glStencilFunc(I(0), I(1), I(2)); break;
  case glStencilOp_: glStencilOp(I(0), I(1), I(2)); break;
  case glTexParameterf_: glTexParameterf(I(0), I(1), f(2)); break;
  case glTexParameteri_: glTexParameteri(I(0), I(1), I(2)); break;
  case glTexImage2D_: glTexImage2D(I(0), I(1), internal(I(2)), I(3), I(4), I(5), I(6), I(7), PTR(8)); break;
  case glTexSubImage2D_: glTexSubImage2D(I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), PTR(8)); break;
  case glCompressedTexSubImage2D_: glCompressedTexSubImage2D(I(0), I(1), I(2), I(3), I(4), I(5), I(6), I(7), PTR(8)); break;
  case glCompressedTexImage2D_: glCompressedTexImage2D(I(0), I(1), I(2), I(3), I(4), I(5), I(6), PTR(7)); break;
  case glUniform1f_: glUniform1f(loc(I(0)), f(1)); break;
  case glUniform2f_: glUniform2f(loc(I(0)), f(1), f(2)); break;
  case glUniform3f_: glUniform3f(loc(I(0)), f(1), f(2), f(3)); break;
  case glUniform4f_: glUniform4f(loc(I(0)), f(1), f(2), f(3), f(4)); break;
  case glUniform1i_: glUniform1i(loc(I(0)), I(1)); break;
  case glUniform2i_: glUniform2i(loc(I(0)), I(1), I(2)); break;
  case glUniform3i_: glUniform3i(loc(I(0)), I(1), I(2), I(3)); break;
  case glUniform4i_: glUniform4i(loc(I(0)), I(1), I(2), I(3), I(4)); break;
  case glUniform1fv_: glUniform1fv(loc(I(0)), I(1), FV(2)); break;
  case glUniform2fv_: glUniform2fv(loc(I(0)), I(1), FV(2)); break;
  case glUniform3fv_: glUniform3fv(loc(I(0)), I(1), FV(2)); break;
  case glUniform4fv_: glUniform4fv(loc(I(0)), I(1), FV(2)); break;
  case glUniform1iv_: glUniform1iv(loc(I(0)), I(1), (const GLint *)a[2].b); break;
  case glUniformMatrix2fv_: glUniformMatrix2fv(loc(I(0)), I(1), I(2), FV(3)); break;
  case glUniformMatrix3fv_: glUniformMatrix3fv(loc(I(0)), I(1), I(2), FV(3)); break;
  case glUniformMatrix4fv_: glUniformMatrix4fv(loc(I(0)), I(1), I(2), FV(3)); break;
  case glVertexAttrib1f_: glVertexAttrib1f(I(0), f(1)); break;
  case glVertexAttrib2f_: glVertexAttrib2f(I(0), f(1), f(2)); break;
  case glVertexAttrib3f_: glVertexAttrib3f(I(0), f(1), f(2), f(3)); break;
  case glVertexAttrib4f_: glVertexAttrib4f(I(0), f(1), f(2), f(3), f(4)); break;
  case glVertexAttribPointer_: { const void *q = PTR(5); if (a[5].t == 'B') { uint8_t **c = &client[I(0) & 31]; *c = realloc(*c, a[5].n + 64); memcpy(*c, a[5].b, a[5].n); q = *c; glBindBuffer(GL_ARRAY_BUFFER, 0); } glVertexAttribPointer(I(0), I(1), I(2), I(3), I(4), q); break; }
  case glDrawArrays_: glDrawArrays(I(0), I(1), I(2)); break;
  case glDrawElements_: glDrawElements(I(0), I(1), I(2), PTR(3)); break;
  }
}

int main(int c, char **v) {
  if (c < 3) { fprintf(stderr, "glreplay <tape> <output prefix> [every n-th frame]\n"); return 1; }
  FILE *in = fopen(v[1], "rb"); if (!in) { perror(v[1]); return 1; } fseek(in, 0, SEEK_END); long n = ftell(in); rewind(in); uint8_t *b = malloc(n + 16); fread(b, 1, n, in); memset(b + n, 0, 16); p = b; end = b + n;
  if (u32() != 0x45504154) { fprintf(stderr, "not a tape\n"); return 1; }
  int every = c > 3 ? atoi(v[3]) : 0, frames = 0, last = 0; static uint8_t px[MAXW * MAXH * 4], keep[MAXW * MAXH * 4]; unsigned long calls = 0;
  while (p + 2 <= end) {
    int id = u16(); if (!id) break;
    if (id == 0xffff) { fn *q = &F[u16() & 1023]; uint32_t l = u32(); snprintf(q->name, sizeof q->name, "%.*s", (int)l, p); p += l; l = u32(); snprintf(q->sig, sizeof q->sig, "%.*s", (int)l, p); p += l; q->op = NONE; for (size_t i = 0; i < sizeof OPS / sizeof *OPS; i++) if (!strcmp(OPS[i].n, q->name)) q->op = OPS[i].op; continue; }
    fn *q = &F[id & 1023]; int cx = u32(); arg a[24]; memset(a, 0, sizeof a); static char names[24][256];
    for (int i = 0; q->sig[i]; i++) { a[i].t = q->sig[i]; switch (q->sig[i]) {
      case 'i': case 'z': a[i].i = u32(); a[i].f = a[i].i; break; case 'f': { uint32_t w = u32(); memcpy(&a[i].f, &w, 4); break; }
      case 'd': case 'l': { uint64_t w = u32(); w |= (uint64_t)u32() << 32; memcpy(&a[i].d, &w, 8); a[i].i = (int)w; break; }
      case 's': a[i].n = u32(); a[i].b = p; p += a[i].n; if (a[i].n < 256) { memcpy(names[i], a[i].b, a[i].n); names[i][a[i].n] = 0; if (q->op == ATTRIB) a[i].b = (uint8_t *)names[i]; } break;
      case 'I': case 'F': a[i].n = u32() * 4; a[i].b = p; p += a[i].n; break; case 'B': a[i].n = u32(); a[i].b = p; p += a[i].n; break; } if (p > end) break; }
    if (p > end) break;
    calls++; q->count++;
    if (q->op == SURFACE) { if (!now && a[1].i > 0 && a[1].i <= MAXW && a[2].i > 0 && a[2].i <= MAXH) W = a[1].i, H = a[2].i; continue; }
    if (q->op == SWAP) { if (!now) continue; frames++; GLint was; glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &was); glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, now->fbo); glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px); glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, was);
      if (every && frames % every == 0 && memcmp(px, keep, W * H * 4)) { char f[1024]; snprintf(f, sizeof f, "%s-%04d-%03ds.png", v[2], frames, a[1].i / 1000); png(f, px); memcpy(keep, px, sizeof px); } last = frames; continue; }
    context(cx); run(q->op, a); GLenum e = glGetError(); if (e) { if (!q->errs++) fprintf(stderr, "%s(%s): error %x at call %lu\n", q->name, q->sig, e, calls); }
  }
  char f[1024]; snprintf(f, sizeof f, "%s-last.png", v[2]); int used = last ? png(f, px) : 0;
  for (int i = 0; i < 1024; i++) if (F[i].name[0] && F[i].op == NONE) printf("not replayed: %s x%u\n", F[i].name, F[i].count);
  printf("%lu calls, %d frames, last picture %d%% drawn, %d shader errors\n", calls, frames, used * 100 / (W * H), badshader); return 0; }

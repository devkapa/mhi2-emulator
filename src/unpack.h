// Takes the four images the emulator needs straight out of a downloaded update package: .7z (LZMA, LZMA2 or stored), .zip, and either of them
// cut into parts (.001, .002, ...). Everything else in the package is passed over; each image is compared with the package's own check sum.
// Container formats: 7zFormat.txt and lzma-specification.txt of the LZMA SDK (public domain), APPNOTE.TXT for zip. The code is our own.
#include <setjmp.h>
#ifdef _WIN32
#include <direct.h>
#define fseeko _fseeki64
#define ftello _ftelli64
#endif
#define UNPACK_SAY "Unpack it with 7-Zip and choose the folder instead."
typedef struct { FILE *f[100]; uint64_t at[101]; int n; uint64_t pos, left; uint8_t b[1 << 18], *p, *e; } src; // the package, its parts as one file
static jmp_buf ujb; static char uwhy[900];
#define UFAIL(...) (snprintf(uwhy, sizeof uwhy, __VA_ARGS__), longjmp(ujb, 1))
#define DAMAGED() UFAIL("The package is damaged or was not downloaded completely. Download it again.")
typedef struct chunk { struct chunk *next; max_align_t pad; } chunk; static chunk *umem; // all given back after the job
static void *room(size_t n) { chunk *c = calloc(1, sizeof(chunk) + n); if (!c) UFAIL("Not enough memory to unpack the package."); c->next = umem; umem = c; return c + 1; }

static uint32_t crct[256];
static uint32_t crc(uint32_t c, const uint8_t *p, size_t n) { if (!crct[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v >> 1 ^ (0xedb88320 & -(v & 1)); crct[i] = v; } c = ~c; while (n--) c = c >> 8 ^ crct[(uint8_t)(c ^ *p++)]; return ~c; }

static int src_open(src *s, const char *name) {
  size_t l = strlen(name); int parts = l > 4 && !strcmp(name + l - 4, ".001"); char f[2100]; snprintf(f, sizeof f, "%s", name);
  for (s->n = 0; s->n < 100; s->n++) { if (parts) snprintf(f + l - 3, sizeof f - l + 3, "%03d", s->n + 1); else if (s->n) break; FILE *x = fopen(f, "rb"); if (!x) break; fseeko(x, 0, SEEK_END); s->f[s->n] = x; s->at[s->n + 1] = s->at[s->n] + ftello(x); }
  return s->n ? 0 : -1; }
static void src_close(src *s) { while (s->n) fclose(s->f[--s->n]); }
static uint64_t src_size(src *s) { return s->at[s->n]; }
static void src_at(src *s, uint64_t pos, uint64_t n) { if (pos > src_size(s) || n > src_size(s) - pos) DAMAGED(); s->pos = pos; s->left = n; s->p = s->e = s->b; }
static int src_fill(src *s) { if (!s->left) return 0; int i = 0; while (s->pos >= s->at[i + 1]) i++; uint64_t n = s->at[i + 1] - s->pos; if (n > s->left) n = s->left; if (n > sizeof s->b) n = sizeof s->b;
  fseeko(s->f[i], s->pos - s->at[i], SEEK_SET); if (fread(s->b, 1, n, s->f[i]) != n) UFAIL("The package cannot be read."); s->pos += n; s->left -= n; s->p = s->b; s->e = s->b + n; return 1; }
static inline int gb(src *s) { if (s->p == s->e && !src_fill(s)) DAMAGED(); return *s->p++; }

// ---- where unpacked bytes go: memory, or the wanted files of a run of files
typedef struct { char *name; uint64_t size, off; uint32_t crc, sum; int hascrc, folder, want; char *to; } item;
typedef struct { uint8_t *mem; item *it; int n, i; uint64_t at, end; FILE *f; } sink;
static uint64_t udone, uall; static void (*usay)(int percent);
static FILE *uopen; // closed after a failure
static void sink_put(sink *k, const uint8_t *b, size_t n) {
  if (k->mem) { if (n > k->end - k->at) DAMAGED(); memcpy(k->mem + k->at, b, n); k->at += n; return; }
  static int last; udone += n; int pc = uall ? (int)(udone * 100 / uall) : 0; if (pc != last && usay) usay(last = pc > 99 ? 99 : pc);
  while (n) { while (k->i < k->n && k->at >= k->it[k->i].off + k->it[k->i].size) k->i++; if (k->i == k->n) { k->at += n; return; }
    item *t = &k->it[k->i]; uint64_t r = t->off + t->size - k->at; size_t m = n < r ? n : (size_t)r;
    if (t->want) { if (k->at == t->off && !(k->f = uopen = fopen(t->to, "wb"))) UFAIL("Cannot write %s", t->to); t->sum = crc(t->sum, b, m); if (fwrite(b, 1, m, k->f) != m) UFAIL("Cannot write %s. Is the disk full? About 1.5 GB are needed.", t->to);
      if (m == r) { uopen = 0; if (fclose(k->f)) UFAIL("Cannot write %s. Is the disk full? About 1.5 GB are needed.", t->to); if (t->hascrc && t->sum != t->crc) DAMAGED(); t->want = 2; } }
    b += m; n -= m; k->at += m; } }

// ---- LZMA and LZMA2. The dictionary is a ring; full turns of it go to the sink.
typedef struct { src *s; sink *k; uint8_t *d; size_t dz, dp, flushed; uint64_t total, base, stop; uint32_t range, code, rep[4]; int state, lc, lp, pb;
  uint16_t ismatch[12][16], isrep[12], isg0[12], isg1[12], isg2[12], is0l[12][16], slot[4][64], spec[128], align[16], len[2][2 + 16 * 8 * 2 + 256], *lit; } lz;
static void lz_flush(lz *z) { if (z->dp > z->flushed) sink_put(z->k, z->d + z->flushed, z->dp - z->flushed); z->flushed = z->dp; if (z->dp == z->dz) z->dp = z->flushed = 0; }
static inline void lz_out(lz *z, int c) { z->d[z->dp++] = c; z->total++; if (z->dp == z->dz) lz_flush(z); }
static inline int lz_back(lz *z, uint32_t dist) { return z->d[z->dp > dist ? z->dp - dist - 1 : z->dp + z->dz - dist - 1]; }
static void lz_reset(lz *z) { for (uint16_t *p = &z->ismatch[0][0]; p < (uint16_t *)&z->lit; p++) *p = 1024; for (size_t i = 0, n = (size_t)0x300 << (z->lc + z->lp); i < n; i++) z->lit[i] = 1024; z->state = 0; memset(z->rep, 0, sizeof z->rep); }
static void lz_rc(lz *z) { if (gb(z->s)) DAMAGED(); z->code = 0; z->range = ~0u; for (int i = 0; i < 4; i++) z->code = z->code << 8 | gb(z->s); }
static inline void lz_norm(lz *z) { if (z->range < 1u << 24) { z->range <<= 8; z->code = z->code << 8 | gb(z->s); } }
static inline int lz_bit(lz *z, uint16_t *p) { uint32_t b = (z->range >> 11) * *p; int r; if (z->code < b) { z->range = b; *p += (2048 - *p) >> 5; r = 0; } else { z->range -= b; z->code -= b; *p -= *p >> 5; r = 1; } lz_norm(z); return r; }
static inline uint32_t lz_tree(lz *z, uint16_t *p, int n) { uint32_t m = 1; for (int i = 0; i < n; i++) m = m << 1 | lz_bit(z, p + m); return m - (1u << n); }
static inline uint32_t lz_rtree(lz *z, uint16_t *p, int n) { uint32_t m = 1, v = 0; for (int i = 0; i < n; i++) { int b = lz_bit(z, p + m); m = m << 1 | b; v |= (uint32_t)b << i; } return v; }
static int lz_len(lz *z, uint16_t *p, int ps) { if (!lz_bit(z, p)) return 2 + lz_tree(z, p + 2 + ps * 8, 3); if (!lz_bit(z, p + 1)) return 10 + lz_tree(z, p + 2 + 128 + ps * 8, 3); return 18 + lz_tree(z, p + 2 + 256, 8); }
static void lz_run(lz *z, uint64_t to) { // decodes until <to> bytes exist in all, or the end mark
  while (z->total < to) { uint64_t at = z->total - z->base; int ps = at & ((1 << z->pb) - 1), n; uint32_t dist;
    if (!lz_bit(z, &z->ismatch[z->state][ps])) { int prev = at ? lz_back(z, 0) : 0; uint16_t *p = z->lit + (size_t)0x300 * (((at & ((1 << z->lp) - 1)) << z->lc) + (prev >> (8 - z->lc))); uint32_t m = 1;
      if (z->state >= 7) { if (z->rep[0] >= at || z->rep[0] >= z->dz) DAMAGED(); uint32_t c = lz_back(z, z->rep[0]); do { int mb = c >> 7 & 1, b; c <<= 1; b = lz_bit(z, p + ((1 + mb) << 8) + m); m = m << 1 | b; if (mb != b) break; } while (m < 256); }
      while (m < 256) m = m << 1 | lz_bit(z, p + m); lz_out(z, m); z->state = z->state < 4 ? 0 : z->state < 10 ? z->state - 3 : z->state - 6; continue; }
    if (lz_bit(z, &z->isrep[z->state])) { if (!at) DAMAGED();
      if (!lz_bit(z, &z->isg0[z->state])) { if (!lz_bit(z, &z->is0l[z->state][ps])) { z->state = z->state < 7 ? 9 : 11; if (z->rep[0] >= at || z->rep[0] >= z->dz) DAMAGED(); lz_out(z, lz_back(z, z->rep[0])); continue; } }
      else { if (!lz_bit(z, &z->isg1[z->state])) dist = z->rep[1]; else { if (!lz_bit(z, &z->isg2[z->state])) dist = z->rep[2]; else { dist = z->rep[3]; z->rep[3] = z->rep[2]; } z->rep[2] = z->rep[1]; } z->rep[1] = z->rep[0]; z->rep[0] = dist; }
      n = lz_len(z, z->len[1], ps); z->state = z->state < 7 ? 8 : 11; }
    else { z->rep[3] = z->rep[2]; z->rep[2] = z->rep[1]; z->rep[1] = z->rep[0]; n = lz_len(z, z->len[0], ps); z->state = z->state < 7 ? 7 : 10;
      uint32_t s = lz_tree(z, z->slot[n < 6 ? n - 2 : 3], 6); dist = s; if (s >= 4) { int k = (s >> 1) - 1; dist = (2 | (s & 1)) << k; if (s < 14) dist += lz_rtree(z, z->spec + dist - s, k); else { uint32_t v = 0; for (int i = 0; i < k - 4; i++) { z->range >>= 1; z->code -= z->range; uint32_t t = 0u - (z->code >> 31); z->code += z->range & t; v = (v << 1) + t + 1; lz_norm(z); } dist += (v << 4) + lz_rtree(z, z->align, 4); } }
      if (dist == ~0u) return; z->rep[0] = dist; }
    if (z->rep[0] >= at || z->rep[0] >= z->dz) DAMAGED(); if ((uint64_t)n > to - z->total) { if (to != z->stop) DAMAGED(); n = (int)(to - z->total); } while (n--) lz_out(z, lz_back(z, z->rep[0])); } }

static uint8_t *udic;
static void lz_props(lz *z, int p) { if (p >= 225) DAMAGED(); z->lc = p % 9; z->lp = p / 9 % 5; z->pb = p / 45; }
// one coder: <n> packed bytes at <pos> -> the first <stop> of <size> bytes in the sink
static void decode(src *s, uint64_t pos, uint64_t n, uint64_t method, const uint8_t *prop, int np, uint64_t size, uint64_t stop, sink *k) {
  src_at(s, pos, n); if (method == 0) { if (n < stop) DAMAGED(); while (stop) { if (s->p == s->e && !src_fill(s)) DAMAGED(); size_t m = s->e - s->p; if (m > stop) m = (size_t)stop; sink_put(k, s->p, m); s->p += m; stop -= m; } return; }
  lz *z = room(sizeof *z); z->lit = room((size_t)0x300 * 2 << 12); z->s = s; z->k = k; uint64_t dz;
  if (method == 0x030101) { if (np < 5) DAMAGED(); lz_props(z, prop[0]); dz = le(prop + 1, 4); } else { if (np < 1 || prop[0] > 40) DAMAGED(); dz = prop[0] == 40 ? 0xffffffffu : (uint64_t)(2 | (prop[0] & 1)) << (prop[0] / 2 + 11); }
  if (dz > size) dz = size; if (dz < 4096) dz = 4096; z->dz = (size_t)dz; if (z->dz != dz || !(z->d = udic = malloc(z->dz))) UFAIL("Not enough memory to unpack the package (%u MB are needed). " UNPACK_SAY, (unsigned)(dz >> 20));
  if (method == 0x030101) { z->stop = stop; lz_reset(z); lz_rc(z); lz_run(z, stop); }
  else for (int fresh = 1, props = 0; z->total < stop;) { int c = gb(s); if (!c) break; if (c == 1 || c >= 0xe0) { fresh = 0; z->base = z->total; } else if (fresh) DAMAGED();
      if (c < 3) { uint32_t m = gb(s) << 8; m += gb(s) + 1; while (m--) lz_out(z, gb(s)); continue; } if (c < 0x80) DAMAGED();
      uint32_t un = (c & 31) << 16; un |= gb(s) << 8; un += gb(s) + 1; gb(s); gb(s); int r = c >> 5 & 3; if (r >= 2) { lz_props(z, gb(s)); if (z->lc + z->lp > 4) DAMAGED(); props = 1; } if (!props) DAMAGED(); if (r) lz_reset(z); lz_rc(z); uint64_t to = z->total + un; lz_run(z, to); if (z->total != to) DAMAGED(); }
  if (z->total < stop) DAMAGED(); lz_flush(z); free(udic); udic = 0; }

// ---- 7z headers
typedef struct { const uint8_t *p, *e; } rd;
static int r1(rd *r) { if (r->p >= r->e) DAMAGED(); return *r->p++; }
static uint64_t rn(rd *r) { int f = r1(r), m = 0x80; uint64_t v = 0; for (int i = 0; i < 8; i++, m >>= 1) { if (!(f & m)) return v + ((uint64_t)(f & (m - 1)) << 8 * i); v |= (uint64_t)r1(r) << 8 * i; } return v; }
static uint32_t rcount(rd *r, uint64_t max) { uint64_t n = rn(r); if (n > max) DAMAGED(); return (uint32_t)n; }
static uint8_t *rbits(rd *r, uint32_t n, int all) { uint8_t *b = room(n + 1); if (all && r1(r)) { memset(b, 1, n); return b; } int v = 0, m = 0; for (uint32_t i = 0; i < n; i++, m >>= 1) { if (!m) { v = r1(r); m = 0x80; } b[i] = !!(v & m); } return b; }
typedef struct { uint64_t method, size, pos, n; const uint8_t *prop; int np, plain, hascrc; uint32_t crc, files, pack; } fold;
typedef struct { fold *f; uint32_t n; uint64_t *sz; uint32_t *cr; uint8_t *has; uint32_t subs; } streams;
static void digests(rd *r, uint32_t n, uint8_t **has, uint32_t **c) { *has = rbits(r, n, 1); *c = room(4 * (size_t)n); for (uint32_t i = 0; i < n; i++) if ((*has)[i]) { if (r->e - r->p < 4) DAMAGED(); (*c)[i] = le(r->p, 4); r->p += 4; } }
static void rstreams(rd *r, streams *S) { uint64_t pos = 0, *ps = 0; uint32_t np = 0; uint8_t *h; uint32_t *c; int id; memset(S, 0, sizeof *S);
  while ((id = r1(r))) { if (id == 6) { pos = 32 + rn(r); np = rcount(r, 1 << 20); ps = room(8 * (size_t)(np + 1)); while ((id = r1(r))) { if (id == 9) for (uint32_t i = 0; i < np; i++) ps[i] = rn(r); else if (id == 10) digests(r, np, &h, &c); else DAMAGED(); } }
    else if (id == 7) { if (r1(r) != 11) DAMAGED(); S->n = rcount(r, 1 << 20); if (r1(r)) DAMAGED(); S->f = room(S->n * sizeof(fold)); uint32_t *outs = room(4 * (size_t)(S->n + 1)), pk = 0;
      for (uint32_t i = 0; i < S->n; i++) { fold *f = &S->f[i]; uint32_t nc = rcount(r, 32), in = 0, out = 0; if (!nc) DAMAGED(); f->pack = pk; f->plain = nc == 1;
        for (uint32_t k = 0; k < nc; k++) { int g = r1(r), l = g & 15; uint64_t m = 0; if (g & 0x80) DAMAGED(); while (l--) m = m << 8 | r1(r); if (g & 16) { in += rcount(r, 32); out += rcount(r, 32); f->plain = 0; } else in++, out++; if (m == 0x06f10701) f->plain = -1; else if (f->plain == 1) f->method = m; if (g & 32) { uint32_t z = rcount(r, 1 << 16); if ((uint64_t)(r->e - r->p) < z) DAMAGED(); f->prop = r->p; f->np = z; r->p += z; } }
        if (!out || in + 1 < out) DAMAGED(); for (uint32_t k = 0; k + 1 < out; k++) rn(r), rn(r); uint32_t p = in - (out - 1); if (p > 1) for (uint32_t k = 0; k < p; k++) rn(r); pk += p; outs[i] = out; }
      if (r1(r) != 12) DAMAGED(); for (uint32_t i = 0; i < S->n; i++) for (uint32_t k = 0; k < outs[i]; k++) S->f[i].size = rn(r); // only right for plain folders, the only ones read
      if (pk > np) DAMAGED(); for (uint32_t i = 0, k = 0; i < S->n; i++) { uint32_t to = i + 1 < S->n ? S->f[i + 1].pack : pk; S->f[i].pos = pos; S->f[i].n = k < np ? ps[k] : 0; for (; k < to; k++) pos += ps[k]; S->f[i].files = 1; }
      while ((id = r1(r))) { if (id != 10) DAMAGED(); digests(r, S->n, &h, &c); for (uint32_t i = 0; i < S->n; i++) S->f[i].hascrc = h[i], S->f[i].crc = c[i]; } }
    else if (id == 8) { id = r1(r); if (id == 13) { for (uint32_t i = 0; i < S->n; i++) S->f[i].files = rcount(r, 1 << 22); id = r1(r); } uint64_t t = 0; for (uint32_t i = 0; i < S->n; i++) t += S->f[i].files; if (t > 1 << 22) DAMAGED(); S->subs = (uint32_t)t;
      S->sz = room(8 * (size_t)(t + 1)); S->cr = room(4 * (size_t)(t + 1)); S->has = room(t + 1); uint32_t q = 0, unknown = 0;
      for (uint32_t i = 0; i < S->n; i++) { uint64_t sum = 0; for (uint32_t k = 0; k < S->f[i].files; k++, q++) { if (k + 1 < S->f[i].files) { if (id != 9) DAMAGED(); sum += S->sz[q] = rn(r); } else { if (sum > S->f[i].size && S->f[i].plain) DAMAGED(); S->sz[q] = S->f[i].size - sum; } } if (!(S->f[i].files == 1 && S->f[i].hascrc)) unknown += S->f[i].files; }
      if (id == 9) id = r1(r); if (id == 10) { digests(r, unknown, &h, &c); uint32_t u = 0; q = 0; for (uint32_t i = 0; i < S->n; i++) for (uint32_t k = 0; k < S->f[i].files; k++, q++) if (S->f[i].files == 1 && S->f[i].hascrc) S->has[q] = 1, S->cr[q] = S->f[i].crc; else { S->has[q] = h[u]; S->cr[q] = c[u++]; } id = r1(r); }
      else { q = 0; for (uint32_t i = 0; i < S->n; i++) for (uint32_t k = 0; k < S->f[i].files; k++, q++) if (S->f[i].files == 1 && S->f[i].hascrc) S->has[q] = 1, S->cr[q] = S->f[i].crc; }
      if (id) DAMAGED(); }
    else DAMAGED(); }
  if (!S->sz) { S->subs = S->n; S->sz = room(8 * (size_t)(S->n + 1)); S->cr = room(4 * (size_t)(S->n + 1)); S->has = room(S->n + 1); for (uint32_t i = 0; i < S->n; i++) S->sz[i] = S->f[i].size, S->cr[i] = S->f[i].crc, S->has[i] = S->f[i].hascrc; } }
static void plain(const fold *f) { if (f->plain < 0) UFAIL("The package is protected with a password. " UNPACK_SAY); if (f->plain != 1 || (f->method != 0 && f->method != 0x21 && f->method != 0x030101)) UFAIL("The package is packed with a method this program does not know. " UNPACK_SAY); }

static item *list7z(src *s, uint32_t *count, fold **folds) { uint8_t h[32]; src_at(s, 0, 32); for (int i = 0; i < 32; i++) h[i] = gb(s); if (crc(0, h + 12, 20) != le(h + 8, 4)) DAMAGED();
  uint64_t off = le(h + 12, 4) | (uint64_t)le(h + 16, 4) << 32, n = le(h + 20, 4) | (uint64_t)le(h + 24, 4) << 32; if (!n || n > 1u << 28) DAMAGED(); if (off > src_size(s) || n + 32 > src_size(s) - off) DAMAGED();
  uint8_t *b = room(n); src_at(s, 32 + off, n); for (uint64_t i = 0; i < n; i++) b[i] = gb(s); if (crc(0, b, n) != le(h + 28, 4)) DAMAGED(); rd r = { b, b + n }; streams S; int id;
  while ((id = r1(&r)) == 23) { rstreams(&r, &S); if (S.n != 1) DAMAGED(); fold *f = S.f; plain(f); if (!f->size || f->size > 1u << 28) DAMAGED(); sink k = { room(f->size), 0, 0, 0, 0, f->size }; decode(s, f->pos, f->n, f->method, f->prop, f->np, f->size, f->size, &k); if (f->hascrc && crc(0, k.mem, f->size) != f->crc) DAMAGED(); r.p = k.mem; r.e = k.mem + f->size; }
  if (id != 1) DAMAGED(); memset(&S, 0, sizeof S); id = r1(&r); if (id == 2) { while ((id = r1(&r))) { uint64_t z = rn(&r); if ((uint64_t)(r.e - r.p) < z) DAMAGED(); r.p += z; } id = r1(&r); } if (id == 3) { streams A; rstreams(&r, &A); id = r1(&r); } if (id == 4) { rstreams(&r, &S); id = r1(&r); } if (id != 5) DAMAGED();
  uint32_t nf = rcount(&r, 1 << 22); item *it = room((size_t)(nf + 1) * sizeof *it); uint8_t *empty = 0;
  while ((id = r1(&r))) { uint64_t z = rn(&r); if ((uint64_t)(r.e - r.p) < z) DAMAGED(); rd q = { r.p, r.p + z }; r.p += z; if (id == 14) empty = rbits(&q, nf, 0);
    if (id == 17) { if (r1(&q)) DAMAGED(); char *t = room(z + 1); for (uint32_t i = 0; i < nf; i++) { it[i].name = t; for (;;) { int c = r1(&q); c |= r1(&q) << 8; *t++ = c == '\\' ? '/' : c < 128 ? c : '?'; if (!c) break; } } } }
  uint32_t q = 0, f = 0, k = 0; uint64_t o = 0; for (uint32_t i = 0; i < nf; i++) { if (!it[i].name) it[i].name = ""; it[i].folder = -1; if (empty && empty[i]) continue; while (f < S.n && k == S.f[f].files) f++, k = 0, o = 0; if (f == S.n || q >= S.subs) DAMAGED(); it[i].folder = f; it[i].off = o; it[i].size = S.sz[q]; it[i].crc = S.cr[q]; it[i].hascrc = S.has[q]; o += S.sz[q++]; k++; }
  *count = nf; *folds = S.f; return it; }

// ---- zip: the list at its end
static uint64_t le8(const uint8_t *p) { return le(p, 4) | (uint64_t)le(p + 4, 4) << 32; }
static uint8_t *grab(src *s, uint64_t pos, size_t n) { uint8_t *b = room(n); src_at(s, pos, n); for (size_t i = 0; i < n; i++) b[i] = gb(s); return b; }
static item *listzip(src *s, uint32_t *count, uint8_t **methods) { uint64_t all = src_size(s); size_t n = all < 66000 ? (size_t)all : 66000; uint8_t *t = grab(s, all - n, n); long i = (long)n - 22; while (i >= 0 && le(t + i, 4) != 0x06054b50) i--; if (i < 0) DAMAGED();
  uint64_t c = le(t + i + 10, 2), z = le(t + i + 12, 4), at = le(t + i + 16, 4); if (i >= 20 && le(t + i - 20, 4) == 0x07064b50) { uint8_t *e = grab(s, le8(t + i - 12), 56); if (le(e, 4) != 0x06064b50) DAMAGED(); c = le8(e + 32); z = le8(e + 40); at = le8(e + 48); }
  if (c > 1 << 22 || z > 1u << 28) DAMAGED(); uint8_t *d = grab(s, at, (size_t)z), *e = d + z; item *it = room((size_t)(c + 1) * sizeof *it); *methods = room((size_t)c + 1);
  for (uint32_t k = 0; k < c; k++) { if (e - d < 46 || le(d, 4) != 0x02014b50) DAMAGED(); uint32_t nl = le(d + 28, 2), xl = le(d + 30, 2), cl = le(d + 32, 2); if ((uint32_t)(e - d) - 46 < nl + xl + cl) DAMAGED(); uint64_t pk = le(d + 20, 4), un = le(d + 24, 4), of = le(d + 42, 4);
    for (uint8_t *x = d + 46 + nl, *xe = x + xl; xe - x >= 4;) { uint32_t l = le(x + 2, 2); uint8_t *v = x + 4, *ve = v + l; if (ve > xe) break; if (le(x, 2) == 1) { if (un == ~0u && ve - v >= 8) un = le8(v), v += 8; if (pk == ~0u && ve - v >= 8) pk = le8(v), v += 8; if (of == ~0u && ve - v >= 8) of = le8(v); } x = ve; }
    char *nm = room(nl + 1); memcpy(nm, d + 46, nl); for (char *q = nm; *q; q++) if (*q == '\\') *q = '/'; it[k].name = nm; it[k].size = un; it[k].off = of; it[k].crc = le(d + 16, 4); it[k].hascrc = 1; it[k].folder = (int)k; (*methods)[k] = le(d + 8, 2) & 1 ? 255 : le(d + 10, 2) > 250 ? 250 : le(d + 10, 2); d += 46 + nl + xl + cl; (void)pk; }
  *count = (uint32_t)c; return it; }
static src *isrc; static sink *isink; // the deflate decoder of prep.h reads and writes through these
static int inf_more(inf *s) { if (isrc->p == isrc->e && !src_fill(isrc)) return 0; s->p = isrc->p; s->e = isrc->e; isrc->p = isrc->e; return 1; }
static void inf_flush(inf *s, size_t keep) { size_t n = s->n > keep ? s->n - keep : 0; sink_put(isink, s->o, n); memmove(s->o, s->o + n, s->n - n); s->n -= n; }

// ---- which files: .../<part>/<number>/default/<image>, those below MMX2 first, then the lowest number
static const char *UP[4][2] = { { "app", "app.img" }, { "efs-sys", "efs-system.img" }, { "mifs-stage1", "mifs-stage1.img" }, { "mifs-stage2", "mifs-stage2.img" } };
static int same(const char *a, const char *b, size_t n) { while (n--) { int x = *a++, y = *b++; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return 0; } return 1; }
static long rank(const char *n, const char *part, const char *img) { char t[60]; size_t l = strlen(n), k = snprintf(t, sizeof t, "/default/%s", img), p = strlen(part); if (l < k || !same(n + l - k, t, k)) return -1; const char *e = n + l - k, *q = e; while (q > n && q[-1] >= '0' && q[-1] <= '9') q--; if (q == e || e - q > 6 || q - n < (long)p + 1 || q[-1] != '/') return -1; long num = strtol(q, 0, 10); q -= p + 1; if (!same(q, part, p) || (q > n && q[-1] != '/')) return -1;
  int mmx2 = q == n || (q - n >= 5 && same(q - 5, "MMX2/", 5) && (q - n == 5 || q[-6] == '/')); return num + (mmx2 ? 0 : 1000000); }
static void mkdirs(char *f) { for (char *q = f + 1; *q; q++) if (*q == '/') { *q = 0;
#ifdef _WIN32
  _wmkdir(wide(f));
#else
  mkdir(f, 0755);
#endif
  *q = '/'; } }
// 0 and <to>/<part>/0/default/<image>, or -1 with the reason in <why>
static int unpack(const char *pkg, const char *to, void (*say)(int)) {
  src *s = calloc(1, sizeof *s); volatile int r = -1; umem = 0; udic = 0; uopen = 0; udone = uall = 0; usay = say; if (!s) return no("not enough memory");
  if (src_open(s, pkg)) { free(s); return no("cannot read %s", pkg); }
  if (!setjmp(ujb)) { uint8_t h[8] = { 0 }; if (src_size(s) < 32) DAMAGED(); src_at(s, 0, 8); for (int i = 0; i < 8; i++) h[i] = gb(s); int z7 = !memcmp(h, "7z\xbc\xaf\x27\x1c", 6), zip = !memcmp(h, "PK\3\4", 4); uint32_t n = 0; fold *F = 0; uint8_t *M = 0; item *it;
    if (!memcmp(h, "Rar!", 4)) UFAIL("This is a RAR package, which this program cannot open. " UNPACK_SAY); if (!z7 && !zip) UFAIL("This file is not a .7z or .zip package. Choose the update as you downloaded it, or the folder of an unpacked one.");
    it = z7 ? list7z(s, &n, &F) : listzip(s, &n, &M); int best[4];
    for (int p = 0; p < 4; p++) { long b = -1; for (uint32_t i = 0; i < n; i++) { long v = it[i].folder < 0 ? -1 : rank(it[i].name, UP[p][0], UP[p][1]); if (v >= 0 && (b < 0 || v < b)) b = v, best[p] = i; }
      if (b < 0) UFAIL("The package has no %s/<number>/default/%s, so it is not a complete MHI2 (MIB2 High) update for this emulator. Map, other radios' and small patch packages do not work.", UP[p][0], UP[p][1]); item *t = &it[best[p]]; t->want = 1; t->to = room(2100); snprintf(t->to, 2100, "%s/%s/0/default/%s", to, UP[p][0], UP[p][1]); mkdirs(t->to); }
    if (z7) { for (int pass = 0; pass < 2; pass++) for (uint32_t i = 0; i < n;) { int f = it[i].folder; if (f < 0) { i++; continue; } uint64_t stop = 0; uint32_t j = i; for (; j < n && (it[j].folder == f || it[j].folder < 0); j++) if (it[j].want && it[j].folder == f) stop = it[j].off + it[j].size; if (stop && !pass) { plain(&F[f]); uall += stop; }
          if (stop && pass) { sink k = { 0, it + i, (int)(j - i) }; decode(s, F[f].pos, F[f].n, F[f].method, F[f].prop, F[f].np, F[f].size, stop, &k); } i = j; } }
    else { for (int p = 0; p < 4; p++) uall += it[best[p]].size; for (int p = 0; p < 4; p++) { item *t = &it[best[p]]; uint8_t *l = grab(s, t->off, 30); if (le(l, 4) != 0x04034b50) DAMAGED(); uint64_t at = t->off + 30 + le(l + 26, 2) + le(l + 28, 2); t->off = 0; sink k = { 0, t, 1 }; int m = M[best[p]]; if (m == 255) UFAIL("The package is protected with a password. " UNPACK_SAY);
        if (m == 0) decode(s, at, t->size, 0, 0, 0, t->size, t->size, &k); else if (m == 8) { src_at(s, at, src_size(s) - at); isrc = s; isink = &k; inf q; memset(&q, 0, sizeof q); q.more = inf_more; q.flush = inf_flush; q.o = room(q.room = 1 << 20); deflated(&q); if (q.bad) DAMAGED(); inf_flush(&q, 0); } else UFAIL("The package is packed with a method this program does not know. " UNPACK_SAY); } }
    for (int p = 0; p < 4; p++) if (it[best[p]].want != 2) DAMAGED(); r = 0; }
  else { no("%s", uwhy); if (uopen) fclose(uopen); uopen = 0; }
  free(udic); udic = 0; while (umem) { chunk *c = umem; umem = c->next; free(c); } src_close(s); free(s); return r; }

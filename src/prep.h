// What emu.sh does with tools/*.py before a start, for the program with the window: unpack the unit's two start images,
// put the emulator's start script into the first one, pack the guest's files. Reads the user's own firmware copy, changes nothing in it.
#include "lzo.h"
typedef struct { uint8_t *b; size_t n; } buf;
static char why[1400]; // the reason a step failed, for the window
static int no(const char *f, ...) { va_list a; va_start(a, f); vsnprintf(why, sizeof why, f, a); va_end(a); return -1; }
static buf slurp(const char *f) { buf r = { 0, 0 }; FILE *x = fopen(f, "rb"); if (!x) return r; fseek(x, 0, SEEK_END); long n = ftell(x); rewind(x); if (n < 0 || !(r.b = calloc(1, n + 1))) { fclose(x); return r; } r.n = fread(r.b, 1, n, x); fclose(x); return r; }
static int spit(const char *f, const void *b, size_t n) { char t[2100]; snprintf(t, sizeof t, "%s.part", f); FILE *x = fopen(t, "wb"); if (!x) return no("cannot write %s", t); size_t k = fwrite(b, 1, n, x); if (fclose(x) || k != n) return no("cannot write %s (disk full?)", t);
#ifdef _WIN32
  return MoveFileExW(wide(t), wide(f), MOVEFILE_REPLACE_EXISTING) ? 0 : no("cannot write %s", f);
#else
  return rename(t, f) ? no("cannot write %s", f) : 0;
#endif
}

// ---- zlib stream -> memory (RFC 1950/1951)
// <more> and <flush>, when set, make it work in pieces: the next input, and the output except its last 32 KB (unpack.h)
typedef struct inf { const uint8_t *p, *e; uint32_t v; int k, bad; uint8_t *o; size_t n, room; int (*more)(struct inf *); void (*flush)(struct inf *, size_t); } inf;
static int bits(inf *s, int n) { while (s->k < n) { if (s->p == s->e && !(s->more && s->more(s))) { s->bad = 1; return 0; } s->v |= (uint32_t)*s->p++ << s->k; s->k += 8; } int r = s->v & ((1u << n) - 1); s->v >>= n; s->k -= n; return r; }
typedef struct { uint16_t count[16], sym[288]; } huff;
static void table(huff *h, const uint8_t *len, int n) { uint16_t at[16]; memset(h, 0, sizeof *h); for (int i = 0; i < n; i++) h->count[len[i]]++; h->count[0] = 0; at[1] = 0; for (int i = 1; i < 15; i++) at[i + 1] = at[i] + h->count[i]; for (int i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = i; }
static int symbol(inf *s, const huff *h) { int code = 0, first = 0, at = 0; for (int l = 1; l < 16; l++) { code |= bits(s, 1); int c = h->count[l]; if (code - c < first) return h->sym[at + code - first]; at += c; first = (first + c) << 1; code <<= 1; if (s->bad) return -1; } s->bad = 1; return -1; }
static void outbyte(inf *s, int c) { if (s->n == s->room && s->flush) s->flush(s, 32768); if (s->n == s->room) { uint8_t *b = realloc(s->o, s->room = s->room ? s->room * 2 : 1 << 20); if (!b) { s->bad = 1; s->room = s->n; return; } s->o = b; } s->o[s->n++] = c; }
static void deflated(inf *z) {
  static const uint16_t lb[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, db[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
  static const uint8_t lx[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 }, dx[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 }, ord[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
  inf s = *z; int last = 0;
  while (!last && !s.bad) { last = bits(&s, 1); int t = bits(&s, 2); uint8_t len[320]; huff L, D;
    if (t == 0) { s.v = 0; s.k = 0; int l = bits(&s, 16); bits(&s, 16); while (l-- && !s.bad) outbyte(&s, bits(&s, 8)); continue; }
    if (t == 3) { s.bad = 1; break; }
    if (t == 1) { for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; table(&L, len, 288); memset(len, 5, 30); table(&D, len, 30); }
    else { int nl = bits(&s, 5) + 257, nd = bits(&s, 5) + 1, nc = bits(&s, 4) + 4; memset(len, 0, sizeof len); for (int i = 0; i < nc; i++) len[ord[i]] = bits(&s, 3); table(&L, len, 19); if (nl > 286) { s.bad = 1; break; }
      for (int i = 0; i < nl + nd && !s.bad;) { int c = symbol(&s, &L), v = 0, r; if (c < 16) { len[i++] = c; continue; } if (c == 16) { if (!i) { s.bad = 1; break; } v = len[i - 1]; r = 3 + bits(&s, 2); } else r = c == 17 ? 3 + bits(&s, 3) : 11 + bits(&s, 7); if (i + r > nl + nd) { s.bad = 1; break; } while (r--) len[i++] = v; }
      if (s.bad) break; huff l2; table(&l2, len, nl); table(&D, len + nl, nd); L = l2; }
    for (;;) { int c = symbol(&s, &L); if (s.bad || c == 256) break; if (c < 256) { outbyte(&s, c); continue; } c -= 257; if (c > 28) { s.bad = 1; break; } int l = lb[c] + bits(&s, lx[c]), d = symbol(&s, &D); if (s.bad || d < 0 || d > 29) { s.bad = 1; break; } size_t o = db[d] + bits(&s, dx[d]); if (o > s.n) { s.bad = 1; break; } while (l-- && !s.bad) outbyte(&s, s.o[s.n - o]); } }
  *z = s; }
static buf inflate(const uint8_t *p, size_t n) {
  buf none = { 0, 0 }; if (n < 6 || (p[0] & 15) != 8 || (p[0] << 8 | p[1]) % 31) return none; inf s; memset(&s, 0, sizeof s); s.p = p + 2; s.e = p + n; deflated(&s); if (s.bad) { free(s.o); return none; }
  uint32_t a = 1, b = 0; for (size_t i = 0; i < s.n; i++) { a = (a + s.o[i]) % 65521; b = (b + a) % 65521; } s.p -= s.k / 8; if (s.e - s.p < 4 || (b << 16 | a) != ((uint32_t)s.p[0] << 24 | s.p[1] << 16 | s.p[2] << 8 | s.p[3])) { free(s.o); return none; }
  buf r = { s.o, s.n }; return r; }

static uint32_t le(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }

// ---- second stage: LZOZ -> plain image file; returns its size
static long stage2(const char *from, const char *to) {
  buf s = slurp(from); if (!s.b) return no("cannot read %s", from); if (s.n < 0x800 || memcmp(s.b, "LZOZ", 4)) { free(s.b); return no("%s is not a second-stage image this program knows", from); }
  uint32_t bs = le(s.b + 4, 4); if (!bs || bs > 1u << 26) return no("%s is damaged", from);
  size_t room = (size_t)bs * 510 < 1u << 29 ? (size_t)bs * 510 : 1u << 29, at = 0x800, n = 0; uint8_t *o = malloc(room); if (!o) return no("not enough memory");
  for (int k = 2; k < 512; k++) { uint32_t z = le(s.b + 4 * k, 4); if (!z) break; long r = at + z > s.n || n + bs > room ? -1 : lzo1z(s.b + at, s.b + at + z, o + n, bs); if (r < 0) { free(o); free(s.b); return no("%s is damaged (block %d)", from, k - 2); } n += r; at += (z + 512) & ~511u; }
  int e = spit(to, o, n); free(o); free(s.b); return e ? -1 : (long)n; }

// ---- first stage: unpacked, with usr/sbin/startup.sh replaced in place
static int stage1(const char *from, const char *to, const char *script) {
  buf s = slurp(from); if (!s.b) return no("cannot read %s", from); buf d = s.n > 0x800 ? inflate(s.b + 0x800, s.n - 0x800) : s; free(s.b); if (!d.b || s.n <= 0x800) return no("%s is not a first-stage image this program knows", from);
  size_t H, L = strlen(script); int done = 0; for (H = 0; H + 64 < d.n; H += 4) { if (memcmp(d.b + H, "imagefs", 7)) continue; uint32_t n = le(d.b + H + 8, 4), ds = le(d.b + H + 12, 4), dir = le(d.b + H + 16, 4); if (dir < ds && ds <= n && n <= d.n - H) break; }
  if (H + 64 >= d.n) return no("no image file system in %s", from);
  for (uint8_t *p = d.b + H + le(d.b + H + 16, 4), *e = d.b + H + le(d.b + H + 12, 4); p + 32 < e;) { uint32_t z = le(p, 2); if (!z) break; if (z > 32 && (le(p + 8, 4) & 0xf000) == 0x8000 && !strncmp((char *)p + 32, "usr/sbin/startup.sh", z - 32)) { uint32_t off = le(p + 24, 4), sz = le(p + 28, 4); if (L > ((sz + 0xfff) & ~0xfffu) || H + off + L > d.n) return no("the start script does not fit"); memcpy(d.b + H + off, script, L); for (int i = 0; i < 4; i++) p[28 + i] = L >> 8 * i; done = 1; } p += z; }
  if (!done) return no("%s has no start script", from); int r = spit(to, d.b, d.n); free(d.b); return r; }

// ---- script and files for the guest: sectors 0..63 the script, then the files; the script copies them out with dd
typedef struct { char *head; size_t hn; uint8_t *data; size_t dn; } pack;
static void add(pack *p, const char *name, const void *b, size_t n) { size_t k = (n + 511) / 512; if (!n) return; const char *x = strrchr(name, '.'); int text = x && (!strcmp(x, ".properties") || !strcmp(x, ".sh") || !strcmp(x, ".play"));
  if (!p->head) p->hn = snprintf(p->head = malloc(4096), 4096, "mkf(){ dd if=/dev/mnand0t200 of=$1 bs=512 skip=$2 count=$3 2>/dev/null; }\n"); p->hn += snprintf(p->head + p->hn, 4096 - p->hn, "mkf %s %u %u\n", name, (unsigned)(64 + p->dn / 512), (unsigned)k);
  p->data = realloc(p->data, p->dn + k * 512); memset(p->data + p->dn, text ? '\n' : 0, k * 512); memcpy(p->data + p->dn, b, n); p->dn += k * 512; }
static int seal(pack *p, const char *script, const char *to) { size_t l = strlen(script), n = 32768 + p->dn; if (p->hn + l + 7 > 32768) return no("the guest script is too long"); uint8_t *o = malloc(n); memset(o, '\n', 32768); if (p->hn) memcpy(o, p->head, p->hn); memcpy(o + p->hn, script, l); memcpy(o + p->hn + l, "\nexit\n", 6); if (p->dn) memcpy(o + 32768, p->data, p->dn); int r = spit(to, o, n); free(o); free(p->head); free(p->data); return r; }

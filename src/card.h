// An SD card made from a folder of this computer (FAT32, in memory, partition type 12 = /dev/mnand0t12 in the unit), and back again: what the
// unit wrote to it is saved to another folder. The folder the card is made from is only read.
#include <dirent.h>
#ifdef _WIN32
#define mkdir(p, m) _wmkdir(wide(p))
#endif
static uint8_t *card; static uint32_t card0, cardn; // sectors
static char cardsrc[1500];
#define CFS 32u // reserved sectors
static uint32_t cfat, cclus, cnext; // sectors of one FAT, clusters, next free cluster
static uint8_t *cl(uint32_t c) { return card + ((uint64_t)CFS + 2 * cfat + (uint64_t)(c - 2) * 8) * 512; }
static uint32_t *fat1(void) { return (uint32_t *)(card + CFS * 512); }
static uint32_t chain(uint32_t n) { if (cnext + n > cclus + 2) return 0; uint32_t f = cnext; for (uint32_t i = 0; i < n; i++) fat1()[cnext + i] = i + 1 < n ? cnext + i + 1 : 0x0fffffff; cnext += n; return f; }
typedef struct { uint8_t *b; size_t n, room; } bag;
static void bput(bag *b, const void *p, size_t n) { if (b->n + n > b->room) b->b = realloc(b->b, b->room = (b->n + n) * 2); memcpy(b->b + b->n, p, n); b->n += n; }
static int to16(const char *s, uint16_t *w) { int n = 0; while (*s && n < 255) { uint32_t c = (uint8_t)*s++; int k = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0; if (k) c &= 0x3f >> k; while (k-- && (*s & 0xc0) == 0x80) c = c << 6 | (*s++ & 0x3f); w[n++] = c > 0xffff ? '_' : c; } w[n] = 0; return n; }
static void entry(bag *d, const char *name, int dir, uint32_t c, uint32_t size) { // long name entries, then a short one with a number for a name
  static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 }; uint8_t e[32], s[12]; char t[16]; uint16_t w[260]; int n = to16(name, w); static uint32_t id;
  const char *x = strrchr(name, '.'); snprintf(t, sizeof t, "%08X", ++id); memcpy(s, t, 8); memset(s + 8, ' ', 3); if (x && x != name) for (int i = 0; i < 3 && x[1 + i]; i++) { int k = (uint8_t)x[1 + i]; s[8 + i] = k >= 'a' && k <= 'z' ? k - 32 : k < 128 && k > 32 ? k : '_'; }
  uint8_t sum = 0; for (int i = 0; i < 11; i++) sum = (sum << 7 | sum >> 1) + s[i];
  for (int k = (n + 12) / 13; k > 0; k--) { memset(e, 0, 32); e[0] = k | (k == (n + 12) / 13 ? 0x40 : 0); e[11] = 15; e[13] = sum; for (int i = 0; i < 13; i++) { int q = (k - 1) * 13 + i; uint16_t v = q < n ? w[q] : q == n ? 0 : 0xffff; e[at[i]] = v; e[at[i] + 1] = v >> 8; } bput(d, e, 32); }
  memset(e, 0, 32); memcpy(e, s, 11); e[11] = dir ? 0x10 : 0x20; e[16] = e[24] = 0x21; e[17] = e[25] = 0x4c; e[18] = 0x21; e[19] = 0x4c; e[20] = c >> 16; e[21] = c >> 24; e[26] = c; e[27] = c >> 8; memcpy(e + 28, &size, 4); bput(d, e, 32); }
static int isdir(const char *p) { DIR *d = opendir(p); if (!d) return 0; closedir(d); return 1; }
static uint64_t measure(const char *p) { uint64_t n = 4096; DIR *d = opendir(p); struct dirent *e; char q[2048]; if (!d) return 0; while ((e = readdir(d))) { if (e->d_name[0] == '.') continue; snprintf(q, sizeof q, "%s/%s", p, e->d_name); if (isdir(q)) n += measure(q); else { FILE *f = fopen(q, "rb"); if (f) { fseek(f, 0, SEEK_END); n += ((uint64_t)ftell(f) + 8191) & ~4095ull; fclose(f); } } } closedir(d); return n; }
static int fill(const char *p, uint32_t self, uint32_t up) { // writes a folder's files, then its directory; self 0 = the root
  bag b = { 0 }; DIR *d = opendir(p); struct dirent *e; char q[2048]; if (!d) return -1;
  if (up || self != 2) { uint8_t x[32]; for (int i = 0; i < 2; i++) { uint32_t c = i ? (up == 2 ? 0 : up) : self; memset(x, 0, 32); memset(x, ' ', 11); x[0] = '.'; if (i) x[1] = '.'; x[11] = 0x10; x[20] = c >> 16; x[21] = c >> 24; x[26] = c; x[27] = c >> 8; bput(&b, x, 32); } }
  while ((e = readdir(d))) { if (e->d_name[0] == '.') continue; snprintf(q, sizeof q, "%s/%s", p, e->d_name);
    if (isdir(q)) { uint32_t c = chain(1); if (!c || fill(q, c, self)) { closedir(d); return -1; } entry(&b, e->d_name, 1, c, 0); continue; }
    FILE *f = fopen(q, "rb"); if (!f) continue; fseek(f, 0, SEEK_END); uint32_t n = (uint32_t)ftell(f); rewind(f); uint32_t c = n ? chain((n + 4095) / 4096) : 0; if (n && !c) { fclose(f); closedir(d); return -1; } if (n && fread(cl(c), 1, n, f) != n) n = 0; fclose(f); entry(&b, e->d_name, 0, c, n); }
  closedir(d); uint32_t c = self; for (size_t o = 0; o < b.n; o += 4096) { if (o) { uint32_t m = chain(1); if (!m) return -1; fat1()[c] = m; c = m; } memcpy(cl(c), b.b + o, b.n - o < 4096 ? b.n - o : 4096); } free(b.b); return 0; }
static int card_make(const char *p) {
  if (!isdir(p)) return -1; uint64_t need = measure(p) + (128u << 20); if (need < 272u << 20) need = 272u << 20; if (need > 2000u << 20) return -1; cclus = (uint32_t)(need / 4096); cfat = (cclus + 2 + 127) / 128; cardn = CFS + 2 * cfat + cclus * 8; if (!(card = anon((size_t)cardn * 512))) return -1; snprintf(cardsrc, sizeof cardsrc, "%s", p);
  uint8_t *b = card; static const uint8_t h[] = { 0xeb, 0x58, 0x90, 'M', 'S', 'D', 'O', 'S', '5', '.', '0', 0, 2, 8, CFS, 0, 2 }; memcpy(b, h, sizeof h); b[21] = 0xf8; b[24] = 63; b[26] = 255; memcpy(b + 32, &cardn, 4); memcpy(b + 36, &cfat, 4); b[44] = 2; b[48] = 1; b[50] = 6; b[64] = 0x80; b[66] = 0x29; b[67] = 1; memcpy(b + 71, "EMUCARD    FAT32   ", 19); b[510] = 0x55; b[511] = 0xaa;
  fat1()[0] = 0x0ffffff8; fat1()[1] = 0x0fffffff; fat1()[2] = 0x0fffffff; cnext = 3; if (fill(p, 2, 0)) return -1;
  memcpy(b + 512, "RRaA", 4); memcpy(b + 512 + 484, "rrAa", 4); uint32_t fr = cclus + 2 - cnext; memcpy(b + 512 + 488, &fr, 4); memcpy(b + 512 + 492, &cnext, 4); b[1022] = 0x55; b[1023] = 0xaa; memcpy(b + 6 * 512, b, 1024); memcpy(card + (CFS + cfat) * 512, card + CFS * 512, (size_t)cfat * 512); return 0; }
static int card_file(const char *out, const char *rel, uint32_t c, uint32_t n) { // only what is new or differs from the source folder
  uint8_t *b = malloc(n + 1), *o; uint32_t k = 0; while (k < n && c >= 2 && c < cclus + 2) { uint32_t m = n - k < 4096 ? n - k : 4096; memcpy(b + k, cl(c), m); k += m; c = fat1()[c] & 0x0fffffff; } if (k < n) { free(b); return 0; }
  char p[4000]; snprintf(p, sizeof p, "%s/%s", cardsrc, rel); FILE *f = fopen(p, "rb"); int same = 0; if (f) { fseek(f, 0, SEEK_END); if ((uint32_t)ftell(f) == n) { rewind(f); o = malloc(n + 1); same = fread(o, 1, n, f) == n && !memcmp(o, b, n); free(o); } fclose(f); }
  if (!same) { snprintf(p, sizeof p, "%s/%s", out, rel); for (char *q = p + strlen(out) + 1; (q = strchr(q, '/')); q++) { *q = 0; mkdir(p, 0755); *q = '/'; } if ((f = fopen(p, "wb"))) { fwrite(b, 1, n, f); fclose(f); } } free(b); return !same; }
static int card_walk(const char *out, const char *rel, uint32_t c, int deep) {
  int count = 0, ln = 0; char lname[800] = ""; uint16_t w[270]; memset(w, 0, sizeof w); if (deep > 12) return 0;
  for (uint32_t guard = 0; c >= 2 && c < cclus + 2 && guard < 5000; guard++, c = fat1()[c] & 0x0fffffff) for (uint8_t *e = cl(c), *z = e + 4096; e < z; e += 32) { if (!e[0]) return count; if (e[0] == 0xe5) { ln = 0; continue; }
      if (e[11] == 15) { static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 }; int k = (e[0] & 31) - 1; if (e[0] & 0x40) { memset(w, 0, sizeof w); ln = 1; } if (k >= 0 && k < 20) for (int i = 0; i < 13; i++) w[k * 13 + i] = e[at[i]] | e[at[i] + 1] << 8; continue; }
      int n = 0; if (e[11] & 8 || e[0] == '.') { ln = 0; continue; }
      if (ln) for (int i = 0; i < 255 && w[i] && w[i] != 0xffff; i++) { uint32_t u = w[i]; if (u < 128) lname[n++] = u == '/' || u == '\\' || u == ':' ? '_' : u; else if (u < 0x800) { lname[n++] = 0xc0 | u >> 6; lname[n++] = 0x80 | (u & 63); } else { lname[n++] = 0xe0 | u >> 12; lname[n++] = 0x80 | (u >> 6 & 63); lname[n++] = 0x80 | (u & 63); } }
      else { for (int i = 0; i < 8 && e[i] != ' '; i++) lname[n++] = e[i]; if (e[8] != ' ') { lname[n++] = '.'; for (int i = 8; i < 11 && e[i] != ' '; i++) lname[n++] = e[i]; } for (int i = 0; i < n; i++) if (lname[i] >= 'A' && lname[i] <= 'Z') lname[i] += 32; else if (lname[i] == '/' || lname[i] == '\\') lname[i] = '_'; }
      lname[n] = 0; ln = 0; if (!n || !strcmp(lname, "..") ) continue; uint32_t f = e[20] << 16 | (uint32_t)e[21] << 24 | e[26] | e[27] << 8, sz; memcpy(&sz, e + 28, 4); char p[2400]; snprintf(p, sizeof p, "%s%s%s", rel, *rel ? "/" : "", lname);
      count += e[11] & 0x10 ? card_walk(out, p, f, deep + 1) : card_file(out, p, f, sz); }
  return count; }
static int card_save(const char *out) { if (!card) return 0; mkdir(out, 0755); return card_walk(out, "", 2, 0); } // number of files that were new or changed

// ---- what the unit writes to its own storage (/mnt/app), kept in a file so that it is still there after a restart
static uint8_t *dirty; static volatile uint32_t dirtyn, wrote; // one bit per sector; sectors; counts writes
static void unit_wrote(uint32_t s) { if (!dirty) return; if (!(dirty[s >> 3] >> (s & 7) & 1)) { dirty[s >> 3] |= 1 << (s & 7); dirtyn++; } wrote++; }
static int unit_load(const char *p, uint8_t *disk, uint64_t secs) { dirty = calloc(1, secs / 8 + 1); FILE *f = fopen(p, "rb"); uint32_t h[4], s; if (!f) return 0; if (fread(h, 1, 16, f) != 16 || h[0] != 0x314c564f || h[1] != (uint32_t)secs) { fclose(f); return -1; } // of another firmware
  while (fread(&s, 4, 1, f) == 1 && s < secs && fread(disk + (uint64_t)s * 512, 512, 1, f) == 1) unit_wrote(s); fclose(f); wrote = 0; return 0; }
static int unit_save(const char *p, const uint8_t *disk, uint64_t secs) { if (!dirty) return 0; char t[2100]; snprintf(t, sizeof t, "%s.part", p); FILE *f = fopen(t, "wb"); if (!f) return -1; uint32_t h[4] = { 0x314c564f, (uint32_t)secs, 0, 0 }; int ok = fwrite(h, 16, 1, f) == 1;
  for (uint32_t s = 0; s < secs && ok; s++) { if (!(s & 7) && !dirty[s >> 3]) { s += 7; continue; } if (dirty[s >> 3] >> (s & 7) & 1) ok = fwrite(&s, 4, 1, f) == 1 && fwrite(disk + (uint64_t)s * 512, 512, 1, f) == 1; } if (fclose(f) || !ok) return -1;
#ifdef _WIN32
  return MoveFileExW(wide(t), wide(p), MOVEFILE_REPLACE_EXISTING) ? 0 : -1; }
#undef mkdir
#else
  return rename(t, p); }
#endif

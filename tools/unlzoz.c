// Unpacks a second-stage image: 0x800 byte header ("LZOZ", block size, packed sizes), then LZO1Z blocks that start on 512 bytes.
//   unlzoz <image> <output>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long lzo1z(const uint8_t *i, const uint8_t *ie, uint8_t *o, long room) {
  uint8_t *o0 = o, *oe = o + room; long last = 0, n, off; unsigned t; int lits; // lits: literals copied just before (0, 1-3, or 4 = a long run)
#define NEED(x) do { if (ie - i < (long)(x)) return -1; } while (0)
#define LONGER(base) do { while (1) { NEED(1); if (*i) break; n += 255; i++; } n += (base) + *i++; } while (0)
#define LIT(x) do { long c_ = (x); if (c_ > ie - i || c_ > oe - o) return -1; memcpy(o, i, c_); o += c_; i += c_; } while (0)
  NEED(1); lits = 0;
  if (*i > 17) { n = *i++ - 17; LIT(n); lits = n < 4 ? (int)n : 4; }
  for (;;) {
    NEED(1); t = *i++;
    if (t >= 64) { NEED(1); off = t & 31; n = (t >> 5) + 1; if (off >= 28) off = last; else off = (off << 6) + (*i++ >> 2); off++; }
    else if (t >= 32) { n = t & 31; if (!n) LONGER(31); n += 2; NEED(2); off = (i[0] << 6) + (i[1] >> 2); i += 2; off++; }
    else if (t >= 16) { long far = (t & 8) << 11; n = t & 7; if (!n) LONGER(7); n += 2; NEED(2); far += (i[0] << 6) + (i[1] >> 2); i += 2; if (!far) return n == 3 ? o - o0 : -1; off = far + 0x4000; }
    else if (!lits) { n = t; if (!n) LONGER(15); LIT(n + 3); lits = 4; continue; }
    else { NEED(1); off = (t << 6) + (*i++ >> 2) + 1; n = 2; if (lits == 4) { off += 0x700; n = 3; } }
    last = off - 1;
    if (off > o - o0 || n > oe - o) return -1;
    while (n--) { *o = o[-off]; o++; }
    lits = i[-1] & 3; LIT(lits);
  }
}

int main(int c, char **v) {
  if (c != 3) { fprintf(stderr, "unlzoz <image> <output>\n"); return 2; }
  FILE *f = fopen(v[1], "rb"), *g; if (!f) { perror(v[1]); return 1; }
  static uint32_t h[512]; if (fread(h, 1, 0x800, f) != 0x800 || memcmp(h, "LZOZ", 4)) { fprintf(stderr, "%s: not an LZOZ image\n", v[1]); return 1; }
  uint32_t bs = h[1]; if (!bs || bs > 1u << 26 || !(g = fopen(v[2], "wb"))) return 1;
  uint8_t *in = malloc(2 * (size_t)bs), *out = malloc(bs); long at = 0x800, total = 0;
  for (int k = 2; k < 512 && h[k]; k++) {
    if (h[k] > 2 * bs || fseek(f, at, SEEK_SET) || fread(in, 1, h[k], f) != h[k]) { fprintf(stderr, "block %d is cut off\n", k - 2); return 1; }
    long n = lzo1z(in, in + h[k], out, bs); if (n < 0) { fprintf(stderr, "block %d is damaged\n", k - 2); return 1; }
    fwrite(out, 1, n, g); total += n; at += (h[k] + 512) & ~511u;
  }
  printf("%ld bytes\n", total); return fclose(g) != 0; }

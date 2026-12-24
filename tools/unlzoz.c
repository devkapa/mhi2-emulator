// Unpacks a second-stage image: 0x800 byte header ("LZOZ", block size, packed sizes), then LZO1Z blocks that start on 512 bytes.
//   unlzoz <image> <output>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/lzo.h"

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

// Emulator only: a resource manager for /dev/i2c8 with an invented authentication chip on it, where Apple's chip sits in the unit. Its
// "certificate" and "signature" are plain number patterns: no phone would accept them, they only let a program's own chip code run.
// Loaded into a program that does nothing else; it never returns to it.
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
extern void *dispatch_create(void); extern int resmgr_attach(void *, void *, const char *, int, u32, const void *, const void *, void *); extern void *dispatch_context_alloc(void *); extern void *dispatch_block(void *); extern int dispatch_handler(void *);
extern void iofunc_func_init(u32, u32 *, u32, u32 *); extern void iofunc_attr_init(void *, u32, void *, void *); extern int MsgReply(int, int, const void *, u32); extern long write(int, const void *, u32);
static u8 chal[128]; static u32 nchal, conn[16], io[48], attr[128], ra[16];
static int rd(u32 r, u8 *b, u32 n) { u32 i; for (i = 0; i < n; i++) b[i] = 0;
  if (r == 0x00) { if (n) b[0] = 3; if (n > 2) { b[1] = 1; b[2] = 2; } } else if (r == 0x04) { if (n > 2) b[2] = 2; } else if (r == 0x10) { if (n) b[0] = 0x10; } else if (r == 0x11) { if (n > 1) b[1] = 128; } else if (r == 0x30) { if (n > 1) { b[0] = 918 >> 8; b[1] = 918 & 255; } }
  else if (r == 0x12) for (i = 0; i < n; i++) b[i] = (u8)(chal[i % (nchal ? nchal : 1)] ^ (0xA5 + i));
  else if (r >= 0x31 && r < 0x39) for (i = 0; i < n; i++) { u32 o = (r - 0x31) * 128 + i; b[i] = o == 0 ? 0x30 : o == 1 ? 0x82 : (u8)(o * 13); }
  else return 5;
  return 0; }
static int ctl(int *ctp, u8 *m, void *ocb) { static u32 out[1200]; u32 cmd = *(u32 *)(m + 4), n, i; u8 *d = m + 16, *o = (u8 *)(out + 4); (void)ocb; out[0] = out[1] = out[2] = out[3] = 0;
  if (cmd == 0xC0140507u) { u32 sn = *(u32 *)(d + 8), rn = *(u32 *)(d + 12); if (rn > 1024 || sn < 1) { MsgReply(ctp[0], 22, 0, 0); return (int)0x80000000; } for (i = 0; i < 20; i++) o[i] = d[i]; i = (u32)rd(d[20], o + 20, rn); MsgReply(ctp[0], (int)i, out, i ? 0 : 36 + rn); return (int)0x80000000; }
  if ((cmd >> 8 & 255) == 5 && (cmd & 0x40000000u) == 0x40000000u) return 0;
  if ((cmd >> 8 & 255) == 5) { n = *(u32 *)(d + 8); if ((cmd & 255) == 5 && n > 1 && n < 1024 && d[16] == 0x20) { u8 *q = d + 17; nchal = n > 3 ? (u32)q[0] << 8 | q[1] : 0; if (nchal > 128) nchal = 128; for (i = 0; i < nchal; i++) chal[i] = q[2 + i]; } MsgReply(ctp[0], 0, out, 16); return (int)0x80000000; }
  return 25; }
__attribute__((constructor)) static void serve(void) { void *p = dispatch_create(), *c; iofunc_func_init(8, conn, 28, io); io[6] = (u32)(void *)ctl; iofunc_attr_init(attr, 0x21b6, 0, 0); ra[1] = 1; ra[2] = 4096;
  if (resmgr_attach(p, ra, "/dev/i2c8", 0, 0, conn, io, attr) < 0) { write(1, "[chip] not attached\n", 20); return; }
  c = dispatch_context_alloc(p); write(1, "[chip] ready\n", 13); for (;;) if ((c = dispatch_block(c))) dispatch_handler(c); else return; }

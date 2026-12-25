// 64-bit division for the two stand-ins (no compiler library needed)
typedef unsigned long long u64; typedef struct { u64 q, r; } qr;
__attribute__((visibility("hidden"))) u64 udiv64(u64 a, u64 b, u64 *r) { u64 q = 0, m = 0; for (int i = 63; i >= 0; i--) { m = m << 1 | (a >> i & 1); if (m >= b) { m -= b; q |= 1ull << i; } } *r = m; return q; }
__attribute__((naked, visibility("hidden"))) void __aeabi_uldivmod(void) { __asm__("push {r4, lr}\n sub sp, sp, #16\n add r4, sp, #8\n str r4, [sp]\n bl udiv64\n ldr r2, [sp, #8]\n ldr r3, [sp, #12]\n add sp, sp, #16\n pop {r4, pc}\n"); }
__attribute__((visibility("hidden"))) unsigned __aeabi_uidiv(unsigned a, unsigned b) { u64 r; return b ? (unsigned)udiv64(a, b, &r) : 0; }

// Emulator only, loaded into the unit's io-pkt-v6-hc before the unit's own network driver (devnp-mib-mmx.so): there is no PCI bus, so
// this answers the driver's three questions to it and says where the emulated card is (src/net.h). It also gives the interface the name
// of the unit's Wi-Fi interface, uap0, because programs under test ask for that one.
typedef unsigned char u8; typedef unsigned int u32;
extern void *memset(void *, int, u32); extern char *strcpy(char *, const char *);
int pci_attach(u32 flags) { (void)flags; return 3; }
__attribute__((used)) void *netcard_found(void *bus, u32 flags, int idx, u8 *i, u8 *dev) { (void)bus; (void)flags; if (idx) return 0;
  *(u32 *)(i + 104) = 0x7f001000; *(u32 *)(i + 108) = 0; *(u32 *)(i + 112) = 0x7f100000; *(u32 *)(i + 116) = 0; *(u32 *)(i + 152) = 0x1000; *(u32 *)(i + 156) = 0x10000;
  strcpy((char *)dev + 28, "uap0"); return i; }
__attribute__((naked)) void *pci_attach_device(void *bus __attribute__((unused)), u32 flags __attribute__((unused)), int idx __attribute__((unused)), void *info __attribute__((unused))) { __asm__("push {r4, lr}\n sub sp, sp, #8\n str r4, [sp]\n bl netcard_found\n add sp, sp, #8\n pop {r4, pc}"); } // r4: the driver's own record
int pci_detach_device(void *h) { (void)h; return 0; }

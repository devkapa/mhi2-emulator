// The emulator as one program with a window: a small web server on this computer only (127.0.0.1) shows app/page.html in the
// browser, takes the user's clicks there to the unit and sends its drawing back. Contains no firmware: the user names the
// update package as downloaded (.7z, .zip) or the folder of an unpacked one, which is only read. What it makes goes to the program's own data folder.
#define APP 1
#include "os.h"
#include "prep.h"
#include "unpack.h"
#include "assets.h" // made by tools/embed.py from app/page.html, guest/*.sh, car.properties and emu.jar
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif
#ifdef __APPLE__
#include <sys/mount.h>
#include <sys/param.h>
#endif
#ifdef _WIN32
#include <shellapi.h>
#include <shlobj.h>
#include <direct.h>
#include <commdlg.h>
#undef far
#undef near
typedef SOCKET sock; typedef int socklen; typedef int64_t ino;
#define shut(s) closesocket(s)
#define BAD INVALID_SOCKET
#else
typedef int sock; typedef socklen_t socklen;
#define shut(s) close(s)
#define BAD -1
#endif

// ---- what the engine needs from the program: console out, commands in, the tape's end
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char *lg; static size_t ln, lroom; static uint64_t lbase;     // the unit's messages; lbase = bytes already thrown away
static volatile uint32_t tapeok;                                       // bytes of drawing that are complete
static char state[16] = "idle", note[1500];
static uint8_t cq[65536]; static uint32_t ch_, ct_;                    // commands waiting for the unit
static char dir[1500];
static struct { char k[80], *v; } *mem; static int nmem, memdirty;     // what the HMI wants kept for its next start

static void logadd(const char *s, size_t n) {
  if (ln + n > lroom) { if (lroom >= 8u << 20) { size_t d = ln / 2; memmove(lg, lg + d, ln - d); ln -= d; lbase += d; } else lg = realloc(lg, lroom = lroom ? lroom * 2 : 1 << 16); }
  if (ln + n <= lroom) { memcpy(lg + ln, s, n); ln += n; } }
static void keep(char *l) { char *q = strchr(l, '='); if (!q || q - l > 79) return; *q++ = 0; for (char *c = l; *c; c++) if (!strchr("0123456789/-", *c)) return; for (char *c = q; *c; c++) if (!strchr("0123456789abcdef", *c)) return;
  int i = 0; while (i < nmem && strcmp(mem[i].k, l)) i++; if (i == nmem) { mem = realloc(mem, ++nmem * sizeof *mem); strcpy(mem[i].k, l); mem[i].v = 0; } free(mem[i].v); mem[i].v = strdup(q); memdirty = 1; }
static void conout(int c) {
  static char l[70000]; static int n; if (c == '\r') return; if (n < (int)sizeof l - 2) l[n++] = c; if (c != '\n' && !(n == 2 && l[0] == '#')) return; l[n] = 0;
  pthread_mutex_lock(&mu); char *t = strstr(l, "[tape "), *m;
  if (t && c == '\n') { __atomic_store_n(&tapeok, (uint32_t)strtoul(t + 6, 0, 10), __ATOMIC_RELEASE); if (t > l) { *t = 0; logadd(l, t - l); logadd("\n", 1); } }
  else if ((m = strstr(l, "[car] memory "))) { l[n - 1] = 0; keep(m + 13); }
  else logadd(l, n);
  pthread_mutex_unlock(&mu); n = 0; }
static int conin(void) { int c = -1; if (ch_ == __atomic_load_n(&ct_, __ATOMIC_ACQUIRE)) return -1; pthread_mutex_lock(&mu); if (ch_ != ct_) c = cq[ch_++ % sizeof cq]; pthread_mutex_unlock(&mu); return c; }
static void command(const char *s, size_t n) { pthread_mutex_lock(&mu); if (n && ct_ - ch_ + n + 1 < sizeof cq) { for (size_t i = 0; i < n; i++) if (s[i] != '\r') cq[ct_++ % sizeof cq] = s[i]; if (s[n - 1] != '\n') cq[ct_++ % sizeof cq] = '\n'; } pthread_mutex_unlock(&mu); }
static void phase(const char *s, const char *n) { pthread_mutex_lock(&mu); snprintf(state, sizeof state, "%s", s); if (n) snprintf(note, sizeof note, "%s", n); pthread_mutex_unlock(&mu); }
static void fatal(int n) { char t[80]; snprintf(t, sizeof t, "The emulator stopped (error %d).", n); phase("stopped", t); pthread_exit(0); }
#include "mmxemu.c"

// ---- settings: one key=value per line in the data folder
#define NS 13
static const char *SK[NS] = { "firmware", "jar", "before", "notice", "mode", "card", "keep", "map", "usb", "splash", "dab", "screen", "variant" }; static char SV[NS][1500];
static char *setting(const char *k) { for (int i = 0; i < NS; i++) if (!strcmp(SK[i], k)) return SV[i]; return 0; }
#ifdef WITH_DAB // our DAB receiver (guest program dabd) and the test stations it hears when no radio stick is shared with rtl_tcp on port 1234
extern int dabair(int, char **); static void *air_(void *x) { static int once; if (!once++) { char *v[] = { "dabair", "1234", 0 }; dabair(2, v); once = 0; } return x; }
#endif
static char *in(const char *f) { static __thread char p[4][1700]; static __thread int k; k = (k + 1) & 3; snprintf(p[k], sizeof p[k], "%s/%s", dir, f); return p[k]; }
static void read_settings(char *s) { for (char *l = strtok(s, "\r\n"); l; l = strtok(0, "\r\n")) { char *q = strchr(l, '='), *v; if (!q) continue; *q++ = 0; if ((v = setting(l))) snprintf(v, sizeof SV[0], "%s", q); } }
static void save_settings(void) { char b[NS * 1520]; int n = 0; for (int i = 0; i < NS; i++) n += snprintf(b + n, sizeof b - n, "%s=%s\n", SK[i], SV[i]); spit(in("settings"), b, n); }
static void save_memory(void) { pthread_mutex_lock(&mu); if (memdirty) { size_t z = 1, n = 0; for (int i = 0; i < nmem; i++) z += strlen(mem[i].k) + strlen(mem[i].v) + 14; char *b = malloc(z); for (int i = 0; i < nmem; i++) n += sprintf(b + n, "persistence.%s=%s\n", mem[i].k, mem[i].v); spit(in("memory"), b, n); free(b); memdirty = 0; } pthread_mutex_unlock(&mu); }
static void save_unit(int all) { static uint32_t seen, done; if (!dsk || !strcmp(setting("keep"), "0")) return; uint32_t w = wrote; if (all ? w != done : w != done && w == seen) { unit_save(in("unit"), dsk, dsecs); done = w; } seen = w; } // storage the unit has finished writing to
static void load_memory(void) { buf b = slurp(in("memory")); if (!b.b) return; for (char *l = strtok((char *)b.b, "\r\n"); l; l = strtok(0, "\r\n")) if (!strncmp(l, "persistence.", 12)) keep(l + 12); memdirty = 0; free(b.b); }

static int exists(const char *f, uint64_t *n, long long *t) {
#ifdef _WIN32
  struct _stat64 s; if (_wstat64(wide(f), &s)) return 0;
#else
  struct stat s; if (stat(f, &s)) return 0;
#endif
  if (n) *n = s.st_size; if (t) *t = s.st_mtime; return 1; }
// <folder>[/MMX2]/<part>/<number>/default/<name>, the layout of an unpacked update
static char fwroot[1700]; static int isfile(const char *);
static int image(char *o, size_t z, const char *part, const char *name) {
  static const char *up[] = { "", "/MMX2" }; const char *fw = fwroot, *v = setting("variant");
  if (*v && !isfile(setting("firmware"))) { for (int u = 0; u < 2; u++) { snprintf(o, z, "%s%s/%s/%d/default/%s", fw, up[u], part, atoi(v), name); if (exists(o, 0, 0)) return 0; } return no("%s/%d/default/%s was not found in %s. Leave the variant empty to take the lowest number.", part, atoi(v), name, fw); }
  for (int u = 0; u < 2; u++) for (int k = 0; k < 256; k++) { snprintf(o, z, "%s%s/%s/%d/default/%s", fw, up[u], part, k, name); if (exists(o, 0, 0)) return 0; }
  return no("%s/<number>/default/%s was not found in %s. Choose the update package you downloaded (.7z or .zip), or the folder of an unpacked one that contains the folders app, efs-sys, mifs-stage1 and mifs-stage2 (often called MMX2).", part, name, *fw ? fw : "(no folder chosen)"); }

static void unpacking(int pc) { char t[120]; snprintf(t, sizeof t, "Unpacking the update, %d %% (first time only)", pc); phase("preparing", t); }
static int isfile(const char *f) {
#ifdef _WIN32
  struct _stat64 s; return !_wstat64(wide(f), &s) && (s.st_mode & _S_IFREG);
#else
  struct stat s; return !stat(f, &s) && S_ISREG(s.st_mode);
#endif
}
static void moved(const char *a, const char *b) {
#ifdef _WIN32
  MoveFileExW(wide(a), wide(b), MOVEFILE_REPLACE_EXISTING);
#else
  rename(a, b);
#endif
}
// a package is unpacked once into the data folder; afterwards the package itself is no longer needed
static int source(void) { const char *fw = setting("firmware"); char mark[1800], from[2100]; uint64_t n = 0; long long t = 0; snprintf(fwroot, sizeof fwroot, "%s", fw); snprintf(mark, sizeof mark, "%s", in("firmware/from"));
  buf b = slurp(mark); size_t l = strlen(fw); int mine = b.b && *fw && !strncmp((char *)b.b, fw, l) && b.b[l] == '\n', file = isfile(fw); if (file) exists(fw, &n, &t); snprintf(from, sizeof from, "%s\n%llu %lld\n", fw, (unsigned long long)n, t);
  if (!file && !(mine && !exists(fw, 0, 0))) { free(b.b); return 0; } snprintf(fwroot, sizeof fwroot, "%s", in("firmware")); int done = mine && (!file || !strcmp((char *)b.b, from)); free(b.b); if (done) return 0;
  unlink(mark); unpacking(0); if (unpack(fw, fwroot, unpacking)) return -1; return spit(mark, from, strlen(from)); }
// what was installed in the unit belongs to one firmware: another one gets its own copy, and the first one's waits for its return
static void whose(const char *s1, const char *s2) { buf a = slurp(s1), b = slurp(s2); char id[20], old[20] = ""; snprintf(id, sizeof id, "%08x", crc(crc(0, a.b, a.n), b.b, b.n)); free(a.b); free(b.b); buf o = slurp(in("unit.of")); if (o.b && o.n < sizeof old) strcpy(old, (char *)o.b); free(o.b); if (!strcmp(old, id)) return;
  char f[40]; if (*old && exists(in("unit"), 0, 0)) { snprintf(f, sizeof f, "unit-%s", old); moved(in("unit"), in(f)); } snprintf(f, sizeof f, "unit-%s", id); if (*old && exists(in(f), 0, 0)) moved(in(f), in("unit")); spit(in("unit.of"), id, 8); }

static int prepare(char *av, size_t z, char **v) { // makes what the start needs; fills the engine's arguments
  char app[2000], efs[2000], s1[2000], s2[2000], want[4200], script[32768]; uint64_t n1, n2; long long t1, t2;
  if (source()) return -1; if (image(app, sizeof app, "app", "app.img") || image(efs, sizeof efs, "efs-sys", "efs-system.img") || image(s1, sizeof s1, "mifs-stage1", "mifs-stage1.img") || image(s2, sizeof s2, "mifs-stage2", "mifs-stage2.img")) return -1;
  whose(s1, s2); exists(s1, &n1, &t1); exists(s2, &n2, &t2); snprintf(want, sizeof want, "%s %llu %lld %s %llu %lld %u", s1, (unsigned long long)n1, t1, s2, (unsigned long long)n2, t2, (unsigned)sizeof a_boot_sh);
  buf have = slurp(in("made")); uint64_t x; int ok = have.b && !strcmp((char *)have.b, want) && exists(in("boot.ifs"), &x, 0) && exists(in("stage2.ifs"), &x, 0); free(have.b);
  if (!ok) { phase("preparing", "Unpacking the start images (first time only)"); long n = stage2(s2, in("stage2.ifs")); if (n < 0) return -1; const char *b = (const char *)a_boot_sh, *q = strstr(b, "STAGE2SIZE"); snprintf(script, sizeof script, "%.*s%ld%s", (int)(q - b), b, n, q + 10); if (stage1(s1, in("boot.ifs"), script) || spit(in("made"), want, strlen(want))) return -1; }
  phase("preparing", "Starting the unit"); pack p; memset(&p, 0, sizeof p); int shell = !strcmp(setting("mode"), "shell");
  if (!shell) { size_t room = sizeof a_car_properties + 4096; for (int i = 0; i < nmem; i++) room += strlen(mem[i].k) + strlen(mem[i].v) + 16; char *c = malloc(room); buf own = slurp(in("car.properties")); size_t n;
    if (own.b) { c = realloc(c, room + own.n); n = own.n; memcpy(c, own.b, n); free(own.b); } else memcpy(c, a_car_properties, n = sizeof a_car_properties - 1);
    { char *q = strstr(c, "\nnavigation="); if (q) memcpy(q, "\n#", 2); } // the last value counts, the first one is out of the way
    n += sprintf(c + n, "\nmemory=true\nnavigation=map\nusb=out\n"); for (int i = 0; i < nmem; i++) if (strcmp(mem[i].k, "28180695/1")) n += sprintf(c + n, "persistence.%s=%s\n", mem[i].k, mem[i].v);
    { int w, h; if (sscanf(setting("screen"), "%dx%d", &w, &h) == 2 && w > 0 && w <= 4096 && h > 0 && h <= 4096) n += sprintf(c + n, "DSIDisplayManagement.getExtents=*,%d,%d\n", w, h); } // the last value counts
    if (!strcmp(setting("notice"), "1")) { char *q = strstr(c, "\npersistence.28180695/1="); if (q) { q += 24 + 23 * 2 + 1; int d = *q <= '9' ? *q - '0' : *q - 'a' + 10; d |= 2; *q = "0123456789abcdef"[d]; } } // coding byte 23, bit 1: "for your own safety" at the start
#ifdef WITH_DAB
    if (!strcmp(setting("dab"), "1")) { n += sprintf(c + n, "dab=receiver\n"); add(&p, "/dev/shmem/dabd", a_dabd, sizeof a_dabd - 1); pthread_t t; if (!pthread_create(&t, 0, air_, 0)) pthread_detach(t); }
#endif
    add(&p, "/dev/shmem/car.properties", c, n); free(c); add(&p, "/dev/shmem/emu.jar", a_emu_jar, sizeof a_emu_jar - 1);
    static const char *extra[][2] = { { "jar", "/dev/shmem/ct.jar" }, { "before", "/dev/shmem/before.sh" } }; for (int i = 0; i < 2; i++) if (*setting(extra[i][0])) { buf f = slurp(setting(extra[i][0])); if (!f.b) return no("cannot read %s", setting(extra[i][0])); add(&p, extra[i][1], f.b, f.n); free(f.b); } }
  snprintf(script, sizeof script, "NET=up\nLIVE=/dev/ser1\nSECONDS_TO_RUN=100\nSHOW=\nC=/dev/shmem\n%s\n%s\n%s", (const char *)a_common_sh, (const char *)a_radio_sh, (const char *)(shell ? a_shell_sh : a_hmi_sh));
  static const struct { const char *n; const unsigned char *b; size_t z; } nat[] = { { "netcard", a_netcard_so, sizeof a_netcard_so }, { "nvss_video", a_nvss_video_so, sizeof a_nvss_video_so }, { "nvaudio", a_nvaudio_so, sizeof a_nvaudio_so }, { "acpchip", a_acpchip_so, sizeof a_acpchip_so }, { "btradio", a_btradio_so, sizeof a_btradio_so } };
  for (int i = 0; i < 5; i++) { char f[80]; snprintf(f, sizeof f, "/dev/shmem/lib%s.so", nat[i].n); add(&p, f, nat[i].b, nat[i].z - 1); }
  if (seal(&p, script, in("start.blob"))) return -1;
  int n = 0; size_t k = 0;
#define A(...) (v[n++] = av + k, k += snprintf(av + k, z - k, __VA_ARGS__) + 1)
  A("mhi2"); A("-T"); A("-s"); A("2000000000"); A("-n"); A("%s@0x1000000", efs); A("-b"); A("%s", in("start.blob")); A("-d"); A("%s", app); A("-l"); A("%s@0x92000000", in("stage2.ifs")); A("-w"); A("%s", !strcmp(setting("keep"), "0") ? in("unit.none") : in("unit")); if (*setting("card")) { A("-c"); A("%s", setting("card")); }
  A("-n0"); A("-f"); A("tcp:*5100-5100"); A("-f"); A("tcp:*5290-5290"); A("-f"); A("tcp:*50200-50231"); A("-f"); A("udp:*50200-50231"); A("-f"); A("tcp:*47000-47031"); A("-f"); A("udp:*47000-47031"); A("%s", in("boot.ifs")); return n; }

static double started;
static void *engine(void *x) { static char av[16000]; char *v[48]; int n = prepare(av, sizeof av, v); if (n < 0) { phase("stopped", why); return 0; }
  started = now(); phase("running", ""); int r = emulate(n, v); phase("stopped", r ? "The emulator could not start; its folder or files could not be read." : "The unit stopped."); return 0; }
static void go(void) { static int once; if (once++) return; phase("preparing", "Starting"); pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 32u << 20); if (pthread_create(&t, &a, engine, 0)) phase("stopped", "no thread"); else pthread_detach(t); }

// ---- the program itself: starting again, choosing files, the browser
static int port = 8650; static char key[33], self[2000]; static volatile int quiet; static sock listener = BAD;
static void again(int start) { // a clean start needs a clean process; the page stays and finds the new one on the same port
  char p[16], *a[] = { self, "--port", p, "--key", key, "--again", start ? "--start" : 0, 0 }; save_memory(); save_unit(1); snprintf(p, sizeof p, "%d", port); nap(200000); shut(listener);
#ifdef _WIN32
  wchar_t c[3000]; swprintf(c, 3000, L"\"%ls\" --port %d --key %hs --again%ls", wide(self), port, key, start ? L" --start" : L""); STARTUPINFOW s = { sizeof s }; PROCESS_INFORMATION i; CreateProcessW(0, c, 0, 0, FALSE, 0, 0, 0, &s, &i); (void)a; ExitProcess(0);
#else
  execv(self, a); perror("restart"); _exit(1);
#endif
}
static void *again0(void *x) { again(0); return 0; }
static void *again1(void *x) { again(1); return 0; }
static void *quit(void *x) { save_memory(); save_unit(1); nap(300000); _exit(0); return 0; }
static void detach(void *(*f)(void *)) { pthread_t t; pthread_create(&t, 0, f, 0); pthread_detach(t); }

static void browse(const char *url) {
#ifdef _WIN32
  ShellExecuteW(0, L"open", wide(url), 0, 0, SW_SHOWNORMAL);
#else
  char c[300]; snprintf(c, sizeof c, 
#ifdef __APPLE__
    "open '%s'", url);
#else
    "xdg-open '%s' >/dev/null 2>&1 &", url);
#endif
  if (system(c)) printf("open %s in a browser\n", url);
#endif
}
static void pick(char *o, size_t z, int folder) { // the system's own dialog
  o[0] = 0;
#ifdef _WIN32
  wchar_t w[2048] = L""; CoInitializeEx(0, COINIT_APARTMENTTHREADED);
  if (folder) { BROWSEINFOW b; memset(&b, 0, sizeof b); b.lpszTitle = L"Folder of the unpacked MHI2 update"; b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE; LPITEMIDLIST l = SHBrowseForFolderW(&b); if (l) { SHGetPathFromIDListW(l, w); CoTaskMemFree(l); } }
  else { OPENFILENAMEW f; memset(&f, 0, sizeof f); f.lStructSize = sizeof f; f.lpstrFile = w; f.nMaxFile = 2048; f.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR; if (!GetOpenFileNameW(&f)) w[0] = 0; }
  WideCharToMultiByte(CP_UTF8, 0, w, -1, o, (int)z, 0, 0);
#else
#ifdef __APPLE__
  FILE *p = popen(folder ? "osascript -e 'tell me to activate' -e 'POSIX path of (choose folder with prompt \"Folder of the unpacked MHI2 update\")' 2>/dev/null" : "osascript -e 'tell me to activate' -e 'POSIX path of (choose file)' 2>/dev/null", "r");
#else
  FILE *p = popen(folder ? "zenity --file-selection --directory 2>/dev/null || kdialog --getexistingdirectory 2>/dev/null" : "zenity --file-selection 2>/dev/null || kdialog --getopenfilename 2>/dev/null", "r");
#endif
  if (!p) return; if (!fgets(o, (int)z, p)) o[0] = 0; pclose(p); o[strcspn(o, "\n")] = 0;
#endif
  size_t n = strlen(o); if (n > 1 && (o[n - 1] == '/' || o[n - 1] == '\\') && !(n == 3 && o[1] == ':')) o[n - 1] = 0; }

// ---- the page's server
static int put(sock s, const void *b, size_t n) { const char *p = b; while (n) { int k = send(s, p, n > 1 << 20 ? 1 << 20 : (int)n, 0); if (k <= 0) return -1; p += k; n -= k; } return 0; }
static void answer(sock s, const char *code, const char *type, const void *b, size_t n) { char h[400]; int k = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n", code, type, n); if (!put(s, h, k)) put(s, b, n); }
static void text(sock s, const char *t) { answer(s, "200 OK", "text/plain; charset=utf-8", t, strlen(t)); }
static int js(char *o, size_t z, const char *s) { size_t n = 0; for (; *s && n + 8 < z; s++) { uint8_t c = *s; if (c == '"' || c == '\\') { o[n++] = '\\'; o[n++] = c; } else if (c < 32) n += snprintf(o + n, z - n, "\\u%04x", c); else o[n++] = c; } o[n] = 0; return (int)n; }
static const char *runid(void) { static char r[40]; if (!r[0]) snprintf(r, sizeof r, "%d-%.0f", (int)getpid(), now() * 1e6); return r; } // a restart keeps the process number
static void sendstate(sock s) { char b[24000], e[3200]; int n = 0; pthread_mutex_lock(&mu); js(e, sizeof e, note); n += snprintf(b + n, sizeof b - n, "{\"state\":\"%s\",\"note\":\"%s\",\"run\":\"%s\",\"seconds\":%d", state, e, runid(), started > 0 ? (int)(now() - started) : 0); pthread_mutex_unlock(&mu); for (int i = 0; i < NS; i++) { js(e, sizeof e, SV[i]); n += snprintf(b + n, sizeof b - n, ",\"%s\":\"%s\"", SK[i], e); }
#ifdef WITH_DAB
  n += snprintf(b + n, sizeof b - n, ",\"dabs\":1");
#endif
  n += snprintf(b + n, sizeof b - n, "}"); answer(s, "200 OK", "application/json", b, n); }

// ---- the page's longer conversations (WebSocket): the unit's picture and sound, and the simulated phone's network
static void sha1(const uint8_t *m, size_t n, uint8_t *o) { uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 }; size_t z = (n + 72) / 64 * 64; uint8_t b[320]; memset(b, 0, sizeof b); if (z > sizeof b) return; memcpy(b, m, n); b[n] = 0x80; for (int i = 0; i < 4; i++) b[z - 1 - i] = (uint32_t)(n * 8) >> 8 * i;
  for (size_t p = 0; p < z; p += 64) { uint32_t w[80], a = h[0], c = h[1], d = h[2], e = h[3], f = h[4]; for (int i = 0; i < 80; i++) { if (i < 16) w[i] = (uint32_t)b[p + 4 * i] << 24 | b[p + 4 * i + 1] << 16 | b[p + 4 * i + 2] << 8 | b[p + 4 * i + 3]; else { uint32_t t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = t << 1 | t >> 31; } uint32_t t = (a << 5 | a >> 27) + f + w[i] + (i < 20 ? (e ^ (c & (d ^ e))) + 0x5a827999 : i < 40 ? (c ^ d ^ e) + 0x6ed9eba1 : i < 60 ? ((c & d) ^ (c & e) ^ (d & e)) + 0x8f1bbcdc : (c ^ d ^ e) + 0xca62c1d6); f = e; e = d; d = c << 30 | c >> 2; c = a; a = t; } h[0] += a; h[1] += c; h[2] += d; h[3] += e; h[4] += f; }
  for (int i = 0; i < 20; i++) o[i] = h[i / 4] >> (24 - 8 * (i & 3)); }
static int wsput(sock s, const void *b, size_t n) { uint8_t h[10]; int k = 2; h[0] = 0x82; if (n < 126) h[1] = n; else if (n < 65536) { h[1] = 126; h[2] = n >> 8; h[3] = n; k = 4; } else { h[1] = 127; for (int i = 0; i < 8; i++) h[2 + i] = (uint64_t)n >> (56 - 8 * i); k = 10; } return put(s, h, k) || put(s, b, n) ? -1 : 0; }
static int all(sock s, void *b, size_t n) { uint8_t *p = b; while (n) { int k = recv(s, (char *)p, (int)(n > 1 << 20 ? 1 << 20 : n), 0); if (k <= 0) return -1; p += k; n -= k; } return 0; }
static int wsget(sock s, uint8_t *b, size_t room) { for (;;) { uint8_t h[14]; if (all(s, h, 2)) return -1; uint64_t n = h[1] & 127; int k = n == 126 ? 2 : n == 127 ? 8 : 0; if (!(h[1] & 128) || all(s, h + 2, k + 4)) return -1; if (k) { n = 0; for (int i = 0; i < k; i++) n = n << 8 | h[2 + i]; } if (n > room || all(s, b, n)) return -1; for (uint64_t i = 0; i < n; i++) b[i] ^= h[2 + k + (i & 3)]; if ((h[0] & 15) == 8) return -1; if ((h[0] & 15) <= 2) return (int)n; } } // one message; the page never splits them
static uint8_t micb[1 << 17]; static uint32_t micr, micw; // 48 kHz mono 16 bit from the page
static void avmic(uint8_t *d, uint32_t rate, uint32_t ch, uint32_t n) { int16_t *o = (int16_t *)d; if (!rate || !ch) return; uint32_t f = n / 2 / ch, w = __atomic_load_n(&micw, __ATOMIC_ACQUIRE); static double at; uint32_t have = (w - micr) / 2; if (have > 24000) { micr = w - 9600; have = 4800; }
  for (uint32_t i = 0; i < f; i++) { int16_t v = 0; if (have > (uint32_t)at) memcpy(&v, micb + ((micr + 2 * (uint32_t)at) & (sizeof micb - 1)), 2); for (uint32_t c = 0; c < ch; c++) o[i * ch + c] = v; at += 48000.0 / rate; } uint32_t used = (uint32_t)at; if (used > have) used = have; micr += 2 * used; at -= (uint32_t)at; }
static void handset(sock s, uint8_t *b, size_t room);
static void talk(sock s, const char *what) { static uint8_t dummy; (void)dummy; size_t room = 4u << 20; uint8_t *b = malloc(room);
  if (!strcmp(what, "av")) { uint64_t at = __atomic_load_n(&avt, __ATOMIC_ACQUIRE); while (avb) { uint64_t t = __atomic_load_n(&avt, __ATOMIC_ACQUIRE); if (t - at > AVN) break; // the page fell behind: it asks again and starts afresh
      while (at < t) { uint8_t h[16]; for (int i = 0; i < 16; i++) h[i] = avb[(at + i) % AVN]; uint32_t n = le(h + 12, 4) + 16; if (n > room) goto out; for (uint32_t i = 0; i < n;) { uint32_t o = (at + i) % AVN, m = n - i < AVN - o ? n - i : AVN - o; memcpy(b + i, avb + o, m); i += m; } if (__atomic_load_n(&avt, __ATOMIC_ACQUIRE) - at > AVN) goto out; if (wsput(s, b, n)) goto out; at += n; }
      npoll p = { s, POLLIN, 0 }; if (npolls(&p, 1, 4) > 0) { int n = wsget(s, b, room); if (n < 0) break; if (n > 1) { uint32_t w = micw; for (int i = 0; i < (n & ~1); i++) micb[(w + i) & (sizeof micb - 1)] = b[i]; __atomic_store_n(&micw, w + (n & ~1), __ATOMIC_RELEASE); } } } }
  else if (!strcmp(what, "handset")) handset(s, b, room);
  else if (!strncmp(what, "tcp/", 4)) { int port = nethere(0, atoi(what + 4)); struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); sock t = port > 0 ? socket(AF_INET, SOCK_STREAM, 0) : BAD; int y = 1;
    if (t != BAD && !connect(t, (void *)&a, sizeof a)) { setsockopt(t, IPPROTO_TCP, TCP_NODELAY, (void *)&y, sizeof y); for (;;) { npoll p[2] = { { s, POLLIN, 0 }, { t, POLLIN, 0 } }; if (npolls(p, 2, 1000) < 0) break; if (p[0].revents) { int n = wsget(s, b, room); if (n < 0 || put(t, b, n)) break; } if (p[1].revents) { int n = recv(t, (char *)b, 65536, 0); if (n <= 0 || wsput(s, b, n)) break; } } } if (t != BAD) shut(t); }
  else if (!strcmp(what, "udp")) { struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); sock t = socket(AF_INET, SOCK_DGRAM, 0); socklen z = sizeof a; if (t != BAD && !bind(t, (void *)&a, sizeof a) && !getsockname(t, (void *)&a, &z)) { b[0] = ntohs(a.sin_port) >> 8; b[1] = ntohs(a.sin_port); wsput(s, b, 2); // first the port, then messages of port + data
        for (;;) { npoll p[2] = { { s, POLLIN, 0 }, { t, POLLIN, 0 } }; if (npolls(p, 2, 1000) < 0) break; if (p[0].revents) { int n = wsget(s, b, room); if (n < 2) break; int q = nethere(1, b[0] << 8 | b[1]); struct sockaddr_in o = a; o.sin_port = htons(q > 0 ? q : b[0] << 8 | b[1]); sendto(t, (char *)b + 2, n - 2, 0, (void *)&o, sizeof o); } if (p[1].revents) { struct sockaddr_in f; socklen fz = sizeof f; int n = recvfrom(t, (char *)b + 2, 65536, 0, (void *)&f, &fz); if (n >= 0) { int q = ntohs(f.sin_port); b[0] = q >> 8; b[1] = q; if (wsput(s, b, n + 2)) break; } } } } if (t != BAD) shut(t); }
out: free(b); }

#include "real.h"
#include "phone.h"

static void *serve(void *x) { sock s = (sock)(intptr_t)x; char *r = calloc(1, 70001); size_t n = 0, body = 0, want = 0; char *b = 0;
  while (n < 70000) { int k = recv(s, r + n, (int)(70000 - n), 0); if (k <= 0) break; n += k; r[n] = 0; if (!b && (b = strstr(r, "\r\n\r\n"))) { b += 4; for (char *l = r; l < b; l = strstr(l, "\r\n") + 2) if (!strncasecmp(l, "Content-Length:", 15)) want = strtoul(l + 15, 0, 10); if (want > 60000) break; } if (b && (body = n - (b - r)) >= want) break; }
  if (!b || body < want) goto end;
  char host[80] = "", k[40] = "", what[128] = "", wk[60] = "", org[80] = "", rg[60] = ""; int post = !strncmp(r, "POST ", 5); if (!post && strncmp(r, "GET ", 4)) goto end; sscanf(r + (post ? 5 : 4), "%127[^ \r\n]", what);
  for (char *l = strstr(r, "\r\n") + 2; l < b - 2; l = strstr(l, "\r\n") + 2) { if (!strncasecmp(l, "Host:", 5)) sscanf(l + 5, " %79[^\r\n ]", host); if (!strncasecmp(l, "X-Key:", 6)) sscanf(l + 6, " %39[^\r\n ]", k); if (!strncasecmp(l, "Sec-WebSocket-Key:", 18)) sscanf(l + 18, " %59[^\r\n ]", wk); if (!strncasecmp(l, "Origin:", 7)) sscanf(l + 7, " %79[^\r\n ]", org); if (!strncasecmp(l, "Range:", 6)) sscanf(l + 6, " %59[^\r\n ]", rg); }
  char h1[40], h2[40]; snprintf(h1, sizeof h1, "127.0.0.1:%d", port); snprintf(h2, sizeof h2, "localhost:%d", port);
  if (strcmp(host, h1) && strcmp(host, h2)) { answer(s, "403 Forbidden", "text/plain", "no", 2); goto end; } // other sites' pages must not reach the unit
  if (!strcmp(what, "/")) { const char *p = (const char *)a_page_html, *q = strstr(p, "@KEY@"); size_t z = sizeof a_page_html + 40; char *o = malloc(z); int m = snprintf(o, z, "%.*s%s%s", (int)(q - p), p, key, q + 5); answer(s, "200 OK", "text/html; charset=utf-8", o, m); free(o); goto end; }
  if (!strncmp(what, "/ws/", 4)) { size_t kl = strlen(key); if (!*wk || strncmp(what + 4, key, kl) || what[4 + kl] != '/' || (*org && strncmp(org, "http://127.0.0.1:", 17) && strncmp(org, "http://localhost:", 17))) { answer(s, "403 Forbidden", "text/plain", "no", 2); goto end; } // the key is in the address, browsers send no own headers here
    char t[120], a[40]; uint8_t d[20]; static const char *B = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; int n1 = snprintf(t, sizeof t, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", wk), o = 0; sha1((uint8_t *)t, n1, d); for (int i = 0; i < 21; i += 3) { uint32_t v = d[i] << 16 | (i + 1 < 20 ? d[i + 1] : 0) << 8 | (i + 2 < 20 ? d[i + 2] : 0); a[o++] = B[v >> 18]; a[o++] = B[v >> 12 & 63]; a[o++] = B[v >> 6 & 63]; a[o++] = i + 2 < 20 ? B[v & 63] : '='; } a[o] = 0;
    char h[300]; int m = snprintf(h, sizeof h, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", a); int y = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (void *)&y, sizeof y); if (!put(s, h, m)) talk(s, what + 5 + kl); goto end; }
  if (!strncmp(what, "/usb/", 5)) { size_t kl = strlen(key); if (strncmp(what + 5, key, kl) || what[5 + kl] != '/') answer(s, "403 Forbidden", "text/plain", "no", 2); else sendtune(s, atoi(what + 6 + kl), rg); goto end; } // for the player, which sends no own headers either
  if (!strcmp(what, "/real.js")) { answer(s, "200 OK", "text/javascript; charset=utf-8", a_real_js, sizeof a_real_js - 1); goto end; }
  if (!strcmp(what, "/phone.js")) { answer(s, "200 OK", "text/javascript; charset=utf-8", a_phone_js, sizeof a_phone_js - 1); goto end; }
  if (!strcmp(what, "/media.js")) { answer(s, "200 OK", "text/javascript; charset=utf-8", a_media_js, sizeof a_media_js - 1); goto end; }
  if (!strcmp(what, "/carplay.js")) { answer(s, "200 OK", "text/javascript; charset=utf-8", a_carplay_js, sizeof a_carplay_js - 1); goto end; }
  if (!strcmp(what, "/map.js")) { answer(s, "200 OK", "text/javascript; charset=utf-8", a_map_js, sizeof a_map_js - 1); goto end; }
  if (!strcmp(what, "/cluster.js")) { answer(s, "200 OK", "text/javascript; charset=utf-8", a_cluster_js, sizeof a_cluster_js - 1); goto end; }
  if (strcmp(k, key)) { answer(s, "403 Forbidden", "text/plain", "no", 2); goto end; }
  quiet = 0; uint64_t from = 0; char *q = strstr(what, "?from="); if (q) { from = strtoull(q + 6, 0, 10); *q = 0; }
  if (!strcmp(what, "/api/state")) sendstate(s);
  else if (!strcmp(what, "/api/tape")) { uint32_t e = 0; for (int i = 0; i < 200 && (e = __atomic_load_n(&tapeok, __ATOMIC_ACQUIRE)) <= from; i++) nap(5000); if (e <= from || !tape) answer(s, "200 OK", "application/octet-stream", "", 0); else answer(s, "200 OK", "application/octet-stream", tape + from, e - from > 4u << 20 ? 4u << 20 : e - from); }
  else if (!strcmp(what, "/api/log")) { pthread_mutex_lock(&mu); if (from < lbase) from = lbase; size_t at = from - lbase, z = at < ln ? ln - at : 0; if (z > 1u << 20) { at += z - (1u << 20); z = 1u << 20; } char *o = malloc(z + 32); int m = snprintf(o, 32, "%llu\n", (unsigned long long)(lbase + ln)); memcpy(o + m, lg + at, z); pthread_mutex_unlock(&mu); answer(s, "200 OK", "text/plain; charset=utf-8", o, m + z); free(o); }
  else if (!strcmp(what, "/api/map")) { buf f = slurp(setting("map")); if (f.b) { answer(s, "200 OK", "application/octet-stream", f.b, f.n); free(f.b); } else answer(s, "404 Not Found", "text/plain", "no", 2); }
  else if (!strcmp(what, "/api/drives")) senddrives(s);
  else if (!strcmp(what, "/api/usb")) sendmusic(s, b, want);
  else if (!strcmp(what, "/api/splash")) sendsplash(s);
  else if (!strcmp(what, "/api/stations")) { if (post) { spit(in("stations"), b, want); text(s, "ok"); } else { buf f = slurp(in("stations")); answer(s, "200 OK", "text/plain; charset=utf-8", f.b ? (char *)f.b : "", f.b ? f.n : 0); free(f.b); } }
  else if (!post) answer(s, "404 Not Found", "text/plain", "no", 2);
  else if (!strcmp(what, "/api/do")) { command(b, want); text(s, "ok"); }
  else if (!strcmp(what, "/api/start")) { char *c = malloc(want + 1); memcpy(c, b, want); c[want] = 0; pthread_mutex_lock(&mu); read_settings(c); int idle = !strcmp(state, "idle"), busy = !strcmp(state, "preparing"); pthread_mutex_unlock(&mu); free(c); save_settings(); text(s, "ok"); if (idle) go(); else if (!busy) detach(again1); }
  else if (!strcmp(what, "/api/set")) { char *c = malloc(want + 1); memcpy(c, b, want); c[want] = 0; pthread_mutex_lock(&mu); read_settings(c); pthread_mutex_unlock(&mu); free(c); save_settings(); text(s, "ok"); } // for the next start, and for what can change while it runs
  else if (!strcmp(what, "/api/stop")) { text(s, "ok"); detach(again0); }
  else if (!strcmp(what, "/api/forget")) { pthread_mutex_lock(&mu); nmem = memdirty = 0; pthread_mutex_unlock(&mu); spit(in("memory"), "", 0); text(s, "ok"); }
  else if (!strcmp(what, "/api/reset")) { free(dirty); dirty = 0; unlink(in("unit")); text(s, "ok"); } // the unit's storage as in the update again, from the next start
  else if (!strcmp(what, "/api/cardback")) { char o[1800]; int c = card_save(in("card")); snprintf(o, sizeof o, "%d\n%s", c, in("card")); text(s, o); }
  else if (!strcmp(what, "/api/pick")) { char o[2100]; pick(o, sizeof o, !strncmp(b, "folder", 6)); text(s, o); }
  else if (!strcmp(what, "/api/quit")) { text(s, "ok"); detach(quit); }
  else answer(s, "404 Not Found", "text/plain", "no", 2);
end: free(r); shutdown(s, 1); { char t[256]; while (recv(s, t, sizeof t, 0) > 0) ; } shut(s); return 0; }

static void *minder(void *x) { for (;;) { nap(3000000); save_memory(); save_unit(0); if (++quiet > 100) { printf("the page has been closed for five minutes: bye\n"); _exit(0); } } return 0; }

static void places(const char *argv0) { // the program's own file and its data folder
  const char *o = getenv("MHI2_EMU_DIR");
#ifdef _WIN32
  wchar_t w[2000]; GetModuleFileNameW(0, w, 2000); WideCharToMultiByte(CP_UTF8, 0, w, -1, self, sizeof self, 0, 0); if (!o) { SHGetFolderPathW(0, CSIDL_LOCAL_APPDATA, 0, 0, w); char t[1400]; WideCharToMultiByte(CP_UTF8, 0, w, -1, t, sizeof t, 0, 0); snprintf(dir, sizeof dir, "%s\\mhi2-emulator", t); } else snprintf(dir, sizeof dir, "%s", o); _wmkdir(wide(dir));
#else
  snprintf(self, sizeof self, "%s", argv0); const char *h = getenv("HOME"); if (!h) h = ".";
#ifdef __APPLE__
  uint32_t z = sizeof self; _NSGetExecutablePath(self, &z); if (!o) snprintf(dir, sizeof dir, "%s/Library/Application Support/mhi2-emulator", h);
#else
  ssize_t z = readlink("/proc/self/exe", self, sizeof self - 1); if (z > 0) self[z] = 0; if (!o) { const char *d = getenv("XDG_DATA_HOME"); if (d && *d) snprintf(dir, sizeof dir, "%s/mhi2-emulator", d); else snprintf(dir, sizeof dir, "%s/.local/share/mhi2-emulator", h); }
#endif
  if (o) snprintf(dir, sizeof dir, "%s", o); for (char *q = dir + 1; ; q++) if (*q == '/' || !*q) { char c = *q; *q = 0; mkdir(dir, 0755); *q = c; if (!c) break; }
#endif
}

#undef main
int main(int c, char **v) { int start = 0, browser = 1, back = 0; const char *test = 0;
#ifdef _WIN32
  WSADATA wd; WSAStartup(0x202, &wd);
#else
  signal(SIGPIPE, SIG_IGN);
#endif
  places(v[0]); buf st = slurp(in("settings")); if (st.b) { read_settings((char *)st.b); free(st.b); } if (!*setting("mode")) strcpy(setting("mode"), "hmi");
  for (int i = 1; i < c; i++) { if (!strcmp(v[i], "--port") && i + 1 < c) port = atoi(v[++i]); else if (!strcmp(v[i], "--key") && i + 1 < c) snprintf(key, sizeof key, "%s", v[++i]); else if (!strcmp(v[i], "--again")) back = 1; else if (!strcmp(v[i], "--start")) start = 1; else if (!strcmp(v[i], "--no-browser")) browser = 0;
    else if (!strcmp(v[i], "--firmware") && i + 1 < c) snprintf(setting("firmware"), sizeof SV[0], "%s", v[++i]); else if (!strcmp(v[i], "--selftest") && i + 1 < c) test = v[++i];
    else { printf("mhi2-emulator [--firmware <package or folder>] [--start] [--port <n>] [--no-browser]\nOpens its window in the browser. Data folder: %s\n", dir); return strcmp(v[i], "--help") != 0; } }
  if (test) { char *a[] = { "mhi2", "-m", "64", "-s", "20", "-e", "self-test ok", (char *)test }; emulate(8, a); nap(100000); fwrite(lg, 1, ln, stdout); return !(ln && strstr(lg, "self-test ok")); } // a small program of our own on the emulated board, no firmware needed
  if (!*setting("firmware")) { char f[2100]; snprintf(f, sizeof f, "%s", self); char *q = strrchr(f, '/'), *w = strrchr(f, '\\'); if (w > q) q = w; if (q) { strcpy(q + 1, "firmware"); if (exists(f, 0, 0)) snprintf(setting("firmware"), sizeof SV[0], "%s", f); } }
  if (!key[0]) { uint8_t r[16];
#ifdef _WIN32
    HMODULE m = LoadLibraryA("advapi32.dll"); BOOLEAN (WINAPI *g)(void *, ULONG) = m ? (void *)GetProcAddress(m, "SystemFunction036") : 0; if (!g || !g(r, 16)) return 1;
#else
    FILE *f = fopen("/dev/urandom", "rb"); if (!f || fread(r, 1, 16, f) != 16) return 1; fclose(f);
#endif
    for (int i = 0; i < 16; i++) sprintf(key + 2 * i, "%02x", r[i]); }
  load_memory(); avb = malloc(AVN); struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  for (int i = 0; i < (back ? 100 : 20); i++) { listener = socket(AF_INET, SOCK_STREAM, 0); int y = 1; (void)y;
#ifndef _WIN32
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &y, sizeof y); fcntl(listener, F_SETFD, FD_CLOEXEC);
#endif
    a.sin_port = htons(port); if (!bind(listener, (void *)&a, sizeof a) && !listen(listener, 32)) break; shut(listener); listener = BAD; if (back) nap(100000); else port++; }
  if (listener == BAD) { fprintf(stderr, "no free port on this computer\n"); return 1; }
  char url[64]; snprintf(url, sizeof url, "http://127.0.0.1:%d/", port); printf("MHI2 emulator: %s\n", url); fflush(stdout); if (start) go(); if (browser && !back) browse(url); detach(minder);
  for (;;) { sock s = accept(listener, 0, 0); if (s == BAD) { nap(10000); continue; }
#ifndef _WIN32
    fcntl(s, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    { int y = 1; setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &y, sizeof y); }
#endif
#endif
    pthread_t t; if (pthread_create(&t, 0, serve, (void *)(intptr_t)s)) shut(s); else pthread_detach(t); } }

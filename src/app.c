// The emulator as one program with a window: a small web server on this computer only (127.0.0.1) shows app/page.html in the
// browser, takes the user's clicks there to the unit and sends its drawing back. Contains no firmware: the user names the folder
// of an unpacked MHI2 update, which is only read. What it makes goes to the program's own data folder.
#define APP 1
#include "os.h"
#include "prep.h"
#include "assets.h" // made by tools/embed.py from app/page.html, guest/*.sh, car.properties and emu.jar
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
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
#define NS 5
static const char *SK[NS] = { "firmware", "jar", "before", "notice", "mode" }; static char SV[NS][1500];
static char *setting(const char *k) { for (int i = 0; i < NS; i++) if (!strcmp(SK[i], k)) return SV[i]; return 0; }
static char *in(const char *f) { static __thread char p[4][1700]; static __thread int k; k = (k + 1) & 3; snprintf(p[k], sizeof p[k], "%s/%s", dir, f); return p[k]; }
static void read_settings(char *s) { for (char *l = strtok(s, "\r\n"); l; l = strtok(0, "\r\n")) { char *q = strchr(l, '='), *v; if (!q) continue; *q++ = 0; if ((v = setting(l))) snprintf(v, sizeof SV[0], "%s", q); } }
static void save_settings(void) { char b[NS * 1520]; int n = 0; for (int i = 0; i < NS; i++) n += snprintf(b + n, sizeof b - n, "%s=%s\n", SK[i], SV[i]); spit(in("settings"), b, n); }
static void save_memory(void) { pthread_mutex_lock(&mu); if (memdirty) { size_t z = 1, n = 0; for (int i = 0; i < nmem; i++) z += strlen(mem[i].k) + strlen(mem[i].v) + 14; char *b = malloc(z); for (int i = 0; i < nmem; i++) n += sprintf(b + n, "persistence.%s=%s\n", mem[i].k, mem[i].v); spit(in("memory"), b, n); free(b); memdirty = 0; } pthread_mutex_unlock(&mu); }
static void load_memory(void) { buf b = slurp(in("memory")); if (!b.b) return; for (char *l = strtok((char *)b.b, "\r\n"); l; l = strtok(0, "\r\n")) if (!strncmp(l, "persistence.", 12)) keep(l + 12); memdirty = 0; free(b.b); }

static int exists(const char *f, uint64_t *n, long long *t) {
#ifdef _WIN32
  struct _stat64 s; if (_wstat64(wide(f), &s)) return 0;
#else
  struct stat s; if (stat(f, &s)) return 0;
#endif
  if (n) *n = s.st_size; if (t) *t = s.st_mtime; return 1; }
// <folder>[/MMX2]/<part>/<number>/default/<name>, the layout of an unpacked update
static int image(char *o, size_t z, const char *part, const char *name) {
  static const char *up[] = { "", "/MMX2" }; const char *fw = setting("firmware");
  for (int u = 0; u < 2; u++) for (int k = 0; k < 256; k++) { snprintf(o, z, "%s%s/%s/%d/default/%s", fw, up[u], part, k, name); if (exists(o, 0, 0)) return 0; }
  return no("%s/<number>/default/%s was not found in %s. Choose the folder of an unpacked MHI2 update that contains the folders app, efs-sys, mifs-stage1 and mifs-stage2 (often called MMX2).", part, name, *fw ? fw : "(no folder chosen)"); }

static int prepare(char *av, size_t z, char **v) { // makes what the start needs; fills the engine's arguments
  char app[2000], efs[2000], s1[2000], s2[2000], want[4200], script[32768]; uint64_t n1, n2; long long t1, t2;
  if (image(app, sizeof app, "app", "app.img") || image(efs, sizeof efs, "efs-sys", "efs-system.img") || image(s1, sizeof s1, "mifs-stage1", "mifs-stage1.img") || image(s2, sizeof s2, "mifs-stage2", "mifs-stage2.img")) return -1;
  exists(s1, &n1, &t1); exists(s2, &n2, &t2); snprintf(want, sizeof want, "%s %llu %lld %s %llu %lld %u", s1, (unsigned long long)n1, t1, s2, (unsigned long long)n2, t2, (unsigned)sizeof a_boot_sh);
  buf have = slurp(in("made")); uint64_t x; int ok = have.b && !strcmp((char *)have.b, want) && exists(in("boot.ifs"), &x, 0) && exists(in("stage2.ifs"), &x, 0); free(have.b);
  if (!ok) { phase("preparing", "Unpacking the start images (first time only)"); long n = stage2(s2, in("stage2.ifs")); if (n < 0) return -1; const char *b = (const char *)a_boot_sh, *q = strstr(b, "STAGE2SIZE"); snprintf(script, sizeof script, "%.*s%ld%s", (int)(q - b), b, n, q + 10); if (stage1(s1, in("boot.ifs"), script) || spit(in("made"), want, strlen(want))) return -1; }
  phase("preparing", "Starting the unit"); pack p; memset(&p, 0, sizeof p); int shell = !strcmp(setting("mode"), "shell");
  if (!shell) { size_t room = sizeof a_car_properties + 4096; for (int i = 0; i < nmem; i++) room += strlen(mem[i].k) + strlen(mem[i].v) + 16; char *c = malloc(room); buf own = slurp(in("car.properties")); size_t n;
    if (own.b) { c = realloc(c, room + own.n); n = own.n; memcpy(c, own.b, n); free(own.b); } else memcpy(c, a_car_properties, n = sizeof a_car_properties - 1);
    n += sprintf(c + n, "\nmemory=true\n"); for (int i = 0; i < nmem; i++) if (strcmp(mem[i].k, "28180695/1")) n += sprintf(c + n, "persistence.%s=%s\n", mem[i].k, mem[i].v);
    if (!strcmp(setting("notice"), "1")) { char *q = strstr(c, "\npersistence.28180695/1="); if (q) { q += 24 + 23 * 2 + 1; int d = *q <= '9' ? *q - '0' : *q - 'a' + 10; d |= 2; *q = "0123456789abcdef"[d]; } } // coding byte 23, bit 1: "for your own safety" at the start
    add(&p, "/dev/shmem/car.properties", c, n); free(c); add(&p, "/dev/shmem/emu.jar", a_emu_jar, sizeof a_emu_jar - 1);
    static const char *extra[][2] = { { "jar", "/dev/shmem/ct.jar" }, { "before", "/dev/shmem/before.sh" } }; for (int i = 0; i < 2; i++) if (*setting(extra[i][0])) { buf f = slurp(setting(extra[i][0])); if (!f.b) return no("cannot read %s", setting(extra[i][0])); add(&p, extra[i][1], f.b, f.n); free(f.b); } }
  snprintf(script, sizeof script, "NET=\nLIVE=/dev/ser1\nSECONDS_TO_RUN=100\nSHOW=\n%s\n%s", (const char *)a_common_sh, (const char *)(shell ? a_shell_sh : a_hmi_sh));
  if (seal(&p, script, in("start.blob"))) return -1;
  int n = 0; size_t k = 0;
#define A(...) (v[n++] = av + k, k += snprintf(av + k, z - k, __VA_ARGS__) + 1)
  A("mhi2"); A("-T"); A("-s"); A("2000000000"); A("-n"); A("%s@0x1000000", efs); A("-b"); A("%s", in("start.blob")); A("-d"); A("%s", app); A("-l"); A("%s@0x92000000", in("stage2.ifs")); A("%s", in("boot.ifs")); return n; }

static double started;
static void *engine(void *x) { static char av[16000]; char *v[24]; int n = prepare(av, sizeof av, v); if (n < 0) { phase("stopped", why); return 0; }
  started = now(); phase("running", ""); int r = emulate(n, v); phase("stopped", r ? "The emulator could not start; its folder or files could not be read." : "The unit stopped."); return 0; }
static void go(void) { static int once; if (once++) return; phase("preparing", "Starting"); pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 32u << 20); if (pthread_create(&t, &a, engine, 0)) phase("stopped", "no thread"); else pthread_detach(t); }

// ---- the program itself: starting again, choosing files, the browser
static int port = 8650; static char key[33], self[2000]; static volatile int quiet; static sock listener = BAD;
static void again(int start) { // a clean start needs a clean process; the page stays and finds the new one on the same port
  char p[16], *a[] = { self, "--port", p, "--key", key, "--again", start ? "--start" : 0, 0 }; save_memory(); snprintf(p, sizeof p, "%d", port); nap(200000); shut(listener);
#ifdef _WIN32
  wchar_t c[3000]; swprintf(c, 3000, L"\"%ls\" --port %d --key %hs --again%ls", wide(self), port, key, start ? L" --start" : L""); STARTUPINFOW s = { sizeof s }; PROCESS_INFORMATION i; CreateProcessW(0, c, 0, 0, FALSE, 0, 0, 0, &s, &i); (void)a; ExitProcess(0);
#else
  execv(self, a); perror("restart"); _exit(1);
#endif
}
static void *again0(void *x) { again(0); return 0; }
static void *again1(void *x) { again(1); return 0; }
static void *quit(void *x) { save_memory(); nap(300000); _exit(0); return 0; }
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
static void sendstate(sock s) { char b[24000], e[3200]; int n = 0; pthread_mutex_lock(&mu); js(e, sizeof e, note); n += snprintf(b + n, sizeof b - n, "{\"state\":\"%s\",\"note\":\"%s\",\"pid\":%d,\"seconds\":%d", state, e, (int)getpid(), started > 0 ? (int)(now() - started) : 0); pthread_mutex_unlock(&mu); for (int i = 0; i < NS; i++) { js(e, sizeof e, SV[i]); n += snprintf(b + n, sizeof b - n, ",\"%s\":\"%s\"", SK[i], e); } n += snprintf(b + n, sizeof b - n, "}"); answer(s, "200 OK", "application/json", b, n); }

static void *serve(void *x) { sock s = (sock)(intptr_t)x; char *r = calloc(1, 70001); size_t n = 0, body = 0, want = 0; char *b = 0;
  while (n < 70000) { int k = recv(s, r + n, (int)(70000 - n), 0); if (k <= 0) break; n += k; r[n] = 0; if (!b && (b = strstr(r, "\r\n\r\n"))) { b += 4; for (char *l = r; l < b; l = strstr(l, "\r\n") + 2) if (!strncasecmp(l, "Content-Length:", 15)) want = strtoul(l + 15, 0, 10); if (want > 60000) break; } if (b && (body = n - (b - r)) >= want) break; }
  if (!b || body < want) goto end;
  char host[80] = "", k[40] = "", what[128] = ""; int post = !strncmp(r, "POST ", 5); if (!post && strncmp(r, "GET ", 4)) goto end; sscanf(r + (post ? 5 : 4), "%127[^ \r\n]", what);
  for (char *l = strstr(r, "\r\n") + 2; l < b - 2; l = strstr(l, "\r\n") + 2) { if (!strncasecmp(l, "Host:", 5)) sscanf(l + 5, " %79[^\r\n ]", host); if (!strncasecmp(l, "X-Key:", 6)) sscanf(l + 6, " %39[^\r\n ]", k); }
  char h1[40], h2[40]; snprintf(h1, sizeof h1, "127.0.0.1:%d", port); snprintf(h2, sizeof h2, "localhost:%d", port);
  if (strcmp(host, h1) && strcmp(host, h2)) { answer(s, "403 Forbidden", "text/plain", "no", 2); goto end; } // other sites' pages must not reach the unit
  if (!strcmp(what, "/")) { const char *p = (const char *)a_page_html, *q = strstr(p, "@KEY@"); size_t z = sizeof a_page_html + 40; char *o = malloc(z); int m = snprintf(o, z, "%.*s%s%s", (int)(q - p), p, key, q + 5); answer(s, "200 OK", "text/html; charset=utf-8", o, m); free(o); goto end; }
  if (strcmp(k, key)) { answer(s, "403 Forbidden", "text/plain", "no", 2); goto end; }
  quiet = 0; uint64_t from = 0; char *q = strstr(what, "?from="); if (q) { from = strtoull(q + 6, 0, 10); *q = 0; }
  if (!strcmp(what, "/api/state")) sendstate(s);
  else if (!strcmp(what, "/api/tape")) { uint32_t e = 0; for (int i = 0; i < 200 && (e = __atomic_load_n(&tapeok, __ATOMIC_ACQUIRE)) <= from; i++) nap(5000); if (e <= from || !tape) answer(s, "200 OK", "application/octet-stream", "", 0); else answer(s, "200 OK", "application/octet-stream", tape + from, e - from > 4u << 20 ? 4u << 20 : e - from); }
  else if (!strcmp(what, "/api/log")) { pthread_mutex_lock(&mu); if (from < lbase) from = lbase; size_t at = from - lbase, z = at < ln ? ln - at : 0; if (z > 1u << 20) { at += z - (1u << 20); z = 1u << 20; } char *o = malloc(z + 32); int m = snprintf(o, 32, "%llu\n", (unsigned long long)(lbase + ln)); memcpy(o + m, lg + at, z); pthread_mutex_unlock(&mu); answer(s, "200 OK", "text/plain; charset=utf-8", o, m + z); free(o); }
  else if (!post) answer(s, "404 Not Found", "text/plain", "no", 2);
  else if (!strcmp(what, "/api/do")) { command(b, want); text(s, "ok"); }
  else if (!strcmp(what, "/api/start")) { char *c = malloc(want + 1); memcpy(c, b, want); c[want] = 0; pthread_mutex_lock(&mu); read_settings(c); int idle = !strcmp(state, "idle"); pthread_mutex_unlock(&mu); free(c); save_settings(); text(s, "ok"); if (idle) go(); else detach(again1); }
  else if (!strcmp(what, "/api/stop")) { text(s, "ok"); detach(again0); }
  else if (!strcmp(what, "/api/forget")) { pthread_mutex_lock(&mu); nmem = memdirty = 0; pthread_mutex_unlock(&mu); spit(in("memory"), "", 0); text(s, "ok"); }
  else if (!strcmp(what, "/api/pick")) { char o[2100]; pick(o, sizeof o, !strncmp(b, "folder", 6)); text(s, o); }
  else if (!strcmp(what, "/api/quit")) { text(s, "ok"); detach(quit); }
  else answer(s, "404 Not Found", "text/plain", "no", 2);
end: free(r); shutdown(s, 1); { char t[256]; while (recv(s, t, sizeof t, 0) > 0) ; } shut(s); return 0; }

static void *minder(void *x) { for (;;) { nap(3000000); save_memory(); if (++quiet > 100) { printf("the page has been closed for five minutes: bye\n"); _exit(0); } } return 0; }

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
    else { printf("mhi2-emulator [--firmware <folder>] [--start] [--port <n>] [--no-browser]\nOpens its window in the browser. Data folder: %s\n", dir); return strcmp(v[i], "--help") != 0; } }
  if (test) { char *a[] = { "mhi2", "-m", "64", "-s", "20", "-e", "self-test ok", (char *)test }; emulate(8, a); nap(100000); fwrite(lg, 1, ln, stdout); return !(ln && strstr(lg, "self-test ok")); } // a small program of our own on the emulated board, no firmware needed
  if (!*setting("firmware")) { char f[2100]; snprintf(f, sizeof f, "%s", self); char *q = strrchr(f, '/'), *w = strrchr(f, '\\'); if (w > q) q = w; if (q) { strcpy(q + 1, "firmware"); if (exists(f, 0, 0)) snprintf(setting("firmware"), sizeof SV[0], "%s", f); } }
  if (!key[0]) { uint8_t r[16];
#ifdef _WIN32
    HMODULE m = LoadLibraryA("advapi32.dll"); BOOLEAN (WINAPI *g)(void *, ULONG) = m ? (void *)GetProcAddress(m, "SystemFunction036") : 0; if (!g || !g(r, 16)) return 1;
#else
    FILE *f = fopen("/dev/urandom", "rb"); if (!f || fread(r, 1, 16, f) != 16) return 1; fclose(f);
#endif
    for (int i = 0; i < 16; i++) sprintf(key + 2 * i, "%02x", r[i]); }
  load_memory(); struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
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

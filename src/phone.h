// A real phone: starts the helper that talks to the computer's Bluetooth and ties it to the page's connection. When the page goes, the
// helper's input ends and it hangs up the link. Only macOS has one so far. MHI2_EMU_PHONE=<program> takes another one, as the tests do.
#ifdef __APPLE__
#include <spawn.h>
#include <sys/wait.h>
#endif
static void handset(sock s, uint8_t *b, size_t room) {
#ifdef __APPLE__
  char p[1100], *own = getenv("MHI2_EMU_PHONE"); if (own) snprintf(p, sizeof p, "%s", own); else { snprintf(p, sizeof p, "%s", self); char *q = strrchr(p, '/'); if (!q) return; snprintf(q + 1, sizeof p - (q + 1 - p), "mhi2-phone"); }
  int in[2], out[2]; if (pipe(in)) return; if (pipe(out)) { close(in[0]); close(in[1]); return; }
  posix_spawn_file_actions_t f; posix_spawn_file_actions_init(&f); posix_spawn_file_actions_adddup2(&f, in[0], 0); posix_spawn_file_actions_adddup2(&f, out[1], 1); posix_spawn_file_actions_addopen(&f, 2, "/dev/null", O_WRONLY, 0);
  posix_spawnattr_t t; posix_spawnattr_init(&t); posix_spawnattr_setflags(&t, POSIX_SPAWN_CLOEXEC_DEFAULT); extern char **environ; char *a[] = { p, 0 }; pid_t c = 0; int bad = posix_spawn(&c, p, &f, &t, a, environ);
  posix_spawn_file_actions_destroy(&f); posix_spawnattr_destroy(&t); close(in[0]); close(out[1]);
  while (!bad) { struct pollfd q[2] = { { s, POLLIN, 0 }, { out[0], POLLIN, 0 } }; if (poll(q, 2, -1) < 0) { if (errno == EINTR) continue; break; }
    if (q[0].revents) { int n = wsget(s, b, room); if (n < 0) break; for (int i = 0; i < n;) { int k = write(in[1], b + i, n - i); if (k <= 0) { n = -1; break; } i += k; } if (n < 0) break; }
    if (q[1].revents) { int n = read(out[0], b, 65536); if (n <= 0 || wsput(s, b, n)) break; } }
  close(in[1]); close(out[0]); if (!bad) { for (int i = 0; i < 200 && !waitpid(c, 0, WNOHANG); i++) { if (i == 150) kill(c, SIGTERM); nap(10000); } }
#else
  static const char m[] = "{\"error\":\"A real phone can only be connected on a Mac so far.\"}\n"; wsput(s, (uint8_t *)m, sizeof m - 1);
#endif
}

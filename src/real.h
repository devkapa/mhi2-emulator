// The user's own devices: what is plugged into this computer (sticks, cards), the music on them, the start picture of their unit.
// Everything here only reads.
static struct { char *p; uint64_t z; } *tune_; static int ntune;
static int byname(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static const char *kind(const char *n) { static const char *K[][2] = { { ".mp3", "audio/mpeg" }, { ".m4a", "audio/mp4" }, { ".aac", "audio/aac" }, { ".flac", "audio/flac" }, { ".wav", "audio/wav" }, { ".ogg", "audio/ogg" }, { ".opus", "audio/ogg" } };
  const char *e = strrchr(n, '.'); if (e) for (int i = 0; i < 7; i++) if (!strcasecmp(e, K[i][0])) return K[i][1]; return 0; }
static void music(const char *p, int deep) { // folders in the order of their names, as the unit sorts them; at most 1000 pieces
  DIR *d = opendir(p); struct dirent *e; char **v = 0, q[2048]; int n = 0; if (!d) return; while ((e = readdir(d)) && n < 5000) if (e->d_name[0] != '.' && strcmp(e->d_name, "System Volume Information")) { v = realloc(v, (n + 1) * sizeof *v); v[n++] = strdup(e->d_name); } closedir(d); if (n) qsort(v, n, sizeof *v, byname);
  for (int i = 0; i < n; i++) { snprintf(q, sizeof q, "%s/%s", p, v[i]); if (kind(v[i])) { FILE *f = ntune < 1000 ? fopen(q, "rb") : 0; if (f) { fseek(f, 0, SEEK_END); long z = ftell(f); fclose(f); if (z > 0) { tune_ = realloc(tune_, (ntune + 1) * sizeof *tune_); tune_[ntune].p = strdup(q); tune_[ntune++].z = z; } } } else if (deep < 6 && ntune < 1000 && isdir(q)) music(q, deep + 1); free(v[i]); } free(v); }
static void sendmusic(sock s, const char *b, size_t l) { char r[1500]; snprintf(r, sizeof r, "%.*s", (int)l, b); pthread_mutex_lock(&mu); while (ntune) free(tune_[--ntune].p); if (*r) music(r, 0); size_t n = 0, z = 64; for (int i = 0; i < ntune; i++) z += strlen(tune_[i].p) + 24; char *o = malloc(z); o[0] = 0; for (int i = 0; i < ntune; i++) n += sprintf(o + n, "%llu %s\n", (unsigned long long)tune_[i].z, tune_[i].p + strlen(r) + 1); pthread_mutex_unlock(&mu); answer(s, "200 OK", "text/plain; charset=utf-8", o, n); free(o); }
static void sendtune(sock s, int i, const char *range) { // the browser's player asks for pieces of a file
  char p[2048]; uint64_t z = 0, a = 0, e; pthread_mutex_lock(&mu); int ok = i >= 0 && i < ntune; if (ok) { snprintf(p, sizeof p, "%s", tune_[i].p); z = tune_[i].z; } pthread_mutex_unlock(&mu); FILE *f = ok ? fopen(p, "rb") : 0; if (!f) { answer(s, "404 Not Found", "text/plain", "no", 2); return; }
  e = z - 1; int part = !strncmp(range, "bytes=", 6); if (part) { char *q; a = strtoull(range + 6, &q, 10); if (range[6] == '-') { uint64_t l = strtoull(range + 7, 0, 10); a = l < z ? z - l : 0; } else if (*q == '-' && q[1]) { uint64_t x = strtoull(q + 1, 0, 10); if (x < e) e = x; } if (a > e) { fclose(f); answer(s, "416 Range Not Satisfiable", "text/plain", "no", 2); return; } }
  char h[400], *b = malloc(1 << 16); int m = snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %llu\r\nAccept-Ranges: bytes\r\n", part ? "206 Partial Content" : "200 OK", kind(p), (unsigned long long)(e - a + 1)); if (part) m += snprintf(h + m, sizeof h - m, "Content-Range: bytes %llu-%llu/%llu\r\n", (unsigned long long)a, (unsigned long long)e, (unsigned long long)z); m += snprintf(h + m, sizeof h - m, "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n");
  if (!put(s, h, m) && !fseek(f, (long)a, SEEK_SET)) for (uint64_t l = e - a + 1; l;) { size_t n = fread(b, 1, l < 1 << 16 ? l : 1 << 16, f); if (!n || put(s, b, n)) break; l -= n; } free(b); fclose(f); }
static void senddrives(sock s) { char o[8000]; int n = 0; o[0] = 0; // sticks and cards that are plugged in: path, tab, name
#ifdef _WIN32
  for (int i = 0; i < 26; i++) if (GetLogicalDrives() >> i & 1) { char p[8]; snprintf(p, sizeof p, "%c:\\", 'A' + i); if (GetDriveTypeA(p) != DRIVE_REMOVABLE) continue; wchar_t w[64] = L""; if (!GetVolumeInformationW(wide(p), w, 64, 0, 0, 0, 0, 0)) continue; char t[200] = ""; WideCharToMultiByte(CP_UTF8, 0, w, -1, t, sizeof t, 0, 0); n += snprintf(o + n, sizeof o - n, "%c:\t%s (%c:)\n", 'A' + i, *t ? t : "Removable disk", 'A' + i); }
#else
#ifdef __APPLE__
  const char *R[] = { "/Volumes" }; int k = 1; struct stat root; stat("/", &root);
#else
  char a[300], b[300]; const char *u = getenv("USER"); snprintf(a, sizeof a, "/media/%s", u ? u : ""); snprintf(b, sizeof b, "/run/media/%s", u ? u : ""); const char *R[] = { a, b }; int k = 2;
#endif
  for (int i = 0; i < k; i++) { DIR *d = opendir(R[i]); struct dirent *e; if (!d) continue; while ((e = readdir(d)) && n < 6000) { char p[1400]; struct stat t; if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", R[i], e->d_name); if (stat(p, &t) || !S_ISDIR(t.st_mode)) continue;
#ifdef __APPLE__
    struct statfs v; if (t.st_dev == root.st_dev || statfs(p, &v) || (v.f_flags & MNT_RDONLY && !strcmp(v.f_fstypename, "hfs")) || !(v.f_flags & MNT_LOCAL)) continue; // not the start disk, a program's disk image or a server
#endif
    n += snprintf(o + n, sizeof o - n, "%s\t%.200s\n", p, e->d_name); } closedir(d); }
#endif
  answer(s, "200 OK", "text/plain; charset=utf-8", o, n); }
static int findanim(const char *p, int deep, char *o, size_t z) { DIR *d = opendir(p); struct dirent *e; char q[2048]; int ok = 0; if (!d) return 0; while (!ok && (e = readdir(d))) { if (e->d_name[0] == '.') continue; snprintf(q, sizeof q, "%s/%s", p, e->d_name); const char *x = strrchr(e->d_name, '.'); if (x && !strcasecmp(x, ".canim")) { snprintf(o, z, "%s", q); ok = 1; } else if (deep < 5 && isdir(q)) ok = findanim(q, deep + 1, o, z); } closedir(d); return ok; }
static void sendsplash(sock s) { char p[2048]; snprintf(p, sizeof p, "%s", setting("splash")); if (!*p && !(isdir(setting("firmware")) && findanim(setting("firmware"), 0, p, sizeof p))) { answer(s, "404 Not Found", "text/plain", "no", 2); return; } buf f = slurp(p); if (f.b && f.n < 32u << 20) answer(s, "200 OK", "application/octet-stream", f.b, f.n); else answer(s, "404 Not Found", "text/plain", "no", 2); free(f.b); }

#pragma once
// What differs between macOS, Linux and Windows for the emulator core.
#ifdef _WIN32
#define __USE_MINGW_ANSI_STDIO 1
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>
#undef far // old words of the Windows headers
#undef near
#endif
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
static wchar_t *wide(const char *s) { static __thread wchar_t w[4][2048]; static __thread int k; k = (k + 1) & 3; if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w[k], 2048)) w[k][0] = 0; return w[k]; } // file names are UTF-8 everywhere in the program
static FILE *fopen8(const char *f, const char *m) { return _wfopen(wide(f), wide(m)); }
#define fopen fopen8
static uint8_t *anon(size_t n) { return VirtualAlloc(0, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); }
static uint8_t *mapcow(const char *f, uint64_t *n) { // a file as memory; what is written stays in memory
  HANDLE h = CreateFileW(wide(f), GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0), m; LARGE_INTEGER z; if (h == INVALID_HANDLE_VALUE) return 0;
  if (!GetFileSizeEx(h, &z) || !(m = CreateFileMappingW(h, 0, PAGE_WRITECOPY, 0, 0, 0))) { CloseHandle(h); return 0; }
  *n = z.QuadPart; return MapViewOfFile(m, FILE_MAP_COPY, 0, 0, 0); }
static void nap(int us) { static int once; if (!once) { once = 1; timeBeginPeriod(1); } Sleep(us < 1000 ? 1 : us / 1000); }
#else
#include <sys/mman.h>
static uint8_t *anon(size_t n) { void *p = mmap(0, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); return p == MAP_FAILED ? 0 : p; }
static uint8_t *mapcow(const char *f, uint64_t *n) { int d = open(f, O_RDONLY); struct stat s; if (d < 0 || fstat(d, &s)) return 0; void *p = mmap(0, s.st_size, PROT_READ | PROT_WRITE, MAP_PRIVATE, d, 0); close(d); *n = s.st_size; return p == MAP_FAILED ? 0 : p; }
static void nap(int us) { usleep(us); }
#endif

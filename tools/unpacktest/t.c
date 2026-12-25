// unpack.h on its own: t <package> <folder>
#include "os.h"
#ifdef _WIN32
#include <io.h>
#include <direct.h>
#endif
#include "prep.h"
#include "unpack.h"
int main(int c, char **v) {
#ifdef _WIN32
  _setmode(1, _O_BINARY);
#endif
  int r = unpack(v[1], v[2], 0); if (r) printf("no: %s\n", why); else puts("ok"); return -r; }

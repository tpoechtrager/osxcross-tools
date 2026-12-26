//--- backtrace-symbols.c
// backtrace_symbols and backtrace_symbols_fd: the line format of Darwin ("0   image   0x... symbol + offset"). The
// image is this program, the symbol is main with offset 4 added to its address. The expected output is
// backtrace-symbols.expected (printed by this program on macOS 26).
#include <execinfo.h>
#include <ptrauth.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char** argv) {
  char* start = ptrauth_strip((char*)main, ptrauth_key_asia);
  void* frames[3] = {start + 4, start, (void*)printf};
  char** s = backtrace_symbols(frames, 3);
  int idx;
  char image[64], sym[64];
  unsigned long addr, off;
  const char* base = strrchr(argv[0], '/') ? strrchr(argv[0], '/') + 1 : argv[0];

  if (!s)
    return 1;
  for (int i = 0; i < 3; i++) {
    int n = sscanf(s[i], "%d %63s 0x%lx %63s + %lu", &idx, image, &addr, sym, &off);

    printf("%d: fields=%d idx=%d image=%s sym=%s off=%lu addr-ok=%d\n", i, n, idx, i < 2 ? (strcmp(image, base) ? "other" : "self") : "lib",
           i < 2 ? sym : "-", i < 2 ? off : 0, addr == (unsigned long)frames[i]);
  }
  printf("width: %d\n", (int)strlen(s[0]) >= 4 + 35 + 1 + 18);
  free(s);
  int p[2];
  char buf[512] = "";

  if (pipe(p))
    return 2;
  backtrace_symbols_fd(frames, 2, p[1]);
  close(p[1]);
  read(p[0], buf, sizeof buf - 1);
  printf("fd: %d lines, ends with newline=%d, first line has main + 4: %d\n", (int)(strchr(buf, '\n') ? 2 : 0),
         buf[strlen(buf) - 1] == '\n', strstr(buf, "main + 4\n") != 0);
  return 0;
}
//--- backtrace-symbols.expected
0: fields=5 idx=0 image=self sym=main off=4 addr-ok=1
1: fields=5 idx=1 image=self sym=main off=0 addr-ok=1
2: fields=5 idx=2 image=lib sym=- off=0 addr-ok=1
width: 1
fd: 2 lines, ends with newline=1, first line has main + 4: 1

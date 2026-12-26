//--- backtrace.c
/* backtrace, backtrace_symbols and backtrace_symbols_fd. The expected output is what macOS 26 prints; the addresses
   and the offsets differ between compilers and are not printed. */
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NOOPT __attribute__((noinline, optnone))

static const char* exe;
static int checks_failed;

/* Prints "index image symbol" of a line of backtrace_symbols and checks its columns and the offset. */
static void show(const char* line, void* addr) {
  int index = -1;
  char image[64] = "", sym[256] = "";
  unsigned long a = 0, off = 0;
  Dl_info d;

  if (strlen(line) < 60 || line[39] != ' ' || line[40] != '0' || line[41] != 'x' || line[58] != ' ') {
    printf("bad columns: [%s]\n", line);
    checks_failed++;
    return;
  }

  sscanf(line, "%d", &index);
  memcpy(image, line + 4, 35);
  for (int i = 34; i >= 0 && image[i] == ' '; i--)
    image[i] = 0;
  sscanf(line + 40, "%lx %255s + %lu", &a, sym, &off);

  if (a != (unsigned long)addr) {
    printf("bad address in [%s]\n", line);
    checks_failed++;
  }

  if (dladdr(addr, &d) && d.dli_sname && (unsigned long)addr - (unsigned long)d.dli_saddr != off) {
    printf("bad offset in [%s]\n", line);
    checks_failed++;
  }

  printf("%d %s %s\n", index, strcmp(image, exe) == 0 ? "<exe>" : image, sym);
}

NOOPT static void leaf(void) {
  void* f[64];
  int n = backtrace(f, 64);
  char** s = backtrace_symbols(f, n);
  int main_at = -1;

  printf("frames above start: ");
  for (int i = 0; i < n; i++)
    if (s[i] && strstr(s[i], " main + "))
      main_at = i;
  printf("%d\n", main_at + 1);

  for (int i = 0; i <= main_at; i++)
    show(s[i], f[i]);

  printf("frames after main: %s\n", n > main_at + 1 ? "yes" : "none");

  /* the same lines on a descriptor */
  int fds[2];
  char buf[4096];

  pipe(fds);
  backtrace_symbols_fd(f, 3, fds[1]);
  close(fds[1]);

  ssize_t got = read(fds[0], buf, sizeof buf - 1);

  buf[got < 0 ? 0 : got] = 0;
  close(fds[0]);

  char expect[4096] = "";

  for (int i = 0; i < 3; i++) {
    strcat(expect, s[i]);
    strcat(expect, "\n");
  }

  printf("fd output is the same: %d\n", strcmp(buf, expect) == 0);
  free(s);

  /* a short buffer and no frames */
  void* g[4];

  printf("limits: %d %d %d\n", backtrace(g, 0), backtrace(g, 1), backtrace(g, 2));
  s = backtrace_symbols(g, 0);
  printf("zero frames: %s\n", s ? "block" : "null");
  free(s);

  /* addresses in no image */
  void* bad[3] = {0, (void*)1, (void*)0x2000};

  s = backtrace_symbols(bad, 3);

  for (int i = 0; i < 3; i++)
    printf("[%s]\n", s[i]);
  free(s);
}

NOOPT static void mid(int x) {
  leaf();
  printf("mid %d\n", x);
}

NOOPT static void top(int x) {
  mid(x + 1);
  printf("top %d\n", x);
}

NOOPT static int recurse(int depth) {
  void* f[200];

  if (depth)
    return recurse(depth - 1) + 1;
  return backtrace(f, 200);
}

NOOPT static void* thread_main(void* arg) {
  void* f[16];
  int n = backtrace(f, 16);
  char** s = backtrace_symbols(f, n);

  (void)arg;
  printf("thread:");
  for (int i = 0; i < n; i++) {
    const char* p = strstr(s[i], "0x");

    p = p ? strchr(p, ' ') : NULL;
    if (p && strstr(p, "thread_main")) {
      printf(" thread_main");
      break;
    }
  }

  printf("\n");
  free(s);
  return NULL;
}

int main(int argc, char** argv) {
  (void)argc;
  exe = strrchr(argv[0], '/') ? strrchr(argv[0], '/') + 1 : argv[0];
  top(1);

  int n = recurse(40);

  printf("recursion: %s\n", n >= 42 ? "deep" : "short");

  pthread_t t;

  pthread_create(&t, NULL, thread_main, NULL);
  pthread_join(t, NULL);
  printf("checks failed: %d\n", checks_failed);
  return 0;
}
//--- backtrace.expected
frames above start: 4
0 <exe> leaf
1 <exe> mid
2 <exe> top
3 <exe> main
frames after main: yes
fd output is the same: 1
limits: 0 1 2
zero frames: block
[0   ???                                 0x0000000000000000 0x0 + 0]
[1   ???                                 0x0000000000000001 0x0 + 1]
[2   ???                                 0x0000000000002000 0x0 + 8192]
mid 2
top 1
recursion: deep
thread: thread_main
checks failed: 0

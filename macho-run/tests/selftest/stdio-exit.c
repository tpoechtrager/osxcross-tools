// Buffered output at the end of the program: exit and a return from main write it out, _exit and abort do not.
// The program starts itself with one of these modes and looks at the file that the child wrote.
// Exit 0 when all checks pass, else the number of the first failed mode.
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// The SDKs of watchOS and tvOS mark posix_spawn unavailable in <spawn.h>, but the C library has it.
extern int posix_spawn(int*, const char*, void* const*, void* const*, char* const[], char* const[]);

static void at_exit(void) {
  fputs("from atexit\n", stdout); // goes into the buffer of stdout, after main has ended
}

static int child(const char* mode, const char* path) {
  FILE* f;

  if (!strcmp(mode, "exit")) {
    f = fopen(path, "w");
    fputs("exit", f);
    exit(0);
  }

  if (!strcmp(mode, "_exit")) {
    f = fopen(path, "w");
    fputs("_exit", f);
    _exit(0);
  }

  if (!strcmp(mode, "return")) {
    f = fopen(path, "w");
    fputs("return", f);
    return 0;
  }

  if (!strcmp(mode, "stdout")) { // stdout is a file here: fully buffered
    freopen(path, "w", stdout);
    atexit(at_exit);
    printf("printf ");
    puts("puts");
    return 0;
  }

  if (!strcmp(mode, "stdout-exit")) {
    freopen(path, "w", stdout);
    putchar('x');
    exit(0);
  }

  if (!strcmp(mode, "stdout-_exit")) {
    freopen(path, "w", stdout);
    putchar('x');
    _exit(0);
  }

  if (!strcmp(mode, "many")) { // a stream that was never closed, and two that were written in turn
    FILE* g = fopen(path, "w");
    FILE* h;

    f = fopen(path, "a");
    h = fopen(path, "a");
    fputs("1", g);
    fflush(g);
    fputs("2", f);
    fputs("3", h);
    return 0;
  }

  return 99;
}

static int run(const char* self, const char* mode, const char* path, char* got, size_t size) {
  char* args[] = {(char*)self, (char*)mode, (char*)path, 0};
  char* env[] = {0};
  pid_t pid;
  int status, fd;
  long n;

  unlink(path);
  if (posix_spawn(&pid, self, 0, 0, args, env))
    return -1;
  if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status))
    return -2;

  fd = open(path, O_RDONLY);
  if (fd < 0)
    return -3;
  n = read(fd, got, size - 1);
  close(fd);
  if (n < 0)
    return -4;
  got[n] = 0;
  return (int)n;
}

int main(int argc, char** argv) {
  static const struct {
    const char *mode, *want;
  } modes[] = {
      {"exit", "exit"},       {"_exit", ""},     {"return", "return"},     {"stdout", "printf puts\nfrom atexit\n"},
      {"stdout-exit", "x"},   {"stdout-_exit", ""}, {"many", "123"},
  };
  char path[96], got[128];
  size_t i;

  if (argc == 3)
    return child(argv[1], argv[2]);

  snprintf(path, sizeof path, "/tmp/macho-run-stdio-exit-%d", (int)getpid());

  for (i = 0; i < sizeof modes / sizeof *modes; i++) {
    int n = run(argv[0], modes[i].mode, path, got, sizeof got);

    // the streams of "many" are written out in no particular order
    if (n > 1 && !strcmp(modes[i].mode, "many")) {
      int a, b;

      for (a = 0; a < n; a++)
        for (b = a + 1; b < n; b++)
          if (got[b] < got[a]) {
            char t = got[a];

            got[a] = got[b];
            got[b] = t;
          }
    }

    if (n < 0 || strcmp(got, modes[i].want)) {
      fprintf(stderr, "stdio-exit: mode %s: result %d, file \"%s\", want \"%s\"\n", modes[i].mode, n, n < 0 ? "" : got,
              modes[i].want);
      unlink(path);
      return (int)i + 1;
    }
  }

  unlink(path);
  return 0;
}

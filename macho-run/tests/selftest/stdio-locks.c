/* The locks of stdio with several threads: fflush(NULL) that waits for a stream does not stop fopen, fclose and fork in
   other threads or in the function of a stream, streams can be closed during fflush(NULL), and clearerr, fgetln and
   fscanf work on a stream that other threads use. The exit code is the number of the first check that fails. */
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static FILE *shared, *closed_by_other;
static volatile int stop, flushed, written;
static int bad, lines;

static void* flush_all(void* arg) {
  fflush(NULL);
  flushed = 1;
  return arg;
}

static void* fill_pipe(void* fp) {
  static char b[200000];
  fwrite(b, 1, sizeof(b), fp);
  fflush(fp);
  return NULL;
}

static int opens(void* cookie, const char* b, int len) {
  FILE* f = fopen("/dev/null", "w");
  (void)cookie, (void)b;
  if (f)
    fclose(f);
  if (closed_by_other)
    fclose(closed_by_other);
  closed_by_other = NULL;
  written += len;
  return len;
}

static void* opens_and_closes(void* arg) {
  int i;
  for (i = 0; i < 300; i++) {
    FILE* f = fopen("/dev/null", "w");
    if (!f || fputs("text", f) < 0 || fclose(f))
      __sync_fetch_and_add(&bad, 1);
  }
  return arg;
}

static void* flushes(void* arg) {
  while (!stop)
    fflush(NULL);
  return arg;
}

static void* clears(void* arg) {
  while (!stop)
    clearerr(shared);
  return arg;
}

static void* get_lines(void* arg) {
  size_t len;
  while (fgetln(shared, &len))
    __sync_fetch_and_add(&lines, 1);
  return arg;
}

static void* scans(void* arg) {
  int a, b;
  while (fscanf(shared, "%d %d", &a, &b) == 2) {
    if (b != a + 1)
      __sync_fetch_and_add(&bad, 1);
    __sync_fetch_and_add(&lines, 1);
  }
  return arg;
}

static int fork_works(void) {
  int s;
  pid_t p = fork();
  if (!p) {
    FILE* f = fopen("/dev/null", "w");
    _exit(f && fputs("text", f) >= 0 && !fclose(f) ? 0 : 1);
  }
  return p > 0 && waitpid(p, &s, 0) == p && s == 0;
}

int main(void) {
  pthread_t t[4];
  int fds[2], i, r, first, last;
  char* buf;
  FILE *f, *pf;

  /* A thread that holds a stream opens another one while fflush(NULL) waits for the first. */
  f = funopen(NULL, NULL, opens, NULL, NULL);
  CHECK(f && fputs("abc", f) >= 0);
  flockfile(f);
  CHECK(pthread_create(&t[0], NULL, flush_all, NULL) == 0);
  usleep(50000);
  CHECK(!flushed);
  shared = fopen("/dev/null", "r");
  CHECK(shared && fclose(shared) == 0);
  CHECK(fork_works());
  funlockfile(f);
  CHECK(pthread_join(t[0], NULL) == 0 && flushed && written == 3);

  /* The function of a stream opens and closes streams, also the one that fflush(NULL) looks at next. */
  for (i = 0; i < 2; i++) {
    closed_by_other = i ? fopen("/dev/null", "w") : NULL;
    if (closed_by_other)
      fputs("text", closed_by_other);
    CHECK(fputs("abc", f) >= 0 && fflush(NULL) == 0);
    CHECK(!closed_by_other && written == 6 + 3 * i);
  }
  closed_by_other = f; /* itself */
  CHECK(fputs("abc", f) >= 0 && fflush(NULL) == 0 && written == 12);

  /* A thread waits in write because a pipe is full, and fflush(NULL) for its stream. */
  if (!getenv("TURNS")) {
    CHECK(pipe(fds) == 0);
    pf = fdopen(fds[1], "w");
    flushed = 0;
    CHECK(pf && pthread_create(&t[0], NULL, fill_pipe, pf) == 0);
    usleep(50000);
    CHECK(pthread_create(&t[1], NULL, flush_all, NULL) == 0);
    usleep(50000);
    f = fopen("/dev/null", "r");
    CHECK(f && fclose(f) == 0 && !flushed);
    CHECK(fork_works());
    buf = malloc(200000);
    for (i = 0; i < 200000; i += r)
      CHECK((r = (int)read(fds[0], buf, 200000)) > 0);
    free(buf);
    CHECK(pthread_join(t[0], NULL) == 0 && pthread_join(t[1], NULL) == 0);
    CHECK(fclose(pf) == 0 && close(fds[0]) == 0);
  }

  stop = 0;
  for (i = 0; i < 2; i++)
    CHECK(pthread_create(&t[i], NULL, opens_and_closes, NULL) == 0);
  for (; i < 4; i++)
    CHECK(pthread_create(&t[i], NULL, flushes, NULL) == 0);
  for (i = 0; i < 5; i++)
    CHECK(fork_works());
  for (i = 0; i < 2; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  stop = 1;
  for (; i < 4; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  CHECK(bad == 0);

  /* The flags that clearerr changes hold the direction of the stream too. */
  shared = tmpfile();
  CHECK(shared && fputs("0123456789", shared) >= 0);
  stop = 0;
  CHECK(pthread_create(&t[0], NULL, clears, NULL) == 0);
  for (i = 0; i < 3000; i++) {
    char w = (char)('a' + i % 26), c = 0;
    CHECK(fseek(shared, 0, SEEK_SET) == 0 && fgetc(shared) == '0' && fseek(shared, 3, SEEK_SET) == 0);
    CHECK(fputc(w, shared) == w && fflush(shared) == 0);
    CHECK(pread(fileno(shared), &c, 1, 3) == 1 && c == w);
  }
  stop = 1;
  CHECK(pthread_join(t[0], NULL) == 0 && fclose(shared) == 0);

  for (r = 0; r < 20; r++) { /* fgetln, then fscanf */
    first = 0, last = 200;
    shared = tmpfile();
    CHECK(shared != NULL);
    for (i = first; i < last; i++)
      fprintf(shared, r % 2 ? "%d %d\n" : "%*d\n", r % 2 ? 2 * i : 5 * i + 1, r % 2 ? 2 * i + 1 : i);
    rewind(shared);
    lines = 0;
    for (i = 0; i < 3; i++)
      CHECK(pthread_create(&t[i], NULL, r % 2 ? scans : get_lines, NULL) == 0);
    for (i = 0; i < 3; i++)
      CHECK(pthread_join(t[i], NULL) == 0);
    CHECK(lines == last && bad == 0);
    CHECK(fclose(shared) == 0);
  }
  return 0;
}

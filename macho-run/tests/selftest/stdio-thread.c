// stdio under real threads: whole lines from fprintf, flockfile around several calls, concurrent readers of one
// stream, ftrylockfile, and streams that are opened, closed and flushed at the same time.
// Exit 0 when all checks pass, else the number of the first failed check.
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define THREADS 4
#define LINES 150

static char path[96];
static FILE* shared;
static volatile int failed;

static void fail(int n) {
  if (!failed)
    failed = n;
}

static void* write_lines(void* arg) {
  long id = (long)arg;
  int i;

  for (i = 0; i < LINES; i++)
    fprintf(shared, "T%ld line %d %s\n", id, i, "0123456789012345678901234567890123456789");
  return 0;
}

// Five calls that must not be torn apart by another thread.
static void* write_blocks(void* arg) {
  long id = (long)arg;
  int i, k;

  for (i = 0; i < LINES; i++) {
    flockfile(shared);
    for (k = 0; k < 10; k++)
      putc_unlocked('a' + (int)id, shared);
    fputs("-", shared);
    fputc('a' + (int)id, shared);
    fprintf(shared, "%s\n", "-end");
    funlockfile(shared);
  }

  return 0;
}

static void* read_lines(void* arg) {
  long* sum = arg;
  char line[64];

  while (fgets(line, sizeof line, shared)) {
    long v;
    char* end;

    v = strtol(line, &end, 10);
    if (*end != '\n' || end == line)
      fail(30);
    __atomic_fetch_add(sum, v, __ATOMIC_RELAXED);
  }

  return 0;
}

static void* read_chars(void* arg) {
  long* count = arg;
  int c;

  for (;;) {
    flockfile(shared);
    c = getc_unlocked(shared);
    if (c == EOF) {
      funlockfile(shared);
      break;
    }

    // the character after the one just read is part of the same lock: a pair is 'x' then 'y'
    if (c == 'x' && getc_unlocked(shared) != 'y')
      fail(40);
    funlockfile(shared);
    __atomic_fetch_add(count, 1, __ATOMIC_RELAXED);
  }

  return 0;
}

static volatile int stop;

static void* flusher(void* arg) {
  (void)arg;
  while (!stop) {
    fflush(NULL);
    sched_yield(); // threads that take turns on one CPU switch only at a call like this one or at the end of a slice
  }
  return 0;
}

static void* openers(void* arg) {
  long id = (long)arg;
  char p[128];
  int i;

  for (i = 0; i < 25; i++) {
    char buf[32];
    FILE* f;

    snprintf(p, sizeof p, "%s-%ld-%d", path, id, i);
    f = fopen(p, "w+");
    if (!f) {
      fail(50);
      return 0;
    }

    fprintf(f, "thread %ld round %d\n", id, i);
    rewind(f);
    if (!fgets(buf, sizeof buf, f) || strncmp(buf, "thread", 6))
      fail(51);
    fclose(f);
    unlink(p);
  }

  return 0;
}

static void* try_lock(void* arg) {
  int* r = arg;

  r[0] = ftrylockfile(shared); // held by main
  if (r[0] == 0)
    funlockfile(shared);
  return 0;
}

int main(void) {
  pthread_t t[THREADS + 1];
  long i, sum = 0, count = 0, want = 0;
  char line[128];
  FILE* f;
  int n;

  snprintf(path, sizeof path, "/tmp/macho-run-stdio-thread-%d", (int)getpid());

  // whole lines
  shared = fopen(path, "w");
  if (!shared)
    return 1;
  for (i = 0; i < THREADS; i++)
    pthread_create(&t[i], 0, write_lines, (void*)i);
  for (i = 0; i < THREADS; i++)
    pthread_join(t[i], 0);
  fclose(shared);
  {
    int seen[THREADS] = {0};

    f = fopen(path, "r");
    if (!f)
      return 2;
    while (fgets(line, sizeof line, f)) {
      char* end;
      long id, k;

      if (line[0] != 'T')
        return 3;
      id = strtol(line + 1, &end, 10);
      if (strncmp(end, " line ", 6))
        return 3;
      k = strtol(end + 6, &end, 10);
      if (strcmp(end, " 0123456789012345678901234567890123456789\n") || id < 0 || id >= THREADS || k != seen[id])
        return 3;
      seen[id]++;
    }

    for (i = 0; i < THREADS; i++)
      if (seen[i] != LINES)
        return 4;
    fclose(f);
  }

  // flockfile around several calls
  shared = fopen(path, "w");
  for (i = 0; i < THREADS; i++)
    pthread_create(&t[i], 0, write_blocks, (void*)i);
  for (i = 0; i < THREADS; i++)
    pthread_join(t[i], 0);
  fclose(shared);
  f = fopen(path, "r");
  n = 0;
  while (fgets(line, sizeof line, f)) {
    char c = line[0];

    if (strlen(line) != 10 + 2 + 5 || c < 'a' || c >= 'a' + THREADS || strspn(line, (char[]){c, 0}) != 10 ||
        strcmp(line + 10, (char[]){'-', c, '-', 'e', 'n', 'd', '\n', 0}))
      return 5;
    n++;
  }

  fclose(f);
  if (n != THREADS * LINES)
    return 6;

  // several readers of one stream: every line goes to exactly one of them
  f = fopen(path, "w");
  for (i = 1; i <= 3000; i++) {
    fprintf(f, "%ld\n", i);
    want += i;
  }

  fclose(f);
  shared = fopen(path, "r");
  for (i = 0; i < THREADS; i++)
    pthread_create(&t[i], 0, read_lines, &sum);
  for (i = 0; i < THREADS; i++)
    pthread_join(t[i], 0);
  fclose(shared);
  if (failed)
    return failed;
  if (sum != want)
    return 7;

  // single characters under flockfile
  f = fopen(path, "w");
  for (i = 0; i < 1500; i++)
    fputs("axyb", f);
  fclose(f);
  shared = fopen(path, "r");
  for (i = 0; i < THREADS; i++)
    pthread_create(&t[i], 0, read_chars, &count);
  for (i = 0; i < THREADS; i++)
    pthread_join(t[i], 0);
  fclose(shared);
  if (failed)
    return failed;
  if (count != 3 * 1500) // 'x' and 'y' are one read
    return 8;

  // trylock and the recursion of flockfile
  shared = fopen(path, "r");
  {
    int r[1] = {-1};
    pthread_t one;

    flockfile(shared);
    if (ftrylockfile(shared) != 0)
      return 9;
    pthread_create(&one, 0, try_lock, r);
    pthread_join(one, 0);
    if (r[0] == 0)
      return 10;
    funlockfile(shared);
    r[0] = -1;
    pthread_create(&one, 0, try_lock, r);
    pthread_join(one, 0);
    if (r[0] == 0)
      return 11;
    funlockfile(shared);
    r[0] = -1;
    pthread_create(&one, 0, try_lock, r);
    pthread_join(one, 0);
    if (r[0] != 0)
      return 12;
    fclose(shared);
  }

  // streams come and go while others are flushed
  stop = 0;
  pthread_create(&t[THREADS], 0, flusher, 0);
  for (i = 0; i < THREADS; i++)
    pthread_create(&t[i], 0, openers, (void*)i);
  for (i = 0; i < THREADS; i++)
    pthread_join(t[i], 0);
  stop = 1;
  pthread_join(t[THREADS], 0);
  unlink(path);
  return failed;
}

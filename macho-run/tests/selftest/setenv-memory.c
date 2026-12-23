/* setenv, unsetenv and putenv free the memory that they allocated and leave alone what they did not: the strings of
   putenv and of the initial environment (--env KEEP=original) and an environ of the program. With the argument
   "reference" the two checks that macOS 26 fails are skipped: putenv of a string that setenv made, and setenv in a
   child of a fork with threads. */
#include <errno.h>
#include <malloc/malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

static int failures;

static void expect(int ok, const char* what) {
  if (!ok) {
    printf("FAIL: %s\n", what);
    failures++;
  }
}

static int is(const char* name, const char* value) {
  const char* v = getenv(name);

  return value ? v && !strcmp(v, value) : !v;
}

static size_t in_use(void) {
  malloc_statistics_t st;

  malloc_zone_statistics(NULL, &st);
  return st.size_in_use;
}

static void churn(int rounds) {
  static const char* values[] = {"x", "a value of some length, longer than the first one", "", "medium value"};
  static char buffer[] = "PUT=buffer of the program";
  char name[32];

  for (int i = 0; i < rounds; i++) {
    char large[300];

    memset(large, 'v', sizeof large);
    large[i % (int)sizeof large] = 0;
    setenv("CHURN", values[i % 4], 1);
    setenv("GROWS", large, 1);
    snprintf(name, sizeof name, "NEW%d", i % 37);
    setenv(name, values[i % 3], 1);
    unsetenv(name);
    setenv("PUT", "from setenv", 1);
    putenv(buffer);
    setenv("PUT", "from setenv again", 1);
    unsetenv("PUT");
  }
}

static void* thread(void* arg) {
  char name[32], value[64], other[32];
  long id = (long)arg;

  for (int i = 0; i < 3000; i++) {
    snprintf(name, sizeof name, "THREAD%ld_%d", id, i % 5);
    snprintf(value, sizeof value, "%.*s%d", i % 40, "........................................", i);
    if (setenv(name, value, 1) || !is(name, value))
      return "setenv";
    snprintf(other, sizeof other, "THREAD%ld_%d", id, (i + 2) % 5);
    if (i % 3 == 0 && (unsetenv(other) || getenv(other)))
      return "unsetenv";
  }

  return NULL;
}

int main(int argc, char** argv) {
  int reference = argc > 1 && !strcmp(argv[1], "reference");
  const char* kept = getenv("KEEP");
  char* kept_copy;

  expect(kept && !strcmp(kept, "original"), "the initial environment");
  kept_copy = kept ? (char*)kept : "";
  expect(!setenv("KEEP", "new", 1) && is("KEEP", "new"), "replace an initial variable");
  expect(!strcmp(kept_copy, "original"), "the initial string is untouched");

  /* The value and the name may be parts of the string that goes away. */
  setenv("SELF", "0123456789", 1);
  expect(!setenv("SELF", getenv("SELF") + 3, 1) && is("SELF", "3456789"), "value from the same variable");
  setenv("SELF", getenv("SELF"), 1);
  expect(is("SELF", "3456789"), "value of itself");
  setenv("LONG", getenv("SELF"), 1);
  setenv("LONG", "short", 1);
  setenv("LONG", "now a value that is much longer than the string before it was", 1);
  expect(is("LONG", "now a value that is much longer than the string before it was"), "a longer value");
  setenv("NAME", "NAME", 1);
  expect(!unsetenv(getenv("NAME")) && is("NAME", NULL), "the name is the value of the variable");

  /* putenv: the string of the program is the variable, and it is never freed or written over. */
  {
    static char mine[64] = "MINE=first";

    expect(!putenv(mine) && getenv("MINE") == mine + 5, "putenv");
    mine[5] = 'F';
    expect(is("MINE", "First"), "a change of the putenv string");
    expect(!setenv("MINE", "second", 1) && is("MINE", "second") && !strcmp(mine, "MINE=First"), "setenv after putenv");
    expect(!putenv(mine) && is("MINE", "First"), "putenv over a setenv string");
    expect(!unsetenv("MINE") && is("MINE", NULL) && !strcmp(mine, "MINE=First"), "unsetenv of a putenv string");
    setenv("OWN", "own value", 1);
    if (!reference)
      expect(!putenv(getenv("OWN") - 4) && is("OWN", "own value"), "putenv of the string that is there");

    char* heap = strdup("HEAP=of the program");

    putenv(heap);
    setenv("HEAP", "replaced", 1);
    expect(!strcmp(heap, "HEAP=of the program"), "a putenv string of the heap is not freed");
    free(heap);
  }

  /* An environment that the program made. */
  {
    static char one[] = "ONLY=one";
    char* list[] = {one, NULL};
    char** saved = environ;

    environ = list;
    expect(is("ONLY", "one") && is("KEEP", NULL), "getenv reads a replaced environ");
    expect(!setenv("ADDED", "a", 1) && is("ADDED", "a") && is("ONLY", "one"), "setenv in a replaced environ");
    expect(!setenv("ONLY", "two", 1) && is("ONLY", "two") && !strcmp(one, "ONLY=one"), "replace in a replaced environ");
    expect(!unsetenv("ADDED") && is("ADDED", NULL), "unsetenv in a replaced environ");
    environ = list;
    expect(!unsetenv("ONLY") && !list[0], "unsetenv shifts the array of the program");
    environ = saved;
    expect(is("KEEP", "new") && is("SELF", "3456789"), "the environ before");
  }

  churn(200);

  size_t before = in_use();

  churn(20000);
  size_t after = in_use();

  expect(after < before + 64 * 1024, "the memory of replaced and removed variables is freed");
  if (after >= before + 64 * 1024 || getenv("SHOW"))
    printf("in use: %zu before, %zu after\n", before, after);
  expect(is("SELF", "3456789") && is("KEEP", "new"), "the other variables after many changes");

  {
    pthread_t t[4];

    for (long i = 0; i < 4; i++)
      pthread_create(&t[i], NULL, thread, (void*)i);

    /* A child of fork while the others hold the lock of the environment (not async-signal-safe on macOS). */
    for (int i = 0; i < (reference ? 0 : 10); i++) {
      pid_t pid = fork();
      int status = -1;

      if (pid == 0)
        _exit(setenv("CHILD", "c", 1) || !is("CHILD", "c") || unsetenv("CHILD"));
      expect(pid > 0 && waitpid(pid, &status, 0) == pid && status == 0, "setenv in a child of fork");
    }

    for (int i = 0; i < 4; i++) {
      void* r = NULL;

      pthread_join(t[i], &r);
      expect(!r, "threads");
    }
  }

  errno = 0;
  expect(setenv("A=B", "c", 1) == -1 && errno == EINVAL, "a name with =");
  puts(failures ? "setenv-memory: failed" : "setenv-memory: ok");
  return failures != 0;
}

/* Interposing of malloc, calloc, realloc and free (libinterposelibc.dylib, interpose-libc-lib.c) also reaches
   the calls inside the C library: the blocks of strdup, getline, realpath and asprintf come from the replacement,
   and fclose gives the buffer of fopen back to it. dlsym of a symbol that exists and dladdr do not call malloc.
   The replacement of _exit is also reached by exit, _Exit, quick_exit and daemon. The exit status is the number of
   the first check that failed. */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/wait.h>
#include <unistd.h>

int lib_owned(const void* p);
int lib_foreign(void);
int lib_dlsym(void);
int lib_dlfcn_mallocs(void);
int lib_memmoves(void);
void lib_exit_add(int n);
char* __strcpy_chk(char*, const char*, unsigned long);
char* __strcat_chk(char*, const char*, unsigned long);

/* The status of a child that ends in one of five ways. */
static int child_status(int way) {
  int st;
  pid_t pid = fork();

  if (pid == 0) {
    lib_exit_add(100);
    if (way == 0)
      exit(1);
    if (way == 1)
      _Exit(1);
    if (way == 2) {
      void (*quick)(int) = (void (*)(int))dlsym(RTLD_DEFAULT, "quick_exit"); /* not declared by old SDKs */
      quick(1);
    }
    if (way == 3) {
      if (daemon(1, 1) == 0) /* the parent half of daemon ends this child with _exit(0) */
        _exit(0);
    }
    _exit(1);
  }
  return pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int main(int argc, char** argv) {
  (void)argc;
  int dlfcn_mallocs = lib_dlfcn_mallocs(); /* first: before any dlsym of this thread */
  char* s = strdup("abc");
  if (!lib_owned(s) || strcmp(s, "abc"))
    return 1;
  free(s);

  FILE* f = fopen(argv[0], "r");
  if (!f)
    return 2;
/* The iOS 4.2 SDK has no getline. */
#if !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__) || __ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__ >= 40300
  char* line = 0;
  size_t cap = 0;
  if (getline(&line, &cap, f) < 0 || !lib_owned(line))
    return 2;
  free(line);
#endif
  fclose(f);

  char* r = realpath(".", 0);
  if (!r || !lib_owned(r))
    return 3;
  free(r);

  char* a = 0;
  if (asprintf(&a, "%d-%s", 42, "x") != 4 || !lib_owned(a) || strcmp(a, "42-x"))
    return 4;
  free(a);

  /* dlsym gives the replacement, and dladdr finds it in the interposer (5); lib_dlsym: 6 to 8. */
  void* m = dlsym(RTLD_DEFAULT, "malloc");
  Dl_info info;
  if (!m || !dladdr(m, &info) || !strstr(info.dli_fname, "libinterposelibc"))
    return 5;
  if (lib_dlsym())
    return 5 + lib_dlsym();

  void* c = calloc(3, 5);
  c = realloc(c, 100);
  if (!lib_owned(c))
    return 9;
  free(c);

  /* The checked strcpy and strcat of the C library reach a replaced memmove, as on macOS (an AddressSanitizer
     runtime sees the access that way). */
  char buf[16];
  int before = lib_memmoves();
  char* (*volatile cpy)(char*, const char*, unsigned long) = __strcpy_chk; /* not folded by the compiler */
  char* (*volatile cat)(char*, const char*, unsigned long) = __strcat_chk;
  cpy(buf, "ab", sizeof buf);
  cat(buf, "cd", sizeof buf);
  if (strcmp(buf, "abcd") || lib_memmoves() - before != 2)
    return 12;

  /* Buffered output would be written again by the children. */
  fflush(stdout);
  for (int way = 0; way < 5; way++)
    if (child_status(way) != (way == 3 ? 100 : 101))
      return 13 + way;
  lib_exit_add(100); /* the vfork child shares the memory */
  pid_t pid = vfork();
  if (pid == 0)
    _exit(1);
  lib_exit_add(0);
  int st;
  if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 101)
    return 18;

  if (lib_foreign())
    return 10;
  if (dlfcn_mallocs)
    return 11;
  printf("interpose-libc: ok\n");
  return 0;
}

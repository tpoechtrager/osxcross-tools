/* err_set_file, err_set_exit, err_set_exit_b, warnc, errc and the rest of err(3): the messages go to a file and the
   exit hook ends each case with longjmp. The exit code is the line of the first failed check. */
#include <err.h>
#include <errno.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static jmp_buf back;
static int code;

static void hook(int eval) {
  code = eval;
  longjmp(back, 1);
}

static void call_vwarnc(const char* fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  vwarnc(EPERM, fmt, ap);
  va_end(ap);
}

static int line_is(FILE* f, const char* want) {
  char line[128], full[128];

  snprintf(full, sizeof full, "%s: %s\n", getprogname(), want);
  return fgets(line, sizeof line, f) && !strcmp(line, full);
}

int main(void) {
  FILE* f = tmpfile();

  CHECK(f);
  setprogname("prog");
  err_set_file(f);
  err_set_exit(hook);

  warnc(ENOENT, "file %d", 1);
  warnc(EACCES, NULL);
  call_vwarnc("x");
  errno = EBADF;
  warn("w");
  warnx("plain %s", "text");

  if (!setjmp(back))
    errc(3, ENOENT, "gone");
  CHECK(code == 3);
  errno = EINVAL;
  if (!setjmp(back))
    err(4, "bad");
  CHECK(code == 4);
  if (!setjmp(back))
    errx(5, NULL);
  CHECK(code == 5);

#ifdef __BLOCKS__
  int seen = 0, *p = &seen;
  err_set_exit_b(^(int eval) {
    *p = eval;
    longjmp(back, 1);
  });
  if (!setjmp(back))
    errx(6, "block");
  CHECK(seen == 6);
#endif

  rewind(f);
  CHECK(line_is(f, "file 1: No such file or directory"));
  CHECK(line_is(f, "Permission denied"));
  CHECK(line_is(f, "x: Operation not permitted"));
  CHECK(line_is(f, "w: Bad file descriptor"));
  CHECK(line_is(f, "plain text"));
  CHECK(line_is(f, "gone: No such file or directory"));
  CHECK(line_is(f, "bad: Invalid argument"));
  CHECK(line_is(f, ""));
#ifdef __BLOCKS__
  CHECK(line_is(f, "block"));
#endif

  err_set_file(NULL);
  err_set_exit(NULL);
  errx(0, "done");
}

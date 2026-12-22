/* fparseln and fmtcheck. The exit code is the line of the first failed check. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <util.h>

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static FILE* f;

static int line_is(const char* want, size_t want_lineno, const char* delim, int flags, size_t* lineno) {
  size_t len = 99;
  char* got = fparseln(f, &len, lineno, delim, flags);
  int ok = want ? got && !strcmp(got, want) && len == strlen(want) : !got;

  free(got);
  return ok && *lineno == want_lineno;
}

static void open_text(const char* text) {
  static char copy[256];

  strcpy(copy, text);
  f = fmemopen(copy, strlen(copy), "r");
  if (!f)
    exit(1);
}

int main(void) {
  size_t n = 0;

  open_text("# only a comment\none # comment\n\ntw\\\no\\\n three\nx \\# y\\\\\nlast\\");
  CHECK(line_is("one ", 2, NULL, 0, &n));
  CHECK(line_is("", 3, NULL, 0, &n));
  CHECK(line_is("two three", 6, NULL, 0, &n));
  CHECK(line_is("x \\# y\\\\", 7, NULL, 0, &n));
  CHECK(line_is("last", 9, NULL, 0, &n));
  CHECK(line_is(NULL, 10, NULL, 0, &n));
  fclose(f);

  /* The last backslash continues the line, into the end of the file. */
  n = 0;
  open_text("a\\#b\\\\c\\d\\\n");
  CHECK(line_is("a#b\\\\c\\d", 2, NULL, FPARSELN_UNESCCOMM, &n));
  fclose(f);

  n = 0;
  open_text("a\\#b\\\\c\\d\n");
  CHECK(line_is("a#b\\cd", 1, NULL, FPARSELN_UNESCALL, &n));
  fclose(f);

  n = 0;
  open_text("k=v ; c\nl;;\n");
  CHECK(line_is("k=v ", 1, "\0\0;", 0, &n));
  CHECK(line_is("l", 2, "\0\0;", 0, &n));
  fclose(f);

  const char *good = "%s has %ld items", *fallback = "%s: %ld", *bad = "%ld has %s items";
  CHECK(fmtcheck(good, fallback) == good);
  CHECK(fmtcheck(bad, fallback) == fallback);
  CHECK(fmtcheck(NULL, fallback) == fallback);
  CHECK(fmtcheck("%i", "%d")[1] == 'i');
  CHECK(fmtcheck("%n", "%d")[1] == 'd');
  return 0;
}

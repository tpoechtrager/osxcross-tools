/* The cgetent(3) family on a capability file that the test writes. The exit code is the line of the first failed
   check. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static const char text[] =
    "# comment\n"
    "base:\\\n"
    "\t:co#80:li#24:cl=\\E[H:am:\n"
    "vt|video terminal:\\\n"
    "\t:co#132:xx@:tc=base:\n";

int main(void) {
  char path[] = "/tmp/emu-getcapXXXXXX";
  int fd = mkstemp(path);
  CHECK(fd >= 0 && write(fd, text, sizeof text - 1) == sizeof text - 1 && !close(fd));
  char* db[] = {path, NULL};
  char *buf, *s;
  long n;

  CHECK(cgetent(&buf, db, "none") == -1);
  CHECK(cgetent(&buf, db, "vt") == 0);
  CHECK(cgetmatch(buf, "video terminal") == 0 && cgetmatch(buf, "base") == -1);
  CHECK(cgetnum(buf, "co", &n) == 0 && n == 132);
  CHECK(cgetnum(buf, "li", &n) == 0 && n == 24);
  CHECK(cgetnum(buf, "zz", &n) == -1);
  CHECK(cgetstr(buf, "cl", &s) == 3 && !strcmp(s, "\033[H"));
  free(s);
  CHECK(cgetustr(buf, "cl", &s) == 4 && !strcmp(s, "\\E[H"));
  free(s);
  CHECK(cgetcap(buf, "am", ':') && !cgetcap(buf, "xx", ':'));
  free(buf);

  CHECK(cgetset("extra|one:co#1:") == 0);
  CHECK(cgetent(&buf, db, "extra") == 0 && cgetnum(buf, "co", &n) == 0 && n == 1);
  free(buf);
  CHECK(cgetset(NULL) == 0);

  int entries = 0, r;
  for (r = cgetfirst(&buf, db); r > 0; r = cgetnext(&buf, db)) {
    entries++;
    free(buf);
  }
  CHECK(r == 0 && entries == 2);
  CHECK(cgetclose() == 0);
  unlink(path);
  return 0;
}

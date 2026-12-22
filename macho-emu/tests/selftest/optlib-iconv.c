// A program that links /usr/lib/libiconv.2.dylib (OPTLIBS=iconv): conversions through the library, the functions that
// only Apple's libiconv has, and an unknown encoding. The exit code is the number of the first failed check.
#include <errno.h>
#include <iconv.h>
#include <string.h>

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static int seen_utf8;
static int one(unsigned int count, const char* const* names, void* data) {
  (void)data;
  for (unsigned int i = 0; i < count; i++)
    if (!strcmp(names[i], "UTF-8"))
      seen_utf8 = 1;
  return 0;
}

int main(void) {
  char in[] = "Gr\xc3\xbc\xc3\x9f" "e", out[64];
  char *ip = in, *op = out;
  size_t il = strlen(in), ol = sizeof out;
  iconv_t cd = iconv_open("ISO-8859-1", "UTF-8");

  CHECK(cd != (iconv_t)-1);
  CHECK(iconv(cd, &ip, &il, &op, &ol) == 0 && il == 0);
  CHECK(op - out == 5 && !memcmp(out, "Gr\xfc\xdf" "e", 5));
  CHECK(iconv_close(cd) == 0);
  CHECK(iconv_open("EBCDIC-NONE", "UTF-8") == (iconv_t)-1 && errno == EINVAL);
#ifdef __ICONV_F_HIDE_INVALID // iconv.h of the newer SDKs; the older ones have the header of GNU libiconv
  CHECK(!strcmp(iconv_canonicalize("utf8"), "UTF-8"));
  iconvlist(one, 0);
  CHECK(seen_utf8);
  iconv_allocation_t room;
  CHECK(iconv_open_into("UTF-16LE", "UTF-8", &room) == 0);
  ip = in, il = strlen(in), op = out, ol = sizeof out;
  CHECK(iconv((iconv_t)&room, &ip, &il, &op, &ol) == 0 && op - out == 10 && out[4] == (char)0xfc);
  int on = 1;
  CHECK(iconvctl((iconv_t)&room, ICONV_SET_TRANSLITERATE, &on) == 0);
#endif
  return 0;
}

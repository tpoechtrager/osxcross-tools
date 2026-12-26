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

// Each name converts the UTF-8 text to these bytes and back.
static const struct {
  const char *name, *utf8, *bytes;
} more[] = {{"KOI8-R", "\xd0\x9c\xd0\xb8\xd1\x80", "\xed\xc9\xd2"},
            {"EUC-JP", "\xe6\x97\xa5\xe6\x9c\xac", "\xc6\xfc\xcb\xdc"},
            {"GB18030", "\xe4\xb8\xad\xe6\x96\x87", "\xd6\xd0\xce\xc4"},
            {"UTF-8-MAC", "\xc3\xa9", "e\xcc\x81"}};

static int convert(const char* to, const char* from, const char* in, const char* want) {
  char buf[64], *ip = (char*)in, *op = buf;
  size_t il = strlen(in), ol = sizeof buf;
  iconv_t cd = iconv_open(to, from);
  if (cd == (iconv_t)-1)
    return 0;
  int ok = iconv(cd, &ip, &il, &op, &ol) == 0 && (size_t)(op - buf) == strlen(want) && !memcmp(buf, want, op - buf);
  return !iconv_close(cd) && ok;
}

static int seen_utf8, seen_koi8;
static int one(unsigned int count, const char* const* names, void* data) {
  (void)data;
  for (unsigned int i = 0; i < count; i++)
    if (!strcmp(names[i], "UTF-8"))
      seen_utf8 = 1;
    else if (!strcmp(names[i], "KOI8-R"))
      seen_koi8 = 1;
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
  for (size_t i = 0; i < sizeof more / sizeof *more; i++) {
    CHECK(convert(more[i].name, "UTF-8", more[i].utf8, more[i].bytes));
    CHECK(convert("UTF-8", more[i].name, more[i].bytes, more[i].utf8));
  }
#ifdef __ICONV_F_HIDE_INVALID // iconv.h of the newer SDKs; the older ones have the header of GNU libiconv
  CHECK(!strcmp(iconv_canonicalize("utf8"), "UTF-8"));
  iconvlist(one, 0);
  CHECK(seen_utf8 && seen_koi8);
  CHECK(!strcmp(iconv_canonicalize("csKOI8R"), "KOI8-R") && !strcmp(iconv_canonicalize("eucJP"), "EUC-JP"));
  CHECK(!strcmp(iconv_canonicalize("gb18030"), "GB18030"));
  CHECK(!strcmp(iconv_canonicalize("utf-8-mac"), "UTF-8-MAC"));
  iconv_allocation_t room;
  CHECK(iconv_open_into("UTF-16LE", "UTF-8", &room) == 0);
  ip = in, il = strlen(in), op = out, ol = sizeof out;
  CHECK(iconv((iconv_t)&room, &ip, &il, &op, &ol) == 0 && op - out == 10 && out[4] == (char)0xfc);
  int on = 1;
  CHECK(iconvctl((iconv_t)&room, ICONV_SET_TRANSLITERATE, &on) == 0);
#endif
  return 0;
}

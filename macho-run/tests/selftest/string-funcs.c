// string.h and strings.h: return values and results as macOS 26 gives them. Output is compared with string-funcs.expected.
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

char* strchrnul(const char*, int); // the iPhoneOS 11.4 SDK does not declare it

// A string the compiler cannot see through: the library function runs, not a constant fold.
static const char* opaque(const char* s) {
  const char* volatile v = s;
  return v;
}
#define O(s) opaque(s)

static void dump(const char* tag, const void* p, size_t n) {
  const unsigned char* b = p;
  size_t i;

  printf("%s [", tag);
  for (i = 0; i < n; i++) {
    if (b[i] >= 32 && b[i] < 127 && b[i] != '\\')
      putchar(b[i]);
    else
      printf("\\x%02x", b[i]);
  }
  printf("]\n");
}

#define V(x) printf("%s = %d\n", #x, (int)(x))
#define Z(x) printf("%s = %ld\n", #x, (long)(x))
#define PF(x)                                  \
  do {                                         \
    const char* r_ = (x);                      \
    if (r_)                                    \
      printf("%s = +%ld\n", #x, (long)(r_ - base)); \
    else                                       \
      printf("%s = NULL\n", #x);               \
  } while (0)

int main(void) {
  char b[64], c[64];
  const char* base;

  // Comparisons return the difference of the first differing bytes (unsigned), except memcmp/wmemcmp variants below.
  V(strcmp(O("a"), O("z")));
  V(strcmp(O("z"), O("a")));
  V(strcmp(O("\xe4"), O("a")));
  V(strcmp(O(""), O("a")));
  V(strcmp(O("ab"), O("abc")));
  V(strcmp(O("abc"), O("ab")));
  V(strcmp(O("\x80"), O("\x7f")));
  V(strcmp(O("a"), O("a\xe4")));
  V(strncmp(O("a"), O("z"), 1));
  V(strncmp(O("abc"), O("ab"), 2));
  V(strncmp(O("abc"), O("ab"), 3));
  V(strncmp(O("ab"), O("abc"), 5));
  V(strncmp(O("a"), O("z"), 0));
  V(memcmp(O("a"), O("z"), 1));
  V(memcmp(O("\xe4"), O("a"), 1));
  V(memcmp(O("abc"), O("abd"), 3));
  V(memcmp(O("\xff"), O("\x01"), 1));
  V(memcmp(O("\x01\x02\x03\x04\x05\x06\x07\x08\x09"), O("\x01\x02\x03\x04\x05\x06\x07\x08\x0b"), 9));
  V(memcmp(O("a"), O("b"), 0));
  V(strcasecmp(O("a"), O("Z")));
  V(strcasecmp(O("Z"), O("a")));
  V(strcasecmp(O("ABC"), O("abc")));
  V(strcasecmp(O("abc"), O("ab")));
  V(strcasecmp(O("\xe4"), O("a")));
  V(strcasecmp(O("_"), O("a")));
  V(strcasecmp(O("["), O("a")));
  V(strncasecmp(O("abcX"), O("ABCy"), 3));
  V(strncasecmp(O("abcX"), O("ABCy"), 4));
  V(strncasecmp(O("a"), O("Z"), 1));
  V(strcoll(O("a"), O("z")));
  V(strcoll(O("z"), O("a")));
  V(strcoll(O("\xe4"), O("a")));
  V(strcoll(O("ab"), O("abc")));
  V(strncmp(O("ab"), O("ac"), 2));
  V(bcmp(O("a"), O("a"), 1));
  V(bcmp(O("a"), O("b"), 1) != 0);

  // Copying and concatenation.
  memset(b, 'z', sizeof b);
  Z(strlcpy(b, O("hello"), 4));
  dump("strlcpy4", b, 6);
  Z(strlcpy(b, O("hello"), 0));
  Z(strlcpy(b, O("hi"), sizeof b));
  dump("strlcpy", b, 4);
  strcpy(b, "ab");
  Z(strlcat(b, O("cdef"), 5));
  dump("strlcat5", b, 7);
  strcpy(b, "ab");
  Z(strlcat(b, O("cd"), 2));
  Z(strlcat(b, O("cd"), 1));
  Z(strlcat(b, O("cd"), 0));
  Z(strlcat(b, O("cd"), 10));
  dump("strlcat", b, 6);
  memset(b, 'z', sizeof b);
  strncpy(b, O("ab"), 5);
  dump("strncpy pad", b, 7);
  memset(b, 'z', sizeof b);
  strncpy(b, O("abcdef"), 3);
  dump("strncpy cut", b, 5);
  memset(b, 'z', sizeof b);
  strcpy(b, "ab");
  strncat(b, O("cdef"), 2);
  dump("strncat", b, 7);
  strncat(b, O("x"), 0);
  dump("strncat 0", b, 7);
  base = b;
  PF(stpcpy(b, O("hello")));
  memset(c, 'z', sizeof c);
  base = c;
  PF(stpncpy(c, O("hi"), 5));
  dump("stpncpy", c, 7);
  PF(stpncpy(c, O("hello"), 3));
  PF(memccpy(c, O("abcdef"), 'd', 6));
  dump("memccpy", c, 6);
  PF(memccpy(c, O("abcdef"), 'x', 3));
  PF(memccpy(c, O("abcdef"), 'a', 3));
  memset(c, 'z', sizeof c);
  base = c;
  memmove(b, "0123456789", 11);
  memmove(b + 2, b, 6);
  dump("memmove fwd", b, 11);
  memmove(b, b + 2, 6);
  dump("memmove back", b, 11);
  {
    char* d = strdup(O("dup"));
    char* n = strndup(O("duplicate"), 3);
    char* n2 = strndup(O("ab"), 10);
    printf("strdup [%s] strndup [%s] [%s]\n", d, n, n2);
    free(d);
    free(n);
    free(n2);
  }
  memset(b, 0, sizeof b);
  strcpy(b, "0123456789");
  swab("abcdefgh", c, 8);
  dump("swab", c, 8);
  swab("abcdefg", c, 7);
  dump("swab odd", c, 7);
  swab("abcd", c, 0);
  swab("abcd", c, -2);
  memset(b, 'x', 8);
  memset_pattern4(b, "ab", 6);
  dump("pattern4", b, 8);
  memset_pattern8(b, "01234567", 11);
  dump("pattern8", b, 12);
  memset_pattern16(b, "0123456789abcdef", 20);
  dump("pattern16", b, 22);

  // Searching.
  base = "hello world";
  PF(strchr(base, 'o'));
  PF(strchr(base, 'x'));
  PF(strchr(base, 0));
  PF(strchr(base, 'o' + 256));
  PF(strrchr(base, 'o'));
  PF(strrchr(base, 0));
  PF(strrchr(base, 'h'));
  PF(strstr(base, "wor"));
  PF(strstr(base, ""));
  PF(strstr(base, "xyz"));
  PF(strstr(base, "d"));
  PF(strcasestr(base, "WOR"));
  PF(strcasestr(base, ""));
  PF(strnstr(base, "wor", 8));
  PF(strnstr(base, "wor", 9));
  PF(strnstr(base, "", 3));
  PF(strnstr(base, "o w", 100));
  PF(strpbrk(base, "wo"));
  PF(strpbrk(base, "xyz"));
  PF(strpbrk(base, ""));
  PF(memchr(base, 'w', 11));
  PF(memchr(base, 'w', 6));
  PF(memchr(base, 0, 12));
  PF(memchr(base, 0, 11));
  PF(memmem(base, 11, "o w", 3));
  PF(memmem(base, 11, "", 0));
  PF(memmem(base, 3, "llo", 3));
  PF(memmem(base, 4, "llo", 3));
  PF(memmem(base, 0, "a", 1));
  PF(memmem(base, 11, "hello world!", 12));
  PF(strchrnul(base, 'w'));
  PF(strchrnul(base, 'x'));
  Z(strspn(base, "helo"));
  Z(strcspn(base, "ow"));
  Z(strspn(base, ""));
  Z(strcspn(base, ""));
  Z(strspn("", "a"));
  Z(strlen(O("")));
  Z(strlen(O("hello")));
  Z(strnlen(O("hello"), 3));
  Z(strnlen(O("hello"), 10));
  Z(strnlen(O("hello"), 0));
  V(ffs(0));
  V(ffs(1));
  V(ffs(0x80));
  V(ffs(-1));
  V(ffs(0x80000000));
  V(ffsl(0));
#if defined(__LP64__) // string-funcs.expected32 has the other lines
  V(ffsl(0x100000000L));
#endif
  V(ffsll(0x8000000000000000LL));
  V(fls(0));
  V(fls(1));
  V(fls(0x80));
  V(fls(-1));
#if defined(__LP64__)
  V(flsl(0x100000000L));
#endif
  V(flsll(0x8000000000000000LL));

  // Tokenizing.
  {
    char s[64], *p, *save, *q;
    int i;

    strcpy(s, "  ,a,,b ;c  ");
    for (p = strtok(s, " ,;"); p; p = strtok(NULL, " ,;"))
      printf("strtok [%s]\n", p);
    V(strtok(NULL, ",") == NULL);
    strcpy(s, ",,,");
    V(strtok(s, ",") == NULL);
    strcpy(s, "a,b;;c");
    for (p = strtok_r(s, ",;", &save); p; p = strtok_r(NULL, ",;", &save))
      printf("strtok_r [%s]\n", p);
    strcpy(s, ",a,,b,");
    q = s;
    for (i = 0; i < 6; i++) {
      p = strsep(&q, ",");
      printf("strsep %d [%s] rest=%s\n", i, p ? p : "(null)", q ? "yes" : "NULL");
    }
    q = NULL;
    V(strsep(&q, ",") == NULL);
    strcpy(s, "abc");
    q = s;
    p = strsep(&q, "");
    printf("strsep empty delim [%s] q=%s\n", p, q ? "yes" : "NULL");
    strcpy(s, "a b");
    q = s;
    p = strsep(&q, " \t");
    printf("strsep [%s] [%s]\n", p, q);
  }

  // Case and ctype are for the C locale: ASCII only.
  {
    int ch, bits = 0;

    for (ch = -1; ch < 256; ch++) {
      bits = 0;
      if (isalpha(ch))
        bits |= 1;
      if (isdigit(ch))
        bits |= 2;
      if (isspace(ch))
        bits |= 4;
      if (isupper(ch))
        bits |= 8;
      if (islower(ch))
        bits |= 16;
      if (ispunct(ch))
        bits |= 32;
      if (isprint(ch))
        bits |= 64;
      if (iscntrl(ch))
        bits |= 128;
      if (isxdigit(ch))
        bits |= 256;
      if (isblank(ch))
        bits |= 512;
      if (isgraph(ch))
        bits |= 1024;
      if (isalnum(ch))
        bits |= 2048;
      if (isascii(ch))
        bits |= 4096;
      printf("ctype %d: %x upper=%d lower=%d\n", ch, bits, toupper(ch), tolower(ch));
    }
  }

  // Errors of the number to string side live in errno-strings; these are the BSD functions with limits.
  {
    char* e;
    char buf[8];

    errno = 0;
    e = strerror(EDOM);
    printf("strerror(EDOM) = %s\n", e);
    Z(snprintf(buf, sizeof buf, "%s", O("a long string")));
    dump("snprintf cut", buf, 8);
  }
  return 0;
}

/* strlen, strnlen, strcpy, stpcpy, strncpy, strcmp, strncmp, strchr, strrchr and strstr against loops over the bytes.
   The vector code reads past the end of a string: the strings start and end at pages without access. */
#include "string-check.h"

extern size_t strnlen(const char*, size_t); /* the iPhoneOS 4.2 SDK does not declare it */

DECLARE(strlen);
DECLARE(strnlen);
DECLARE(strcpy);
DECLARE(stpcpy);
DECLARE(strncpy);
DECLARE(strcmp);
DECLARE(strncmp);
DECLARE(strchr);
DECLARE(strrchr);
DECLARE(strstr);

static size_t next_length(size_t n) {
  return n + (n < 70 ? 1 : n < 300 ? 13 : 149);
}

static const char* char_of(const char* s, int c, int last) {
  const char* r = 0;

  for (;; s++) {
    if (*s == (char)c) {
      r = s;
      if (!last)
        return r;
    }
    if (!*s)
      return r;
  }
}

static void fill(char* s, size_t n) {
  for (size_t i = 0; i < n; i++)
    s[i] = (char)(1 + rnd() % 255);
  s[n] = 0;
}

static void one_string(char* s, size_t len, char* d) {
  CHECK(OPAQUE(strlen)(s) == len);
  CHECK(OPAQUE(strnlen)(s, (size_t)-1) == len);

  size_t lim = rnd() % (len + 3);

  CHECK(OPAQUE(strnlen)(s, lim) == (lim < len ? lim : len));

  for (int j = 0; j < 3; j++) {
    int c = j ? (int)rnd() % 768 - 384 : 0;

    CHECK(OPAQUE(strchr)(s, c) == char_of(s, c, 0));
    CHECK(OPAQUE(strrchr)(s, c) == char_of(s, c, 1));
  }
  if (len) {
    int c = s[rnd() % len];

    CHECK(OPAQUE(strchr)(s, c) == char_of(s, c, 0));
    CHECK(OPAQUE(strrchr)(s, c) == char_of(s, c, 1));
  }

  /* Copies that end at the last byte of D, and one byte before it. */
  for (size_t back = 0; back < 2; back++) {
    char* t = d + SIZE - len - 1 - back;

    for (size_t i = 0; i <= len + back; i++)
      t[i] = 0x44;
    t[-1] = 0x33;
    CHECK(OPAQUE(strcpy)(t, s) == t);
    for (size_t i = 0; i <= len; i++)
      CHECK(t[i] == s[i]);
    CHECK(t[-1] == 0x33 && (!back || t[len + 1] == 0x44));
    for (size_t i = 0; i <= len + back; i++)
      t[i] = 0x44;
    CHECK(OPAQUE(stpcpy)(t, s) == t + len);
    for (size_t i = 0; i <= len; i++)
      CHECK(t[i] == s[i]);
    CHECK(t[-1] == 0x33 && (!back || t[len + 1] == 0x44));
  }

  size_t sizes[] = {0, 1, len / 2, len, len + 1, len + 9, len + 40, len + 200, len + 600};

  for (int k = 0; k < 9; k++) {
    size_t n = sizes[k];
    char* t = d + SIZE - n;

    for (size_t i = 0; i < n + 8; i++)
      t[(long)i - 8] = 0x55;
    CHECK(OPAQUE(strncpy)(t, s, n) == t);
    for (size_t i = 0; i < n; i++)
      CHECK(t[i] == (i < len ? s[i] : 0));
    CHECK(t[-1] == 0x55);
  }
}

/* The difference of the first differing bytes; the two strings have their own alignment and end of page. */
static void two_strings(char* a, char* b, size_t len) {
  for (int j = 0; j < 4; j++) {
    size_t shift = j ? rnd() % 40 : 0;
    char* x = j == 3 ? a + rnd() % 40 : a + SIZE - 1 - len;
    char* y = j == 3 ? b + rnd() % 40 : b + SIZE - 1 - len - shift;

    fill(x, len);
    for (size_t i = 0; i <= len; i++)
      y[i] = x[i];
    CHECK(OPAQUE(strcmp)(x, y) == 0);
    CHECK(OPAQUE(strncmp)(x, y, (size_t)-1) == 0);
    for (int t = 0; t < 4 && len; t++) {
      size_t k = t ? rnd() % len : len - 1;
      char old = y[k];

      y[k] = t == 1 ? 0 : (char)(1 + (unsigned char)old % 255);

      int diff = (unsigned char)x[k] - (unsigned char)y[k];

      CHECK(OPAQUE(strcmp)(x, y) == diff);
      CHECK(OPAQUE(strcmp)(y, x) == -diff);
      CHECK(OPAQUE(strncmp)(x, y, (size_t)-1) == diff);
      CHECK(OPAQUE(strncmp)(x, y, k + 1) == diff);
      CHECK(OPAQUE(strncmp)(x, y, k) == 0);
      y[k] = old;
    }
  }
}

/* A place for LEN + 1 bytes: OFF bytes behind the start of the pages (WHERE 0), OFF bytes before their end (1), or
   across a page of 4096 bytes (2). */
static char* place(char* p, size_t len, size_t off, int where) {
  if (where == 2)
    return p + 4096 - (off * 11 + len) % (len + 1);
  return where ? p + SIZE - 1 - off - len : p + off;
}

/* Every length up to 320 at every offset from a multiple of 64, with NULs before the string and characters after its NUL
   where there is room; the second string and the copy have offsets of their own. */
static void offsets(char* a, char* b, char* d) {
  for (size_t off = 0; off < 64; off++)
    for (size_t len = 0; len <= 320; len++)
      for (int where = 0; where < 3; where++) {
        char* s = place(a, len, off, where);
        char* t = place(b, len, rnd() % 64, (int)(rnd() % 3));
        size_t before = where || off > 7 ? 8 : off, after = where != 1 || off > 7 ? 8 : off;

        for (size_t i = 0; i < before; i++)
          s[(long)(i - before)] = 0;
        for (size_t i = 0; i < len; i++)
          s[i] = t[i] = (char)('a' + i % 23);
        for (size_t i = 1; i <= after; i++)
          s[len + i] = 'y';
        s[len] = t[len] = 0;
        CHECK(OPAQUE(strlen)(s) == len);
        CHECK(OPAQUE(strchr)(s, 0) == s + len);
        CHECK(!OPAQUE(strchr)(s, 'y'));
        CHECK(OPAQUE(strnlen)(s, (size_t)-1) == len);
        CHECK(OPAQUE(strnlen)(s, len + 1) == len);
        CHECK(OPAQUE(strcmp)(s, t) == 0);
        CHECK(OPAQUE(strncmp)(s, t, len + 7) == 0);
        if (len) {
          size_t k = rnd() % len;
          char old = t[k];

          CHECK(OPAQUE(strnlen)(s, k) == k);
          t[k] = 'z';
          CHECK(OPAQUE(strchr)(t, 'z') == t + k);
          CHECK(OPAQUE(strcmp)(s, t) == old - 'z');
          CHECK(OPAQUE(strncmp)(t, s, len) == 'z' - old);
          CHECK(OPAQUE(strncmp)(s, t, k) == 0);
          t[k] = 0;
          CHECK(OPAQUE(strcmp)(s, t) == old);
          CHECK(OPAQUE(strncmp)(t, s, k + 1) == -old);
        }

        char* u = place(d, len, rnd() % 64 + 8, (int)(rnd() % 3));

        for (int kind = 0; kind < 3; kind++) {
          size_t n = kind == 2 && len ? rnd() % len : len + 1, bad = 0;

          for (size_t i = 0; i < len + 9; i++)
            u[(long)i - 8 + (kind == 2)] = 0x44;
          if (kind == 2)
            CHECK(OPAQUE(strncpy)(u, s, n) == u);
          else if (kind)
            CHECK(OPAQUE(stpcpy)(u, s) == u + len);
          else
            CHECK(OPAQUE(strcpy)(u, s) == u);
          for (size_t i = 0; i < n; i++)
            bad += u[i] != s[i];
          CHECK(!bad && u[-1] == 0x44 && (n > len || u[n] == 0x44));
        }
      }
}

/* Characters without a NUL up to the end of the pages: the limit alone ends the function. */
static void limits(char* a, char* b, char* d) {
  for (size_t n = 0; n <= 700; n++) {
    char *s = a + SIZE - n, *t = b + SIZE - n, *u = d + SIZE - n;
    size_t bad = 0;

    for (size_t i = 0; i < n; i++) {
      s[i] = t[i] = b[n % 64 + i] = (char)('a' + i % 23);
      u[i] = 0;
    }
    CHECK(OPAQUE(strnlen)(s, n) == n);
    CHECK(OPAQUE(strncmp)(s, t, n) == 0);
    CHECK(OPAQUE(strncmp)(s, b + n % 64, n) == 0);
    CHECK(OPAQUE(strncpy)(u, s, n) == u);
    for (size_t i = 0; i < n; i++)
      bad += u[i] != s[i];
    CHECK(!bad);
  }
}

static void needles(char* a, char* b) {
  for (int round = 0; round < 2500; round++) {
    size_t n = rnd() % (round % 16 ? 100 : 900), m = rnd() % ((round & 1) ? 24 : 300);
    unsigned abc = 1 + rnd() % 4;
    char *h = round % 5 ? a + SIZE - n - 1 : a + rnd() % 20, *p = round % 3 ? b + SIZE - m - 1 : b + rnd() % 20;

    for (size_t i = 0; i < n; i++)
      h[i] = (char)('a' + rnd() % abc);
    for (size_t i = 0; i < m; i++)
      p[i] = (char)('a' + rnd() % abc);
    h[n] = p[m] = 0;
    if (m <= n && (rnd() & 1)) {
      size_t at = rnd() % (n - m + 1);

      for (size_t i = 0; i < m; i++)
        h[at + i] = p[i];
    }

    const char* want = m ? 0 : h;

    for (size_t i = 0; i + m <= n && !want; i++) {
      size_t k = 0;

      while (k < m && h[i + k] == p[k])
        k++;
      if (k == m)
        want = h + i;
    }
    CHECK(OPAQUE(strstr)(h, p) == want);
  }
}

/* Long strings, which are tested in groups of blocks: one or two characters in them, at every position of a group. */
static void long_strings(char* a, char* d) {
  for (size_t at = 0; at < 700; at += 1 + at / 97) {
    size_t len = 700 + rnd() % 3000;
    char* s = a + SIZE - 1 - len - rnd() % 2 * (rnd() % 500);

    for (size_t i = 0; i < len; i++)
      s[i] = 'a';
    s[len] = 0;
    CHECK(!OPAQUE(strchr)(s, 'b') && !OPAQUE(strrchr)(s, 'b'));
    s[at] = 'b';
    CHECK(OPAQUE(strchr)(s, 'b') == s + at && OPAQUE(strrchr)(s, 'b') == s + at);
    s[len - 1 - at] = 'b';

    size_t lo = at < len - 1 - at ? at : len - 1 - at;

    CHECK(OPAQUE(strchr)(s, 'b') == s + lo && OPAQUE(strrchr)(s, 'b') == s + (len - 1 - lo));
    CHECK(OPAQUE(strlen)(s) == len);
    CHECK(OPAQUE(strcpy)(d, s) == d && OPAQUE(strcmp)(d, s) == 0);
  }
}

static void run_checks(void) {
  char *a = guarded(), *b = guarded(), *d = guarded();

  for (size_t len = 0; len <= 1200; len = next_length(len)) {
    char* s = a + SIZE - 1 - len;

    fill(s, len);
    one_string(s, len, d);
    two_strings(a, b, len);
  }

  /* Strings at every offset from the start and the end of a page. */
  for (size_t off = 0; off < 70; off++)
    for (size_t len = 0; len < 70; len++) {
      char* s = a + off;

      fill(s, len);
      CHECK(OPAQUE(strlen)(s) == len);
      CHECK(OPAQUE(strchr)(s, 0) == s + len);
      CHECK(OPAQUE(strcmp)(s, s) == 0);
      s = a + SIZE - 1 - off - len;
      fill(s, len);
      for (size_t i = len + 1; i <= len + off; i++)
        s[i] = 'y';
      CHECK(OPAQUE(strlen)(s) == len);
      CHECK(OPAQUE(strnlen)(s, len + 100) == len);
      CHECK(OPAQUE(strrchr)(s, 0) == s + len);

      const char* r = OPAQUE(strstr)(s, "yy"); /* not the bytes behind the NUL */

      CHECK(!r || r + 1 < s + len);
    }

  offsets(a, b, d);
  limits(a, b, d);
  needles(a, b);
  long_strings(a, d);
}

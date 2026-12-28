/* memmove, memcpy, memset, memset_pattern4/8/16, memcmp, bcmp, memchr and memmem against loops over the bytes: lengths
   around the block sizes of the vector code, all overlaps, and buffers that start or end at a page without access. */
#include "string-check.h"
#include <strings.h>

/* The iPhoneOS 4.2 SDK does not declare them. */
extern void* memmem(const void*, size_t, const void*, size_t);

DECLARE(memmove);
DECLARE(memcpy);
DECLARE(memset);
DECLARE(memcmp);
DECLARE(bcmp);
DECLARE(memchr);
DECLARE(memmem);
DECLARE(memset_pattern4);
DECLARE(memset_pattern8);
DECLARE(memset_pattern16);

static void same(const char* a, const char* b, size_t n, int line) {
  size_t i = 0;

  while (i < n && a[i] == b[i])
    i++;
  check(i == n, "same bytes", line);
}
#define SAME(a, b, n) same((a), (b), (n), __LINE__)

static size_t next_length(size_t n) {
  return n + (n < 140 ? 1 : n < 290 ? 7 : 61);
}

static void moves(void) {
  static char x[2048], y[2048], q[2048];

  for (int i = 0; i < 2048; i++)
    q[i] = (char)(i * 37 + (i >> 5));
  for (size_t n = 0; n < 700; n = next_length(n))
    for (int o = -300; o <= 300; o += abs(o) < 34 ? 1 : 19)
      for (int a = 0; a < 33; a += 11) {
        for (int i = 0; i < 1400; i++)
          x[i] = y[i] = q[i];

        char* d = x + 400 + a + o;
        void* r = (o & 1) ? OPAQUE(memmove)(d, x + 400 + a, n) : OPAQUE(memcpy)(d, x + 400 + a, n);

        for (size_t i = 0; i < n; i++)
          y[400 + a + o + i] = q[400 + a + i];
        CHECK(r == d);
        SAME(x, y, 1400);
      }

  char *g = guarded(), *h = guarded();

  for (size_t n = 0; n < 1000; n = next_length(n)) {
    for (size_t i = 0; i < n; i++)
      g[SIZE - n + i] = g[i] = (char)(i * 3 + n);
    OPAQUE(memmove)(h + SIZE - n, g + SIZE - n, n);
    SAME(h + SIZE - n, g + SIZE - n, n);
    OPAQUE(memcpy)(h, g, n);
    SAME(h, g, n);
  }
}

static void fills(void) {
  static char x[1600];
  char* g = guarded();

  for (size_t n = 0; n < 1000; n = next_length(n))
    for (int a = 0; a < 66; a += 5) {
      for (int i = 0; i < 1200; i++)
        x[i] = 0x11;
      CHECK(OPAQUE(memset)(x + 100 + a, 0x1a5, n) == x + 100 + a);
      for (size_t i = 0; i < 1200; i++)
        CHECK(x[i] == (i >= (size_t)100 + a && i < 100 + a + n ? (char)0xa5 : 0x11));
      OPAQUE(memset)(g + SIZE - n, (int)n, n);
      OPAQUE(memset)(g, (int)n, n);
    }
}

/* Every length up to 320 at every offset from a multiple of 64, with the bytes next to the destination: one copy or fill
   near the start of the pages, one near their end. */
static void offsets(void) {
  char *s = guarded(), *d = guarded();

  for (size_t i = 0; i < SIZE; i++)
    s[i] = (char)(i * 13 + (i >> 8));
  for (size_t off = 0; off < 64; off++)
    for (size_t n = 0; n <= 320; n++)
      for (int end = 0; end < 2; end++) {
        size_t from = (off * 5 + n) % 64;
        char* p = end ? s + SIZE - n - from : s + from;
        char* t = end ? d + SIZE - n - off : d + off;
        size_t before = end || off > 8 ? 8 : off, after = !end || off > 8 ? 8 : off;

        for (int fill = 0; fill < 2; fill++) {
          for (size_t i = 0; i < before + n + after; i++)
            t[i - before] = 0x5a;
          CHECK((fill ? OPAQUE(memset)(t, (int)n | 0x81, n) : OPAQUE(memcpy)(t, p, n)) == t);
          if (fill) {
            size_t bad = 0;

            for (size_t i = 0; i < n; i++)
              bad += t[i] != (char)(n | 0x81);
            CHECK(!bad);
          } else {
            SAME(t, p, n);
          }
          for (size_t i = 0; i < before; i++)
            CHECK(t[i - before] == 0x5a);
          for (size_t i = 0; i < after; i++)
            CHECK(t[n + i] == 0x5a);
        }
      }

  /* Longer ones, with overlaps in both directions. */
  for (size_t n = 700; n < 20000; n += n / 7)
    for (long by = -200; by <= 200; by += 1 + (by & 7)) {
      size_t at = 300 + n % 64;

      for (size_t i = 0; i < n + 600; i++)
        d[i] = s[i];
      OPAQUE(memmove)(d + at + by, d + at, n);
      SAME(d, s, at + by);
      SAME(d + at + by, s + at, n);
      SAME(d + at + by + n, s + at + by + n, 600 - at - by);
      OPAQUE(memset)(d + at, 0, n);

      size_t zeros = 0;

      while (!d[at + zeros] && zeros < n)
        zeros++;
      CHECK(zeros == n);
    }
}

/* memchr and memcmp at the same lengths and offsets: the byte at every place, and the same byte right before and right
   behind the range. */
static void find_offsets(void) {
  char *a = guarded(), *b = guarded();

  for (size_t off = 0; off < 64; off++)
    for (size_t n = 1; n <= 320; n++)
      for (int end = 0; end < 2; end++) {
        size_t from = (off * 5 + n) % 64, k = rnd() % n;
        char* s = end ? a + SIZE - n - off : a + off;
        char* t = end ? b + SIZE - n - from : b + from;

        for (size_t i = 0; i < n; i++)
          s[i] = t[i] = (char)(i % 100);
        if (end || off)
          s[-1] = (char)200;
        if (!end || off)
          s[n] = (char)200;
        CHECK(!OPAQUE(memchr)(s, 200, n));
        CHECK(OPAQUE(memcmp)(s, t, n) == 0);
        s[k] = (char)200;
        CHECK(OPAQUE(memchr)(s, 200, n) == s + k);
        CHECK(OPAQUE(memchr)(s, 200, (size_t)-1) == s + k);
        CHECK(!OPAQUE(memchr)(s, 200, k));
        CHECK(OPAQUE(memcmp)(s, t, n) == 200 - t[k]);
        CHECK(OPAQUE(memcmp)(s, t, k) == 0);
        t[k + (n - k) / 2] = (char)255; /* the first difference counts */
        CHECK(OPAQUE(memcmp)(s, t, n) == 200 - (unsigned char)t[k]);
      }
}

typedef void pattern_fn(void*, const void*, size_t);

static void patterns(void) {
  pattern_fn* volatile fn[] = {memset_pattern4, memset_pattern8, memset_pattern16};
  char *a = guarded(), *d = guarded();

  for (int x = 0; x < 3; x++) {
    size_t w = 4u << x;

    for (size_t n = 0; n <= 700; n = next_length(n))
      for (size_t j = 0; j < 5; j++) {
        char* p = a + SIZE - w - j;
        char* t = d + SIZE - n - j;

        for (size_t i = 0; i < w; i++)
          p[i] = (char)rnd();
        for (size_t i = 0; i < n + j + 1; i++)
          t[(long)i - 1] = (char)0xdd;
        fn[x](t, p, n);
        CHECK(t[-1] == (char)0xdd);
        for (size_t i = 0; i < n + j; i++)
          CHECK(t[i] == (i < n ? p[i % w] : (char)0xdd));
        if (n >= w + 3) { /* the pattern inside the destination is read before the first store */
          char copy[16];

          for (size_t i = 0; i < w; i++)
            copy[i] = t[3 + i] = p[i];
          fn[x](t, t + 3, n);
          for (size_t i = 0; i < n; i++)
            CHECK(t[i] == copy[i % w]);
        }
      }
  }
}

/* memcmp and bcmp return the difference of the first differing bytes. */
static void compares(void) {
  char *a = guarded(), *b = guarded();

  for (size_t len = 0; len <= 700; len = next_length(len))
    for (int j = 0; j < 4; j++) {
      size_t shift = j > 1 ? rnd() % 40 : 0;
      char* x = a + (j & 1 ? rnd() % 40 : SIZE - len);
      char* y = b + (j & 1 ? rnd() % 40 : SIZE - len - shift);

      for (size_t i = 0; i < len; i++)
        x[i] = y[i] = (char)rnd();
      CHECK(OPAQUE(memcmp)(x, y, len) == 0);
      CHECK(OPAQUE(bcmp)(x, y, len) == 0);
      for (int t = 0; t < 4 && len; t++) {
        size_t k = t ? rnd() % len : len - 1;
        char old = y[k];

        y[k] = (char)(old + 1 + rnd() % 254);

        int diff = (unsigned char)x[k] - (unsigned char)y[k];

        CHECK(OPAQUE(memcmp)(x, y, len) == diff);
        CHECK(OPAQUE(memcmp)(y, x, len) == -diff);
        CHECK(OPAQUE(bcmp)(x, y, len) == diff);
        CHECK(OPAQUE(memcmp)(x, y, k) == 0);
        y[k] = old;
      }
    }
}

static const char* byte_of(const char* s, int c, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (s[i] == (char)c)
      return s + i;
  return 0;
}

static void searches(void) {
  char *a = guarded(), *b = guarded();

  /* A match ends the search, whatever N says: here at the end of the last page, and near its start. */
  for (size_t n = 1; n <= 700; n = next_length(n))
    for (int start = 0; start < 2; start++) {
      char* s = start ? a + n % 67 : a + SIZE - n;

      for (size_t i = 0; i < n; i++)
        s[i] = 'x';
      s[n - 1] = (char)0x80;
      CHECK(OPAQUE(memchr)(s, 0x80, n) == s + n - 1);
      CHECK(OPAQUE(memchr)(s, 0x180, n) == s + n - 1);
      CHECK(OPAQUE(memchr)(s, 0x80, n + 1000) == s + n - 1);
      CHECK(OPAQUE(memchr)(s, 0x80, (size_t)-1) == s + n - 1);
      CHECK(!OPAQUE(memchr)(s, 0x80, n - 1));
      CHECK(!OPAQUE(memchr)(s, 'y', n));
    }

  for (int round = 0; round < 3000; round++) {
    size_t n = rnd() % (round % 16 ? 100 : 700), m = rnd() % ((round & 1) ? 24 : 120);
    unsigned abc = 1 + rnd() % 4;
    char *h = round % 5 ? a + SIZE - n : a + rnd() % 20, *p = round % 3 ? b + SIZE - m : b + rnd() % 20;

    for (size_t i = 0; i < n; i++)
      h[i] = (char)(rnd() % abc);
    for (size_t i = 0; i < m; i++)
      p[i] = (char)(rnd() % abc);
    if (m <= n && (rnd() & 1)) {
      size_t at = rnd() % (n - m + 1);

      for (size_t i = 0; i < m; i++)
        h[at + i] = p[i];
    }

    const char* want = 0;

    for (size_t i = 0; m && i + m <= n && !want; i++) {
      size_t k = 0;

      while (k < m && h[i + k] == p[k])
        k++;
      if (k == m)
        want = h + i;
    }
    CHECK(OPAQUE(memmem)(h, n, p, m) == want); /* an empty needle gives NULL, as on Darwin */
    CHECK(OPAQUE(memchr)(h, 2, n) == byte_of(h, 2, n));
  }

  /* Long periodic needles. */
  for (size_t m = 17; m <= 500; m += 23) {
    size_t n = 1500;
    char *h = a + SIZE - n, *p = b + SIZE - m;

    for (size_t i = 0; i < n; i++)
      h[i] = 'a';
    for (size_t i = 0; i < m; i++)
      p[i] = 'a';
    p[m - 1] = 'b';
    CHECK(!OPAQUE(memmem)(h, n, p, m));
    h[n - 1] = 'b';
    CHECK(OPAQUE(memmem)(h, n, p, m) == h + n - m);
    p[m / 2] = 'c';
    CHECK(!OPAQUE(memmem)(h, n, p, m));
    for (size_t i = 0; i < m; i++)
      h[255 + i] = p[i];
    CHECK(OPAQUE(memmem)(h, n, p, m) == h + 255);

    /* The first and last byte fit everywhere, so the search changes to Two-Way on its way. */
    for (size_t i = 0; i < n; i++)
      h[i] = 'a';
    p[m - 1] = 'a';
    CHECK(!OPAQUE(memmem)(h, n, p, m));
    h[n - m + m / 2] = 'c';
    CHECK(OPAQUE(memmem)(h, n, p, m) == h + n - m);
  }
}

/* The sizes from which x86 stores past the caches (NT_LIMIT): just below, at and above it, every byte checked by a
   loop of this file. Source and destination hold different patterns without zeros. With --native only (NATIVE, set by
   selftest.sh): Unicorn needs half a minute for them. */
#if defined(__i386__) || defined(__x86_64__)
#define LIMIT ((size_t)64 << 20)

static unsigned char source_byte(size_t i) {
  return (unsigned char)(1 + (i * 11 + (i >> 9)) % 251);
}

static unsigned char other_byte(size_t i) {
  return (unsigned char)(255 - i % 127);
}

/* The bytes [FROM, TO) of P are those of F from index AT on. */
static void expect(const unsigned char* p, size_t from, size_t to, unsigned char (*f)(size_t), size_t at, int line) {
  size_t bad = 0;

  for (size_t i = from; i < to; i++)
    bad += p[i] != f(i - from + at);
  check(!bad, "large copy", line);
}
#define EXPECT(p, from, to, f, at) expect((p), (from), (to), (f), (at), __LINE__)

static void set_pattern(unsigned char* p, size_t n, unsigned char (*f)(size_t)) {
  for (size_t i = 0; i < n; i++)
    p[i] = f(i);
}

static void large(void) {
  if (!getenv("NATIVE"))
    return;

  size_t size = LIMIT + SIZE;
  unsigned char* u = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  unsigned char* v = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  CHECK(u != MAP_FAILED && v != MAP_FAILED);
  set_pattern(u, size, source_byte);
  set_pattern(v, size, other_byte);
  for (size_t big = LIMIT - 1; big <= LIMIT + 1; big++) {
    /* Separate areas. */
    CHECK(OPAQUE(memmove)(v + 5, u + 3, big) == v + 5);
    EXPECT(v, 0, 5, other_byte, 0);
    EXPECT(v, 5, big + 5, source_byte, 3);
    EXPECT(v, big + 5, size, other_byte, big + 5);
    set_pattern(v, size, other_byte);
    /* Overlapping, towards higher and towards lower addresses. */
    OPAQUE(memmove)(u + 77, u, big);
    EXPECT(u, 0, 77, source_byte, 0);
    EXPECT(u, 77, big + 77, source_byte, 0);
    EXPECT(u, big + 77, size, source_byte, big + 77);
    set_pattern(u, size, source_byte);
    OPAQUE(memcpy)(u + 3, u + 80, big);
    EXPECT(u, 0, 3, source_byte, 0);
    EXPECT(u, 3, big + 3, source_byte, 80);
    EXPECT(u, big + 3, size, source_byte, big + 3);
    set_pattern(u, size, source_byte);
    /* Fill. */
    OPAQUE(memset)(v + 7, 9, big);
    EXPECT(v, 0, 7, other_byte, 0);
    size_t bad = 0;

    for (size_t i = 7; i < big + 7; i++)
      bad += v[i] != 9;
    CHECK(!bad);
    EXPECT(v, big + 7, size, other_byte, big + 7);
    set_pattern(v, size, other_byte);
  }
  munmap(u, size);
  munmap(v, size);
}
#else
static void large(void) {}
#endif

static void run_checks(void) {
  moves();
  fills();
  offsets();
  find_offsets();
  patterns();
  compares();
  searches();
  large();
}

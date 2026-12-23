// Random numbers: rand, rand_r, random with its state functions, the 48-bit generators and arc4random_uniform. The
// sequences for a given seed are those of macOS (the expected output, libc-rand.expected, is from macOS 26).
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void rseq(const char* what, unsigned seed)
{
  printf("%s(%u):", what, seed);
  srand(seed);
  for (int i = 0; i < 5; i++)
    printf(" %d", rand());
  printf("\n");
}

static void rnd(const char* what)
{
  printf("%s:", what);
  for (int i = 0; i < 5; i++)
    printf(" %ld", random());
  printf("\n");
}

int main(void)
{
  printf("RAND_MAX %d\n", RAND_MAX);
  printf("random before srandom:");
  for (int i = 0; i < 4; i++)
    printf(" %ld", random());
  printf("\n");
  rseq("srand", 1);
  rseq("srand", 0);
  rseq("srand", 42);
  rseq("srand", 0x7fffffffu);
  rseq("srand", 0x80000000u);
  rseq("srand", 0xffffffffu);
  unsigned s = 7;
  printf("rand_r(7):");
  for (int i = 0; i < 4; i++)
    printf(" %d", rand_r(&s));
  printf(" state %u\n", s);
  s = 0;
  printf("rand_r(0): %d state %u\n", rand_r(&s), s);
  srandom(1);
  rnd("srandom(1)");
  srandom(0);
  rnd("srandom(0)");
  srandom(42);
  rnd("srandom(42)");
  srandom(0xffffffffu);
  rnd("srandom(max)");
  static const struct { size_t size; unsigned seed; } init[] = {{8, 3}, {31, 4}, {32, 9}, {63, 5}, {64, 9}, {127, 6}, {128, 9},
                                                              {255, 7}, {256, 3}, {1000, 8}};
  for (unsigned i = 0; i < sizeof init / sizeof init[0]; i++)
    {
      static char st[1000] __attribute__((aligned(8)));
      char* old = initstate(init[i].seed, st, init[i].size);
      char what[40];

      snprintf(what, sizeof what, "initstate(%u, %zu)", init[i].seed, init[i].size);
      rnd(what);
      if (i == 4)
        { /* switch states: the old one continues where it stopped */
          static char st2[64] __attribute__((aligned(8)));
          char* mine = setstate(old);
          rnd("setstate back (default state)");
          setstate(mine);
          rnd("setstate again (64 byte state)");
          (void)st2;
        }
    }
  /* srand48 and the others */
  srand48(1);
  printf("srand48(1): %ld %ld %.10f\n", lrand48(), mrand48(), drand48());
  srand48(0);
  printf("srand48(0): %ld %ld %.10f\n", lrand48(), mrand48(), drand48());
  srand48(-1);
  printf("srand48(-1): %ld %ld\n", lrand48(), mrand48());
  unsigned short x[3] = {0x330e, 0xabcd, 0x1234};
  printf("erand48: %.10f", erand48(x));
  printf(" %.10f x=%04hx %04hx %04hx\n", erand48(x), x[0], x[1], x[2]);
  printf("nrand48: %ld jrand48: %ld\n", nrand48(x), jrand48(x));
  unsigned short seed[3] = {1, 2, 3}, *old = seed48(seed);
  printf("seed48 old %hu %hu %hu\n", old[0], old[1], old[2]);
  printf("after seed48: %ld\n", lrand48());
  unsigned short p[7] = {1, 2, 3, 4, 5, 6, 7};
  lcong48(p);
  printf("lcong48: %ld %ld\n", lrand48(), lrand48());
  srand48(5);
  printf("srand48 resets lcong48: %ld\n", lrand48());
  /* arc4random_uniform */
  int bad = 0;
  for (int i = 0; i < 1000; i++)
    if (arc4random_uniform(7) >= 7 || arc4random_uniform(1) || arc4random_uniform(0))
      bad++;
  printf("arc4random_uniform out of range: %d\n", bad);
  div_t d = div(-7, 2);
  ldiv_t l = ldiv(-7L, 2L);
  lldiv_t ll = lldiv(7LL, -2LL);
  printf("div %d %d ldiv %ld %ld lldiv %lld %lld\n", d.quot, d.rem, l.quot, l.rem, ll.quot, ll.rem);
  return 0;
}

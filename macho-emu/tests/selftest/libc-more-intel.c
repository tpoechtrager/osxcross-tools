// finite, drem, gamma, significand and nlist, which macOS has on Intel only. On other targets the program does
// nothing. The exit code is the number of the first check that fails.
#include <TargetConditionals.h>
#include <math.h>
#include <stdio.h>
#if TARGET_OS_OSX && (defined(__x86_64__) || defined(__i386__))
#include <nlist.h>
#include <string.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

__attribute__((used)) int nlist_data = 5;

int main(int argc, char** argv) {
  struct nlist names[4];

  (void)argc;
  CHECK(finite(1.0) && !finite(INFINITY) && !finite(NAN));
  CHECK(drem(5.0, 3.0) == -1 && drem(-5.0, 3.0) == 1 && isnan(drem(1, 0)));
  CHECK(gamma(5.0) == 24 && isinf(gamma(0.0)) && isnan(gamma(-3.0)));
  CHECK(significand(8.0) == 1 && significand(-10.0) == -1.25 && significand(0.0) == 0);
  CHECK(isinf(significand(INFINITY)) && isnan(significand(NAN)) && significand(0x1p-1074) == 1);

  memset(names, 0, sizeof names);
  names[0].n_name = "_main";
  names[1].n_name = "_nothing";
  names[2].n_name = "_nlist_data";
  CHECK(nlist("/nonexistent", names) == -1);
  CHECK(nlist("/dev/null", names) == -1);
  CHECK(nlist(argv[0], names) == 1);
  CHECK((names[0].n_type & N_TYPE) == 0x0e && (names[0].n_type & N_EXT) && names[0].n_value != 0);
  CHECK(names[1].n_type == 0 && names[1].n_value == 0);
  CHECK((names[2].n_type & N_TYPE) == 0x0e && names[2].n_value != names[0].n_value);
  return 0;
}
#else
int main(void) {
  return 0;
}
#endif

//--- a64-m1-half.c
/* Loops with _Float16 and complex numbers, built with -O3 -ffast-math for the Apple M1. Clang vectorizes them with FP16,
 * FHM and FCMA. The expected output is that of an ARMv9 CPU, which has these instructions. */
#include <stdint.h>
#include <stdio.h>

#define N 96
#define LOOP __attribute__((noinline))

static _Float16 a[N], b[N], c[N];
static uint32_t seed = 1;

static int next(int n)
{
  seed = seed * 1103515245 + 12345;
  return (int) (seed >> 16) % n;
}

LOOP static void arithmetic(_Float16 *restrict r, const _Float16 *x, const _Float16 *y)
{
  for (int i = 0; i < N; i++)
    r[i] = x[i] * y[i] + x[i] / y[i] - __builtin_sqrtf16(y[i]);
}

LOOP static _Float16 dot(const _Float16 *x, const _Float16 *y)
{
  _Float16 sum = 0;
  for (int i = 0; i < N; i++)
    sum += x[i] * y[i];
  return sum;
}

LOOP static float dot_long(const _Float16 *x, const _Float16 *y)
{
  float sum = 0;
  for (int i = 0; i < N; i++)
    sum += (float) x[i] * (float) y[i];
  return sum;
}

LOOP static _Float16 largest(const _Float16 *x)
{
  _Float16 max = x[0];
  for (int i = 1; i < N; i++)
    max = x[i] > max ? x[i] : max;
  return max;
}

LOOP static int count_less(const _Float16 *x, const _Float16 *y)
{
  short count = 0;
  for (int i = 0; i < N; i++)
    count += __builtin_fabsf16(x[i]) < y[i];
  return count;
}

LOOP static int round_and_convert(const _Float16 *x)
{
  short out[N];
  int sum = 0;
  for (int i = 0; i < N; i++)
    out[i] = (short) __builtin_floorf16(x[i] * (_Float16) 16);
  for (int i = 0; i < N; i++)
    sum = sum * 31 + out[i];
  return sum;
}

LOOP static void from_integers(_Float16 *restrict r, const short *x)
{
  for (int i = 0; i < N; i++)
    r[i] = (_Float16) x[i] / 8;
}

/* r += x * y with N / 2 complex numbers */
#define COMPLEX(name, type)                                                              \
  LOOP static void name(type *restrict r, const type *restrict x, const type *restrict y) \
  {                                                                                      \
    for (int i = 0; i < N; i += 2) {                                                     \
      r[i] += x[i] * y[i] - x[i + 1] * y[i + 1];                                         \
      r[i + 1] += x[i] * y[i + 1] + x[i + 1] * y[i];                                     \
    }                                                                                    \
  }
COMPLEX(complex_half, _Float16)
COMPLEX(complex_float, float)
COMPLEX(complex_double, double)

static uint32_t hash(const void *data, unsigned size)
{
  const unsigned char *p = data;
  uint32_t h = 2166136261u;
  while (size--)
    h = (h ^ *p++) * 16777619u;
  return h;
}

int main(void)
{
  static short integers[N];
  static float fr[N], fx[N], fy[N];
  static double dr[N], dx[N], dy[N];

  for (int i = 0; i < N; i++) {
    a[i] = (_Float16) (next(4001) - 2000) / 512;
    b[i] = (_Float16) (next(2000) + 1) / 256;
    integers[i] = (short) (next(65535) - 32767);
    fx[i] = (float) next(1000) / 7, fy[i] = (float) next(1000) / 9;
    dx[i] = (double) next(1000) / 7, dy[i] = (double) next(1000) / 9;
  }

  arithmetic(c, a, b);
  printf("arithmetic %08x %.5f\n", hash(c, sizeof c), (double) c[1]);
  printf("dot %.5f\n", (double) dot(a, b));
  printf("dot_long %.5f\n", (double) dot_long(a, b));
  printf("largest %.5f\n", (double) largest(a));
  printf("count_less %d\n", count_less(a, b));
  printf("round_and_convert %d\n", round_and_convert(a));
  from_integers(c, integers);
  printf("from_integers %08x %.5f\n", hash(c, sizeof c), (double) c[1]);
  complex_half(c, a, b);
  printf("complex_half %08x %.5f\n", hash(c, sizeof c), (double) c[1]);
  complex_float(fr, fx, fy);
  printf("complex_float %08x %.5f\n", hash(fr, sizeof fr), (double) fr[1]);
  complex_double(dr, dx, dy);
  printf("complex_double %08x %.5f\n", hash(dr, sizeof dr), dr[1]);
  return 0;
}
//--- a64-m1-half.expected
arithmetic e0976fb9 -16.53125
dot -148.25000
dot_long -148.21429
largest 3.84570
count_less 71
round_and_convert 180201306
from_integers 51381ce4 -3586.00000
complex_half cca9fb29 -3602.00000
complex_float 342e0f95 13182.41309
complex_double 86e3126f 6228.76190

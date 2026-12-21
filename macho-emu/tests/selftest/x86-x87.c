/* A program and its threads start with the default floating-point state of Darwin: the x87 control word 0x37f
   (64-bit precision, round to nearest, all exceptions masked) and the SSE control register 0x1f80. */
#include <pthread.h>

static int check(void) {
  unsigned short cw;
  unsigned mx;
  volatile long double a = 1.0L, b = 3.0L, c;

  __asm__ volatile("fnstcw %0" : "=m"(cw));
  __asm__ volatile("stmxcsr %0" : "=m"(mx));
  if (cw != 0x37f)
    return 1;
  if (mx != 0x1f80)
    return 2;
  /* long double has 64 bits: 1/3 * 3 - 1 is below 1e-18 (about 1e-8 at the 24 bits of the state without fninit) */
  c = a / b;
  c = c * b - a;
  if (c > 1e-18L || c < -1e-18L)
    return 3;
  return 0;
}

static void* thread(void* arg) {
  return (void*)(long)check();
}

int main(void) {
  pthread_t t;
  void* r;
  int e = check();

  if (e)
    return e;
  if (pthread_create(&t, 0, thread, 0) || pthread_join(t, &r))
    return 4;
  return r ? 10 + (int)(long)r : 0;
}

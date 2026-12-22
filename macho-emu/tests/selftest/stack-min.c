// pthread_attr_setstacksize takes PTHREAD_STACK_MIN (8 KiB on x86, 16 KiB on ARM) and nothing below it. The exit
// code is the number of the first check that fails.
#include <errno.h>
#include <limits.h>
#include <pthread.h>

static void* thread(void* a) {
  return a;
}

int main(void) {
  pthread_attr_t a;
  pthread_t t;
  void* r = 0;

  if (pthread_attr_init(&a) || pthread_attr_setstacksize(&a, PTHREAD_STACK_MIN - 4096) != EINVAL)
    return 1;
  if (pthread_attr_setstacksize(&a, PTHREAD_STACK_MIN) != 0)
    return 2;
  if (pthread_create(&t, &a, thread, &a) || pthread_join(t, &r) || r != &a)
    return 3;
  return 0;
}

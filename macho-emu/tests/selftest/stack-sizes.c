// The stack of the main thread and the default stack of a new thread. The expected output, stack-sizes.expected, is
// from macOS 26.
#include <pthread.h>
#include <stdio.h>
#include <sys/resource.h>

static void* thread(void* a)
{
  (void)a;
  printf("thread stack: %zu\n", pthread_get_stacksize_np(pthread_self()));
  return 0;
}

int main(void)
{
  struct rlimit rl;
  pthread_attr_t at;
  pthread_t t;
  size_t s;

  getrlimit(RLIMIT_STACK, &rl);
  printf("RLIMIT_STACK: %llu\n", (unsigned long long)rl.rlim_cur);
  printf("main stack: %zu\n", pthread_get_stacksize_np(pthread_self()));
  pthread_attr_init(&at);
  pthread_attr_getstacksize(&at, &s);
  printf("default attribute: %zu\n", s);
  pthread_create(&t, 0, thread, 0);
  pthread_join(t, 0);

  // Recursion that needs 6 MiB of the main thread's stack.
  volatile char big[6 << 20];
  big[0] = 1;
  big[(6 << 20) - 1] = 1;
  puts("6 MiB on the main stack");
  return 0;
}

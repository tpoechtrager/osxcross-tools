// Two threads write to a variable without a lock.
#include <pthread.h>
#include <sched.h>
#include <stdio.h>

static int counter;
static int turn; // relaxed: orders nothing

static void *add(void *arg) {
  while (__atomic_load_n(&turn, __ATOMIC_RELAXED) != (arg != 0))
    sched_yield();
  counter++;
  __atomic_fetch_add(&turn, 1, __ATOMIC_RELAXED);
  return arg;
}

int main(void) {
  pthread_t a, b;
  pthread_create(&a, 0, add, 0);
  pthread_create(&b, 0, add, &b);
  pthread_join(a, 0);
  pthread_join(b, 0);
  puts("done");
#ifdef END_WITH
  fflush(stdout);
  END_WITH(0); // the status is that of ThreadSanitizer's replacement of _exit
#endif
  return 0;
}

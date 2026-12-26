// Two threads write to a block of the heap. The flag between them is an atomic, but a relaxed one: it orders nothing.
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>

static int *block;
static int ready;

static void *reader(void *arg) {
  while (!__atomic_load_n(&ready, __ATOMIC_RELAXED))
    sched_yield();
  block[3] = 2;
  return arg;
}

int main(void) {
  pthread_t t;
  block = malloc(40);
  pthread_create(&t, 0, reader, 0);
  block[3] = 1;
  __atomic_store_n(&ready, 1, __ATOMIC_RELAXED);
  pthread_join(t, 0);
  printf("%d\n", block[3]);
  free(block);
  return 0;
}

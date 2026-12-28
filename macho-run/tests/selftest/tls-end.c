// x86_64: a thread that ends frees the blocks with its thread-local variables. __tlv_bootstrap must not find them any more
// when a signal handler runs after that. Built with the HEAP_CHECK objects of the runtime (heapcheck/), whose hook shows
// the table of the thread at each call of free.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern void (*heap_test_held)(void); // called by a thread that holds a cache of malloc

__thread int variable = 7;
static uintptr_t ending;             // the thread that ends
static char *table, *last;           // its table while it runs, and at its last call of free

#ifdef __x86_64__
static uintptr_t self(void) {
  uintptr_t p;

  __asm__ volatile("movq %%gs:0, %0" : "=r"(p));
  return p;
}

static char* current_table(void) {
  char* p;

  __asm__ volatile("movq %%gs:-24, %0" : "=r"(p));
  return p;
}

static void look(void) {
  if (self() == ending)
    last = current_table();
}
#endif

static void* thread(void* arg) {
  if (variable != 7)
    return NULL;
  variable = 8;
#ifdef __x86_64__
  table = current_table();
  ending = self();
  heap_test_held = look;
#endif
  return arg;
}

int main(void) {
  pthread_t t;
  void* r;

  if (pthread_create(&t, NULL, thread, &t) || pthread_join(t, &r) || r != &t)
    return 1;
  heap_test_held = NULL;
#ifdef __x86_64__
  if (!table || !last || last == table) {
    fprintf(stderr, "table %p, at the end %p\n", (void*)table, (void*)last);
    return 2;
  }
#endif
  puts("tls-end: ok");
  return 0;
}

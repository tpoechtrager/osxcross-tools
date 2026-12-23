/* malloc_zone_from_ptr and malloc_size while another thread creates and destroys zones: the list of zones must
   not be read at an entry that just left it, nor a zone that was unmapped. */
#include <malloc/malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static volatile int stop;
static volatile long walks;

static void* ask(void* a) {
  while (!stop) {
    long local = 0;
    if (malloc_zone_from_ptr(&local) || malloc_size(&local))
      abort();
    walks++;
  }
  return a;
}

int main(void) {
  pthread_t t;
  if (pthread_create(&t, 0, ask, 0))
    return 1;
  while (!walks)
    ;
  for (int i = 0; i < 2000; i++) {
    malloc_zone_t* z[2];
    z[0] = malloc_create_zone(0, 0);
    z[1] = malloc_create_zone(0, 0);
    if (!z[0] || !z[1])
      return 2;
    malloc_destroy_zone(z[0]);
    malloc_destroy_zone(z[1]);
  }
  stop = 1;
  pthread_join(t, 0);
  return 0;
}

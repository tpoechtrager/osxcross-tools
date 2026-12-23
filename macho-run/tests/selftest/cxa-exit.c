/* A destructor that a thread registers with __cxa_atexit while exit frees the list of destructors still runs.
   The library of cxa-exit-lib.c calls the program from that free. The destructor ends the program with 0. */
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

extern int __cxa_atexit(void (*)(void*), void*, void*);
extern void* __dso_handle;
extern void (*volatile cxa_exit_hook)(void);

static volatile int freeing, registered;

static void late(void* a) {
  (void)a;
  _exit(0);
}

static void* register_late(void* a) {
  while (!freeing)
    usleep(1000);
  __cxa_atexit(late, 0, &__dso_handle);
  registered = 1;
  return a;
}

/* Runs on the thread in exit, inside free. The other thread may have to wait for that free to end. */
static void in_free(void) {
  freeing = 1;
  for (int i = 0; i < 200 && !registered; i++)
    usleep(1000);
}

static void first(void* a) {
  (void)a;
  cxa_exit_hook = in_free; /* the next free is that of the list */
}

/* Registered before the list is, so it runs after it: the registration ends before exit goes on. */
static void wait_registered(void) {
  for (int i = 0; i < 2000 && !registered; i++)
    usleep(1000);
}

int main(void) {
  pthread_t t;

  atexit(wait_registered);
  __cxa_atexit(first, 0, &__dso_handle);
  if (pthread_create(&t, 0, register_late, 0))
    return 2;
  exit(1);
}

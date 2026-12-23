/* The destructors of the keys of a program run while the locale that the thread has set with uselocale is still in use. The
   .expected file is the output on macOS 27. */
#include <locale.h>
#include <pthread.h>
#include <stdio.h>
#include <xlocale.h>

static pthread_key_t first, second;
static locale_t german;

static void destroy_first(void* v) {
  printf("first %ld, second %ld, %.1f\n", (long)v, (long)pthread_getspecific(second), 1.5);
}

static void destroy_second(void* v) {
  printf("second %ld, %.1f\n", (long)v, 1.5);
}

static void* thread(void* arg) {
  uselocale(german);
  pthread_setspecific(first, (void*)1);
  pthread_setspecific(second, (void*)2);
  printf("thread %.1f\n", 1.5);
  return arg;
}

int main(void) {
  pthread_t t;

  german = newlocale(LC_ALL_MASK, "de_DE.UTF-8", NULL);
  pthread_key_create(&first, destroy_first);
  pthread_key_create(&second, destroy_second);
  pthread_create(&t, NULL, thread, NULL);
  pthread_join(t, NULL);
  printf("main %.1f\n", 1.5);
  return 0;
}

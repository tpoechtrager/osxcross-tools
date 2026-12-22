#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <pthread.h>
#include <unistd.h>

// Memory that libSystem allocates, freed with free() of the program (the ASan allocator when interposed).
static void* worker(void* arg) {
  long n = 0;
  for (int i = 0; i < 200; i++) {
    char* p = malloc(32 + i);
    memset(p, i, 32 + i);
    n += p[5];
    p = realloc(p, 64 + i * 2);
    n += p[6];
    free(p);
  }
  return (void*)n;
}
int main(void) {
  char* s = strdup("hello");
  puts(s);
  free(s);
  char* r = realpath(".", NULL);
  printf("realpath %s\n", r ? "ok" : "failed");
  free(r);
  char* line = NULL;
  size_t cap = 0;
  FILE* f = fopen("/dev/null", "r");
  printf("getline %ld\n", (long)getline(&line, &cap, f));
  fclose(f);
  free(line);
  char* a = NULL;
  int n = asprintf(&a, "%d-%s", 42, "x");
  printf("asprintf %d %s\n", n, a);
  free(a);
  void* m = NULL;
  printf("posix_memalign %d\n", posix_memalign(&m, 64, 100));
  printf("aligned %d\n", ((unsigned long)m & 63) == 0);
  free(m);
  char* c = calloc(10, 10);
  printf("calloc %d\n", c[99]);
  free(c);
  pthread_t t[4];
  for (int i = 0; i < 4; i++) pthread_create(&t[i], 0, worker, 0);
  for (int i = 0; i < 4; i++) pthread_join(t[i], 0);
  puts("done");
  return 0;
}

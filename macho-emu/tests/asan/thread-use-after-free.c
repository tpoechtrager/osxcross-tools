#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
static char* shared;
static void* writer(void* arg) {
  shared[3] = 1;
  return arg;
}
int main(void) {
  shared = malloc(16);
  free(shared);
  puts("before");
  pthread_t t;
  pthread_create(&t, 0, writer, 0);
  pthread_join(t, 0);
  return 0;
}

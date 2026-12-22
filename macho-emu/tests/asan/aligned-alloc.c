#include <malloc/malloc.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char** argv) {
  char* a = aligned_alloc(64, 128);
  void* v = valloc(100);
  void* p = 0;
  posix_memalign(&p, 256, 300);
  printf("%d %d %d\n", (int)((unsigned long)a % 64), (int)((unsigned long)v % 4096), (int)((unsigned long)p % 256));
  printf("sizes %zu %zu %zu\n", malloc_size(a), malloc_size(v), malloc_size(p));
  free(v);
  free(p);
  fflush(stdout);
  a[128 + argc - 1] = 1;
  free(a);
  return 0;
}

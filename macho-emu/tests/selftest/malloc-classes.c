// The sizes of malloc blocks: malloc_size and malloc_good_size follow the size classes of Darwin. The expected output,
// malloc-classes.expected, is from macOS 26 (x86_64). Above 32768 bytes a block is a whole
// number of pages (4096 bytes on x86_64, 16384 on arm64).
#include <malloc/malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(void)
{
  size_t n[] = {0, 1, 15, 16, 17, 100, 111, 112, 113, 496, 497, 500, 1000, 1008, 1009, 1024, 1025, 1500, 2000, 4000, 5000, 10000, 15000,
                15360, 15361, 15872, 16000, 16385, 20000, 32768, 32769, 65536, 100000, 126976, 126977, 127000, 131072, 131073, 200000, 500000, 1048576,
                1048577, 5000000, 0};
  size_t page = (size_t)getpagesize();

  for (int i = 0; i == 0 || n[i]; i++) {
    void* p = malloc(n[i]);
    size_t s = malloc_size(p), g = malloc_good_size(n[i]);

    if (n[i] > 32768)
      // malloc may reuse a larger block that was freed, so only a whole number of pages is certain
      printf("malloc %zu: pages %d good %d\n", n[i], s >= n[i] && s % page == 0, g == ((n[i] + page - 1) & ~(page - 1)));
    else
      printf("malloc %zu: size %zu good %zu\n", n[i], s, g);
    free(p);
  }

  void* p = malloc(100);
  void* q = realloc(p, 111);

  printf("realloc 100 to 111: same %d size %zu\n", p == q, malloc_size(q));
  q = realloc(q, 113);
  printf("realloc to 113: size %zu\n", malloc_size(q));
  free(q);
  p = calloc(3, 100);
  printf("calloc 3 * 100: size %zu\n", malloc_size(p));
  free(p);
  printf("malloc_size(NULL): %zu, of a stack address: %zu\n", malloc_size(0), malloc_size(&p));
  return 0;
}

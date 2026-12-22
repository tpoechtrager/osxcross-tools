/* psort, psort_b and psort_r of <stdlib.h>. Darwin's sort in several threads; these call qsort in the calling
   thread, which the interface allows as well. */
#include <stddef.h>

void qsort(void*, size_t, size_t, int (*)(const void*, const void*));
void qsort_r(void*, size_t, size_t, void*, int (*)(void*, const void*, const void*));
void qsort_b(void*, size_t, size_t, void*); /* the last argument is a block */

void psort(void* base, size_t nel, size_t width, int (*compar)(const void*, const void*)) {
  qsort(base, nel, width, compar);
}

void psort_r(void* base, size_t nel, size_t width, void* thunk, int (*compar)(void*, const void*, const void*)) {
  qsort_r(base, nel, width, thunk, compar);
}

void psort_b(void* base, size_t nel, size_t width, void* compar) {
  qsort_b(base, nel, width, compar);
}

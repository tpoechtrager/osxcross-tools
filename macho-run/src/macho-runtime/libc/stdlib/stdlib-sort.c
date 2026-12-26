/* qsort, qsort_r, qsort_b, heapsort and mergesort of macOS. qsort is Bentley and McIlroy's algorithm with the changes
   that macOS 26 shows in its comparison calls (a bounded insertion sort and a fallback to heapsort), so that the order
   of equal elements and the calls of the comparison function are the same. */
#include <mrun-ptrauth.h>
#include <stddef.h>
#include <stdint.h>
#include <errno.h>

extern void* malloc(size_t);
extern void free(void*);
extern void* memcpy(void*, const void*, size_t);

typedef int (*cmp_thunk_t)(void*, const void*, const void*);

/* The layout of a Block: isa, flags, reserved, invoke. */
struct block {
  void* isa;
  int flags, reserved;
  int (*MRUN_BLOCK_FUNCTION invoke)(void*, const void*, const void*);
};

struct sort_cmp {
  cmp_thunk_t thunk_fn; /* qsort_r */
  void* thunk;
  int (*plain)(const void*, const void*); /* qsort and the sorts of BSD */
  struct block* blk;    /* qsort_b */
};

static int call_cmp(const struct sort_cmp* c, const void* a, const void* b) {
  if (c->blk)
    return c->blk->invoke(c->blk, a, b);
  if (c->thunk_fn)
    return c->thunk_fn(c->thunk, a, b);
  return c->plain(a, b);
}

#define CMP(a, b) call_cmp(c, a, b)

static void swap_bytes(char* a, char* b, size_t n) {
  while (n--) {
    char t = *a;
    *a++ = *b;
    *b++ = t;
  }
}

#define swap(a, b) swap_bytes(a, b, es)

static void vecswap(char* a, char* b, size_t n, size_t es) {
  if (n > 0)
    swap_bytes(a, b, n);
  (void)es;
}

static char* med3(char* a, char* b, char* cc, const struct sort_cmp* c) {
  return CMP(a, b) < 0 ? (CMP(b, cc) < 0 ? b : (CMP(a, cc) < 0 ? cc : a))
                       : (CMP(b, cc) > 0 ? b : (CMP(a, cc) < 0 ? a : cc));
}

/* The heapsort of BSD, which compares in this order: elements are numbered from 1, and the sift down after a
   removal goes to a leaf first and then back up. */
static int heap_sort(void* base, size_t n, size_t es, const struct sort_cmp* c) {
  char *b, stack[64], *k;
  size_t l, parent, child;

  if (es == 0) {
    errno = EINVAL;
    return -1;
  }
  if (n < 2)
    return 0;
  k = es <= sizeof stack ? stack : malloc(es);
  if (!k)
    return -1;
  b = (char*)base - es;

  /* Build the max heap. */
  for (l = n / 2; l > 0; l--)
    for (parent = l; (child = parent * 2) <= n; parent = child) {
      if (child < n && CMP(b + child * es, b + (child + 1) * es) < 0)
        child++;
      if (CMP(b + child * es, b + parent * es) <= 0)
        break;
      swap_bytes(b + parent * es, b + child * es, es);
    }

  /* Move the maximum to the end and put the former last element, k, into the heap again. */
  while (n > 1) {
    memcpy(k, b + n * es, es);
    memcpy(b + n * es, b + es, es);
    n--;
    for (parent = 1; (child = parent * 2) <= n; parent = child) {
      if (child < n && CMP(b + child * es, b + (child + 1) * es) < 0)
        child++;
      memcpy(b + parent * es, b + child * es, es);
    }
    for (;;) {
      child = parent;
      parent = child / 2;
      if (child == 1 || CMP(k, b + parent * es) < 0) {
        memcpy(b + child * es, k, es);
        break;
      }
      memcpy(b + child * es, b + parent * es, es);
    }
  }
  if (k != stack)
    free(k);
  return 0;
}

/* depth is the number of partitioning steps left before a range is sorted with heapsort. */
static void bm_qsort(void* a, size_t n, size_t es, int depth, const struct sort_cmp* c) {
  char *pa, *pb, *pc, *pd, *pl, *pm, *pn;
  size_t d1, d2;
  int cmp_result, swap_cnt;

loop:
  if (depth-- <= 0 && heap_sort(a, n, es, c) == 0)
    return;
  if (n < 8) {
    for (pm = (char*)a + es; pm < (char*)a + n * es; pm += es)
      for (pl = pm; pl > (char*)a && CMP(pl - es, pl) > 0; pl -= es)
        swap(pl, pl - es);
    return;
  }
  swap_cnt = 0;
  pm = (char*)a + (n / 2) * es;
  if (n > 7) {
    pl = a;
    pn = (char*)a + (n - 1) * es;
    if (n > 40) {
      size_t d = (n / 8) * es;

      pl = med3(pl, pl + d, pl + 2 * d, c);
      pm = med3(pm - d, pm, pm + d, c);
      pn = med3(pn - 2 * d, pn - d, pn, c);
    }
    pm = med3(pl, pm, pn, c);
  }
  swap(a, pm);
  pa = pb = (char*)a + es;
  pc = pd = (char*)a + (n - 1) * es;
  for (;;) {
    while (pb <= pc && (cmp_result = CMP(pb, a)) <= 0) {
      if (cmp_result == 0) {
        swap_cnt = 1;
        swap(pa, pb);
        pa += es;
      }
      pb += es;
    }
    while (pb <= pc && (cmp_result = CMP(pc, a)) >= 0) {
      if (cmp_result == 0) {
        swap_cnt = 1;
        swap(pc, pd);
        pd -= es;
      }
      pc -= es;
    }
    if (pb > pc)
      break;
    swap(pb, pc);
    swap_cnt = 1;
    pb += es;
    pc -= es;
  }
  pn = (char*)a + n * es;
  d1 = (size_t)(pa - (char*)a) < (size_t)(pb - pa) ? (size_t)(pa - (char*)a) : (size_t)(pb - pa);
  vecswap(a, pb - d1, d1, es);
  d1 = (size_t)(pd - pc) < (size_t)(pn - pd - es) ? (size_t)(pd - pc) : (size_t)(pn - pd - es);
  vecswap(pb, pn - d1, d1, es);

  /* Nothing moved while partitioning: the range may be sorted already. Try insertion sort, but give up after more
     than 1 + n / 4 swaps and go on partitioning. */
  if (swap_cnt == 0) {
    size_t swaps = 0;

    for (pm = (char*)a + es; pm < pn; pm += es)
      for (pl = pm; pl > (char*)a && CMP(pl - es, pl) > 0; pl -= es) {
        swap(pl, pl - es);
        if (++swaps > 1 + n / 4)
          goto partitions;
      }
    return;
  }
partitions:

  d1 = pb - pa;
  d2 = pd - pc;
  if (d1 <= d2) { /* recurse on the left partition, iterate on the right one */
    if (d1 > es)
      bm_qsort(a, d1 / es, es, depth, c);
    if (d2 > es) {
      a = pn - d2;
      n = d2 / es;
      goto loop;
    }
  } else {
    if (d2 > es)
      bm_qsort(pn - d2, d2 / es, es, depth, c);
    if (d1 > es) {
      n = d1 / es;
      goto loop;
    }
  }
}

/* Twice the binary logarithm of n. */
static int depth_limit(size_t n) {
  int d = 0;

  for (; n > 1; n >>= 1)
    d += 2;
  return d;
}

void qsort(void* base, size_t n, size_t es, int (*cmp)(const void*, const void*)) {
  struct sort_cmp c = {0, 0, cmp, 0};

  bm_qsort(base, n, es, depth_limit(n), &c);
}

void qsort_r(void* base, size_t n, size_t es, void* thunk, int (*cmp)(void*, const void*, const void*)) {
  struct sort_cmp c = {cmp, thunk, 0, 0};

  bm_qsort(base, n, es, depth_limit(n), &c);
}

void qsort_b(void* base, size_t n, size_t es, void* block) {
  struct sort_cmp c = {0, 0, 0, block};

  bm_qsort(base, n, es, depth_limit(n), &c);
}

/* Merge sort of runs of the array, stable. A temporary array of n elements. */
static int merge_sort(void* base, size_t n, size_t es, const struct sort_cmp* c) {
  char *src, *tmp, *s;
  size_t width, i;

  if (n < 2)
    return 0;
  if (es < sizeof(void*) / 2 + 1 && es == 0) {
    errno = EINVAL;
    return -1;
  }
  if (n > (size_t)-1 / es || !(tmp = malloc(n * es))) {
    errno = ENOMEM;
    return -1;
  }
  src = base;
  for (width = 1; width < n; width *= 2) {
    char* dst = src == base ? tmp : base;

    for (i = 0; i < n; i += 2 * width) {
      size_t mid = i + width < n ? i + width : n, end = i + 2 * width < n ? i + 2 * width : n;
      size_t l = i, r = mid, o = i;

      while (l < mid && r < end) {
        if (CMP(src + l * es, src + r * es) <= 0)
          memcpy(dst + o++ * es, src + l++ * es, es);
        else
          memcpy(dst + o++ * es, src + r++ * es, es);
      }
      while (l < mid)
        memcpy(dst + o++ * es, src + l++ * es, es);
      while (r < end)
        memcpy(dst + o++ * es, src + r++ * es, es);
    }
    src = dst;
  }
  if (src != base)
    memcpy(base, src, n * es);
  s = tmp;
  free(s);
  return 0;
}

int mergesort(void* base, size_t n, size_t es, int (*cmp)(const void*, const void*)) {
  struct sort_cmp c = {0, 0, cmp, 0};

  return merge_sort(base, n, es, &c);
}

int mergesort_b(void* base, size_t n, size_t es, void* block) {
  struct sort_cmp c = {0, 0, 0, block};

  return merge_sort(base, n, es, &c);
}

int heapsort(void* base, size_t n, size_t es, int (*cmp)(const void*, const void*)) {
  struct sort_cmp c = {0, 0, cmp, 0};

  return heap_sort(base, n, es, &c);
}

int heapsort_b(void* base, size_t n, size_t es, void* block) {
  struct sort_cmp c = {0, 0, 0, block};

  return heap_sort(base, n, es, &c);
}

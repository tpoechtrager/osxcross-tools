/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The malloc zones of Darwin's libmalloc. Every zone that this file creates allocates from the one heap of malloc.c,
   so a block of any of them can be freed with free.  malloc_zones and malloc_num_zones are the exported list of
   registered zones, as in libmalloc: AddressSanitizer registers its own zone there and moves it to the front when
   malloc_zone_register makes the list read-only with mprotect.  Zones of other allocators that the program registers
   get their own blocks through their function pointers (malloc_zone_malloc, malloc_size, malloc_zone_from_ptr). */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <malloc/malloc.h>
#include <sys/mman.h>
#include <unistd.h>

extern void* malloc(size_t);
extern void* calloc(size_t, size_t);
extern void* realloc(void*, size_t);
extern void free(void*);
extern size_t malloc_good_size(size_t);
extern void* mrun_aligned(size_t, size_t);
extern size_t mrun_heap_size(const void*);
extern void mrun_lock(volatile int* lock);
extern void mrun_unlock(volatile int* lock);
extern void malloc_zone_statistics(malloc_zone_t*, malloc_statistics_t*);

/* The largest page size of a guest: the list fills whole pages, so that mprotect changes nothing else. */
#define ZONE_PAGE 16384

static size_t heap_zone_size(malloc_zone_t* z, const void* p) {
  (void)z;
  return mrun_heap_size(p);
}

static void* heap_zone_malloc(malloc_zone_t* z, size_t n) {
  (void)z;
  return malloc(n);
}

static void* heap_zone_calloc(malloc_zone_t* z, size_t count, size_t n) {
  (void)z;
  return calloc(count, n);
}

static void* heap_zone_valloc(malloc_zone_t* z, size_t n) {
  (void)z;
  return mrun_aligned((size_t)getpagesize(), n);
}

static void heap_zone_free(malloc_zone_t* z, void* p) {
  (void)z;
  free(p);
}

static void* heap_zone_realloc(malloc_zone_t* z, void* p, size_t n) {
  (void)z;
  return realloc(p, n);
}

static void* heap_zone_memalign(malloc_zone_t* z, size_t align, size_t n) {
  (void)z;
  return mrun_aligned(align, n);
}

static malloc_zone_t default_zone;

static void heap_zone_destroy(malloc_zone_t* z) {
  if (z != &default_zone)
    munmap(z, ZONE_PAGE);
}

static unsigned heap_zone_batch_malloc(malloc_zone_t* z, size_t n, void** out, unsigned count) {
  unsigned i;

  for (i = 0; i < count; i++)
    if (!(out[i] = heap_zone_malloc(z, n)))
      break;
  return i;
}

static void heap_zone_batch_free(malloc_zone_t* z, void** p, unsigned count) {
  while (count--)
    heap_zone_free(z, p[count]);
}

static size_t heap_zone_good_size(malloc_zone_t* z, size_t n) {
  (void)z;
  return malloc_good_size(n);
}

static boolean_t heap_zone_check(malloc_zone_t* z) {
  (void)z;
  return 1;
}

static void heap_zone_print(malloc_zone_t* z, boolean_t verbose) {
  (void)z;
  (void)verbose;
}

static void heap_zone_log(malloc_zone_t* z, void* address) {
  (void)z;
  (void)address;
}

static void heap_zone_lock(malloc_zone_t* z) {
  (void)z;
}

static void heap_zone_statistics(malloc_zone_t* z, malloc_statistics_t* st) {
  malloc_zone_statistics(z, st);
}

static struct malloc_introspection_t heap_introspect = {
  .good_size = heap_zone_good_size,
  .check = heap_zone_check,
  .print = heap_zone_print,
  .log = heap_zone_log,
  .force_lock = heap_zone_lock,
  .force_unlock = heap_zone_lock,
  .statistics = heap_zone_statistics,
};

#define HEAP_ZONE(name)                                                                                                \
  {                                                                                                                    \
    .size = heap_zone_size, .malloc = heap_zone_malloc, .calloc = heap_zone_calloc, .valloc = heap_zone_valloc,        \
    .free = heap_zone_free, .realloc = heap_zone_realloc, .destroy = heap_zone_destroy, .zone_name = name,             \
    .batch_malloc = heap_zone_batch_malloc, .batch_free = heap_zone_batch_free, .introspect = &heap_introspect,        \
    .version = 6, .memalign = heap_zone_memalign                                                                       \
  }

static const char default_name[] = "DefaultMallocZone";
static malloc_zone_t default_zone = HEAP_ZONE(default_name);
static malloc_zone_t* zone_list[ZONE_PAGE / sizeof(void*)] __attribute__((aligned(ZONE_PAGE))) = {&default_zone};
malloc_zone_t** malloc_zones = zone_list;
unsigned malloc_num_zones = 1;
static volatile int zone_lock;
static malloc_zone_t* purgeable_zone;

/* malloc_size and malloc_zone_from_ptr walk the list without zone_lock, as a size function may call them again.
   As libmalloc does, they count themselves in readers[epoch & 1]. A removal moves to the next epoch and waits for
   the readers of the last one, so the caller may then free the zone. removal_lock orders the removals. */
static volatile unsigned epoch, readers[2];
static volatile int removal_lock;
extern void mrun_tyield(void);

static unsigned enter_zone_list(void) {
  for (;;) {
    unsigned e = __atomic_load_n(&epoch, __ATOMIC_SEQ_CST);

    __atomic_add_fetch(&readers[e & 1], 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&epoch, __ATOMIC_SEQ_CST) == e)
      return e;
    __atomic_sub_fetch(&readers[e & 1], 1, __ATOMIC_SEQ_CST);
  }
}

/* Returns 0 when a zone was removed meanwhile: the others moved, so the walk may have missed one. */
static int leave_zone_list(unsigned e) {
  int same = __atomic_load_n(&epoch, __ATOMIC_SEQ_CST) == e;

  __atomic_sub_fetch(&readers[e & 1], 1, __ATOMIC_SEQ_CST);
  return same;
}

static malloc_zone_t* zone_at(unsigned i) {
  return i < __atomic_load_n(&malloc_num_zones, __ATOMIC_ACQUIRE) ? __atomic_load_n(&zone_list[i], __ATOMIC_ACQUIRE)
                                                                  : NULL;
}

/* The child of fork: the readers and removals of other threads do not exist. */
void mrun_zones_after_fork(void) {
  readers[0] = readers[1] = 0;
  removal_lock = 0;
}

/* fork (fork.c): no other thread changes the zones or allocates from one with locks of its own (AddressSanitizer). */
void mrun_zones_lock(int on) {
  if (on)
    mrun_lock(&zone_lock);

  for (unsigned i = 0; i < malloc_num_zones; i++) {
    malloc_zone_t* z = zone_list[i];
    struct malloc_introspection_t* in = z ? (struct malloc_introspection_t*)z->introspect : NULL;
    void (*fn)(malloc_zone_t*) = !in ? NULL : on ? in->force_lock : in->force_unlock;

    if (fn)
      fn(z);
  }

  if (!on)
    mrun_unlock(&zone_lock);
}

malloc_zone_t* malloc_default_zone(void) {
  return &default_zone;
}

/* As libmalloc: writable while it changes, read-only otherwise. */
void malloc_zone_register(malloc_zone_t* z) {
  mrun_lock(&zone_lock);
  if (malloc_num_zones < sizeof zone_list / sizeof *zone_list) {
    mprotect(zone_list, sizeof zone_list, PROT_READ | PROT_WRITE);
    __atomic_store_n(&zone_list[malloc_num_zones], z, __ATOMIC_RELEASE);
    __atomic_store_n(&malloc_num_zones, malloc_num_zones + 1, __ATOMIC_RELEASE);
    mprotect(zone_list, sizeof zone_list, PROT_READ);
  }
  mrun_unlock(&zone_lock);
}

void malloc_zone_unregister(malloc_zone_t* z) {
  unsigned i, old = 0;
  int removed = 0;

  mrun_lock(&removal_lock);
  mrun_lock(&zone_lock);
  for (i = 0; i < malloc_num_zones; i++)
    if (zone_list[i] == z) {
      mprotect(zone_list, sizeof zone_list, PROT_READ | PROT_WRITE);
      for (unsigned k = i; k + 1 < malloc_num_zones; k++)
        __atomic_store_n(&zone_list[k], zone_list[k + 1], __ATOMIC_RELEASE);
      __atomic_store_n(&malloc_num_zones, malloc_num_zones - 1, __ATOMIC_RELEASE);
      __atomic_store_n(&zone_list[malloc_num_zones], NULL, __ATOMIC_RELEASE);
      mprotect(zone_list, sizeof zone_list, PROT_READ);
      old = __atomic_fetch_add(&epoch, 1, __ATOMIC_SEQ_CST);
      removed = 1;
      break;
    }
  mrun_unlock(&zone_lock);
  while (removed && __atomic_load_n(&readers[old & 1], __ATOMIC_SEQ_CST))
    mrun_tyield();
  mrun_unlock(&removal_lock);
}

/* A zone of its own page, read-only after creation (as on macOS since 10.7; malloc_set_zone_name unprotects it).
   start_size and flags change nothing. */
malloc_zone_t* malloc_create_zone(vm_size_t start_size, unsigned flags) {
  static const malloc_zone_t proto = HEAP_ZONE(NULL);
  malloc_zone_t* z = mmap(0, ZONE_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  (void)start_size;
  (void)flags;
  if (z == MAP_FAILED)
    return NULL;
  *z = proto;
  mprotect(z, ZONE_PAGE, PROT_READ);
  malloc_zone_register(z);
  return z;
}

/* The blocks of the zone stay allocated: the heap does not know which zone a block came from. */
void malloc_destroy_zone(malloc_zone_t* z) {
  malloc_zone_unregister(z);
  if (z->destroy == heap_zone_destroy && z->zone_name)
    free((void*)z->zone_name);
  z->destroy(z);
}

malloc_zone_t* malloc_default_purgeable_zone(void) {
  mrun_lock(&zone_lock);
  malloc_zone_t* z = purgeable_zone;
  mrun_unlock(&zone_lock);

  if (!z) {
    z = malloc_create_zone(0, 0);
    if (!z)
      return &default_zone;
    malloc_set_zone_name(z, "DefaultPurgeableMallocZone");
    mrun_lock(&zone_lock);
    if (purgeable_zone) {
      mrun_unlock(&zone_lock);
      malloc_destroy_zone(z);
      return purgeable_zone;
    }
    purgeable_zone = z;
    mrun_unlock(&zone_lock);
  }
  return z;
}

/* Nothing is ever purged, so the contents are always still there (0). */
void malloc_make_purgeable(void* p) {
  (void)p;
}

int malloc_make_nonpurgeable(void* p) {
  (void)p;
  return 0;
}

void malloc_set_zone_name(malloc_zone_t* z, const char* name) {
  int own_page = z != &default_zone && !((uintptr_t)z & (getpagesize() - 1));
  const char* old = z->zone_name;
  char* copy = NULL;

  if (name) {
    size_t n = strlen(name) + 1;

    if ((copy = malloc_zone_malloc(z, n)))
      memcpy(copy, name, n);
  }
  if (own_page)
    mprotect(z, sizeof *z, PROT_READ | PROT_WRITE);
  z->zone_name = copy;
  if (own_page)
    mprotect(z, sizeof *z, PROT_READ);
  if (old && old != default_name)
    malloc_zone_free(z, (void*)old);
}

const char* malloc_get_zone_name(malloc_zone_t* z) {
  return z->zone_name;
}

void* malloc_zone_malloc(malloc_zone_t* z, size_t n) {
  return z->malloc(z, n);
}

void* malloc_zone_calloc(malloc_zone_t* z, size_t count, size_t n) {
  return z->calloc(z, count, n);
}

void* malloc_zone_valloc(malloc_zone_t* z, size_t n) {
  return z->valloc(z, n);
}

void* malloc_zone_realloc(malloc_zone_t* z, void* p, size_t n) {
  return z->realloc(z, p, n);
}

void* malloc_zone_memalign(malloc_zone_t* z, size_t align, size_t n) {
  if (z->version < 5 || !z->memalign)
    return NULL;
  return z->memalign(z, align, n);
}

void malloc_zone_free(malloc_zone_t* z, void* p) {
  if (p)
    z->free(z, p);
}

void malloc_zone_destroy(malloc_zone_t* z) {
  malloc_destroy_zone(z);
}

unsigned malloc_zone_batch_malloc(malloc_zone_t* z, size_t n, void** out, unsigned count) {
  if (z->batch_malloc)
    return z->batch_malloc(z, n, out, count);
  return heap_zone_batch_malloc(z, n, out, count);
}

void malloc_zone_batch_free(malloc_zone_t* z, void** p, unsigned count) {
  if (z->batch_free)
    z->batch_free(z, p, count);
  else
    while (count--)
      malloc_zone_free(z, p[count]);
}

/* The registered zone that owns p: the first one whose size function claims it. */
malloc_zone_t* malloc_zone_from_ptr(const void* p) {
  malloc_zone_t* z;
  unsigned e;

  if (!p)
    return NULL;
  do {
    e = enter_zone_list();
    for (unsigned i = 0; (z = zone_at(i)) && !z->size(z, p); i++)
      ;
  } while (!leave_zone_list(e) && !z);
  return z;
}

boolean_t malloc_zone_claimed_address(malloc_zone_t* z, void* p) {
  return p && z->size(z, p) != 0;
}

size_t malloc_size(const void* p) {
  size_t n = mrun_heap_size(p);
  unsigned e;

  if (n || !p)
    return n;
  do {
    malloc_zone_t* z;

    e = enter_zone_list();
    for (unsigned i = 0; !n && (z = zone_at(i)); i++)
      if (z->size != heap_zone_size)
        n = z->size(z, p);
  } while (!leave_zone_list(e) && !n);
  return n;
}

void* valloc(size_t n) {
  return mrun_aligned((size_t)getpagesize(), n);
}

kern_return_t malloc_get_all_zones(task_t task, memory_reader_t reader, vm_address_t** addresses, unsigned* count) {
  (void)task;
  (void)reader;
  *addresses = (vm_address_t*)malloc_zones;
  *count = malloc_num_zones;
  return 0;
}

size_t malloc_zone_pressure_relief(malloc_zone_t* z, size_t goal) {
  (void)z;
  (void)goal;
  return 0;
}

boolean_t malloc_zone_check(malloc_zone_t* z) {
  (void)z;
  return 1;
}

void malloc_zone_print(malloc_zone_t* z, boolean_t verbose) {
  (void)z;
  (void)verbose;
}

void malloc_zone_log(malloc_zone_t* z, void* address) {
  (void)z;
  (void)address;
}

struct mstats mstats(void) {
  malloc_statistics_t st = {0};
  struct mstats m;

  malloc_zone_statistics(0, &st);
  m.bytes_total = st.size_allocated;
  m.chunks_used = st.blocks_in_use;
  m.bytes_used = st.size_in_use;
  m.chunks_free = 0; /* the number of free blocks is not known */
  m.bytes_free = st.size_allocated - st.size_in_use;
  return m;
}

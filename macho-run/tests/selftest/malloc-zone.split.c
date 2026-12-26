//--- malloc-zone.c
// The malloc zone calls of libmalloc (libc/malloc/malloc-zone.c): the default zone, zones of malloc_create_zone, a zone of
// the program registered with malloc_zone_register (as AddressSanitizer registers its own), the list malloc_zones,
// the purgeable calls and valloc. The expected output, malloc-zone.expected, is from macOS 26 (x86_64).
#include <malloc/malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern malloc_zone_t** malloc_zones;
extern unsigned malloc_num_zones;

static char pool[4096] __attribute__((aligned(16)));
static int calls;

static int in_pool(const void* p) {
  return (const char*)p >= pool && (const char*)p < pool + sizeof pool;
}

static size_t my_size(malloc_zone_t* z, const void* p) {
  (void)z;
  return in_pool(p) ? 64 : 0;
}

static void* my_malloc(malloc_zone_t* z, size_t n) {
  (void)z;
  (void)n;
  calls += 1;
  return pool;
}

static void my_free(malloc_zone_t* z, void* p) {
  (void)z;
  if (in_pool(p))
    calls += 100;
}

static const char* name_of(malloc_zone_t* z) {
  const char* s = malloc_get_zone_name(z);
  return s ? s : "(null)";
}

int main(void) {
  malloc_zone_t* d = malloc_default_zone();
  unsigned n0 = malloc_num_zones;
  int x;

  printf("default zone %d, registered %d\n", d != 0, n0 >= 1);
  void* p = malloc(40);
  printf("from_ptr(malloc) %d, from_ptr(stack) null %d, from_ptr(NULL) null %d\n", malloc_zone_from_ptr(p) != 0,
         malloc_zone_from_ptr(&x) == 0, malloc_zone_from_ptr(0) == 0);
  printf("malloc_size(stack) %zu, malloc_size(global) %zu\n", malloc_size(&x), malloc_size(pool));
  free(p);
  p = malloc_zone_malloc(d, 40);
  printf("default zone malloc %d size>=40 %d\n", p != 0, malloc_size(p) >= 40);
  free(p);
  p = malloc_zone_calloc(d, 10, 10);
  int zero = 1;
  for (int i = 0; i < 100; i++)
    zero &= ((char*)p)[i] == 0;
  printf("default zone calloc zero %d\n", zero);
  malloc_zone_free(d, p);

  malloc_zone_t* z = malloc_create_zone(0, 0);
  printf("create %d, zones +%u, last %d, name %s\n", z != 0, malloc_num_zones - n0,
         malloc_zones[malloc_num_zones - 1] == z, name_of(z));
  malloc_set_zone_name(z, "test-zone");
  printf("name %s\n", name_of(z));
  malloc_set_zone_name(z, "second");
  printf("name %s\n", name_of(z));
  char* q = malloc_zone_malloc(z, 100);
  strcpy(q, "zone block");
  printf("zone malloc size>=100 %d\n", malloc_size(q) >= 100);
  q = malloc_zone_realloc(z, q, 5000);
  printf("zone realloc keeps %d size>=5000 %d\n", strcmp(q, "zone block") == 0, malloc_size(q) >= 5000);
  malloc_zone_free(z, q);
  q = malloc_zone_memalign(z, 256, 10);
  printf("zone memalign 256 %d\n", q && ((uintptr_t)q & 255) == 0);
  malloc_zone_free(z, q);
  q = malloc_zone_valloc(z, 10);
  printf("zone valloc page %d\n", q && ((uintptr_t)q & (getpagesize() - 1)) == 0);
  malloc_zone_free(z, q);
  void* b[5];
  unsigned got = malloc_zone_batch_malloc(z, 32, b, 5);
  printf("batch_malloc %u\n", got);
  malloc_zone_batch_free(z, b, got);
  malloc_destroy_zone(z);
  printf("destroy: zones +%u\n", malloc_num_zones - n0);

  static struct malloc_introspection_t intro;
  static malloc_zone_t mine;
  mine.size = my_size;
  mine.malloc = my_malloc;
  mine.free = my_free;
  mine.introspect = &intro;
  mine.version = 6;
  mine.zone_name = "mine";
  malloc_zone_register(&mine);
  printf("register: zones +%u, last %d\n", malloc_num_zones - n0, malloc_zones[malloc_num_zones - 1] == &mine);
  printf("mine: from_ptr %d, malloc_size %zu\n", malloc_zone_from_ptr(pool + 16) == &mine, malloc_size(pool + 16));
  p = malloc_zone_malloc(&mine, 10);
  malloc_zone_free(&mine, p);
  printf("mine: malloc is pool %d, calls %d, name %s\n", p == pool, calls, name_of(&mine));
  p = malloc(24);
  printf("malloc block not mine %d\n", malloc_zone_from_ptr(p) != &mine);
  free(p);
  malloc_zone_unregister(&mine);
  printf("unregister: zones +%u, from_ptr null %d, malloc_size %zu\n", malloc_num_zones - n0,
         malloc_zone_from_ptr(pool + 16) == 0, malloc_size(pool + 16));

  malloc_zone_t* pz = malloc_default_purgeable_zone();
  printf("purgeable %d, same %d, not default %d, name %s\n", pz != 0, malloc_default_purgeable_zone() == pz, pz != d,
         name_of(pz));
  p = malloc_zone_malloc(pz, 8192);
  malloc_make_purgeable(p);
  printf("make_nonpurgeable %d\n", malloc_make_nonpurgeable(p));
  malloc_zone_free(pz, p);
  p = valloc(10);
  printf("valloc page %d\n", ((uintptr_t)p & (getpagesize() - 1)) == 0);
  free(p);

  struct mstats st = mstats();
  printf("mstats %d %d %d\n", st.bytes_used > 0, st.chunks_used > 0, st.bytes_total >= st.bytes_used);
  return 0;
}
//--- malloc-zone.expected
default zone 1, registered 1
from_ptr(malloc) 1, from_ptr(stack) null 1, from_ptr(NULL) null 1
malloc_size(stack) 0, malloc_size(global) 0
default zone malloc 1 size>=40 1
default zone calloc zero 1
create 1, zones +1, last 1, name (null)
name test-zone
name second
zone malloc size>=100 1
zone realloc keeps 1 size>=5000 1
zone memalign 256 1
zone valloc page 1
batch_malloc 5
destroy: zones +0
register: zones +1, last 1
mine: from_ptr 1, malloc_size 64
mine: malloc is pool 1, calls 101, name mine
malloc block not mine 1
unregister: zones +0, from_ptr null 1, malloc_size 0
purgeable 1, same 1, not default 1, name DefaultPurgeableMallocZone
make_nonpurgeable 0
valloc page 1
mstats 1 1 1

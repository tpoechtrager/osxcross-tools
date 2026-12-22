/* reallocf, valloc and the malloc zone calls of macOS, which all go to the one heap of libc.c. */
#include <stddef.h>
#include <stdint.h>

extern void* malloc(size_t);
extern void* calloc(size_t, size_t);
extern void* realloc(void*, size_t);
extern void free(void*);
extern size_t malloc_size(const void*);
extern void* emu_aligned(size_t, size_t);
extern int getpagesize(void);

void* reallocf(void* p, size_t n) {
  void* q = realloc(p, n);

  if (!q && n)
    free(p);
  return q;
}

void* valloc(size_t n) {
  return emu_aligned((size_t)getpagesize(), n);
}

/* Zones that a program creates (SQLite does) share the one heap. They keep the function table of Darwin's
   malloc_zone_t, which such programs call directly: reserved1, reserved2, size, malloc, calloc, valloc, free,
   realloc, destroy, zone_name. */
struct emu_zone {
  void *r1, *r2;
  size_t (*size)(struct emu_zone*, const void*);
  void* (*malloc)(struct emu_zone*, size_t);
  void* (*calloc)(struct emu_zone*, size_t, size_t);
  void* (*valloc)(struct emu_zone*, size_t);
  void (*free)(struct emu_zone*, void*);
  void* (*realloc)(struct emu_zone*, void*, size_t);
  void (*destroy)(struct emu_zone*);
  const char* name;
  char pad[256];
};

static size_t zsize(struct emu_zone* z, const void* p) { (void)z; return malloc_size(p); }
static void* zmalloc(struct emu_zone* z, size_t n) { (void)z; return malloc(n); }
static void* zcalloc(struct emu_zone* z, size_t c, size_t n) { (void)z; return calloc(c, n); }
static void* zvalloc(struct emu_zone* z, size_t n) { (void)z; return valloc(n); }
static void zfree(struct emu_zone* z, void* p) { (void)z; free(p); }
static void* zrealloc(struct emu_zone* z, void* p, size_t n) { (void)z; return realloc(p, n); }
static void zdestroy(struct emu_zone* z) { (void)z; }

static struct emu_zone default_zone;

static void zone_init(struct emu_zone* z) {
  z->size = zsize; z->malloc = zmalloc; z->calloc = zcalloc; z->valloc = zvalloc;
  z->free = zfree; z->realloc = zrealloc; z->destroy = zdestroy;
}

void* malloc_default_zone(void) {
  if (!default_zone.malloc)
    zone_init(&default_zone);
  return &default_zone;
}

void* malloc_zone_malloc(void* zone, size_t n) {
  (void)zone;
  return malloc(n);
}

void* malloc_zone_calloc(void* zone, size_t count, size_t n) {
  (void)zone;
  return calloc(count, n);
}

void* malloc_zone_valloc(void* zone, size_t n) {
  (void)zone;
  return valloc(n);
}

void* malloc_zone_realloc(void* zone, void* p, size_t n) {
  (void)zone;
  return realloc(p, n);
}

void* malloc_zone_memalign(void* zone, size_t align, size_t n) {
  (void)zone;
  return emu_aligned(align, n);
}

void malloc_zone_free(void* zone, void* p) {
  (void)zone;
  free(p);
}

/* Only the heap exists: a pointer it did not allocate belongs to no zone. */
void* malloc_zone_from_ptr(const void* p) {
  return malloc_size(p) ? malloc_default_zone() : 0;
}

void* malloc_create_zone(size_t start_size, unsigned flags) {
  struct emu_zone* z = calloc(1, sizeof *z);

  (void)start_size;
  (void)flags;
  if (z)
    zone_init(z);
  return z;
}

void malloc_set_zone_name(void* zone, const char* name) {
  ((struct emu_zone*)zone)->name = name;
}

void malloc_destroy_zone(void* zone) {
  free(zone);
}

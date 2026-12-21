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

static char default_zone[64];

void* malloc_default_zone(void) {
  return default_zone;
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
  return malloc_size(p) ? default_zone : 0;
}

/* Zones that a program creates (SQLite does) share the one heap, so they only need an identity. */
void* malloc_create_zone(size_t start_size, unsigned flags) {
  (void)start_size;
  (void)flags;
  return calloc(1, sizeof default_zone);
}

void malloc_set_zone_name(void* zone, const char* name) {
  (void)zone;
  (void)name;
}

void malloc_destroy_zone(void* zone) {
  free(zone);
}

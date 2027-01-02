/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The typed allocation calls of <malloc/_malloc_type.h> (malloc_type_*, which Clang emits with -ftyped-memory): the
   type identifier is ignored. */
#include <malloc/malloc.h>
#include <stddef.h>
#include <stdlib.h>

typedef unsigned long long type_id_t;
extern void* reallocf(void*, size_t);
extern int posix_memalign(void**, size_t, size_t);
extern void* aligned_alloc(size_t, size_t);
extern void* valloc(size_t);

void* malloc_type_malloc(size_t size, type_id_t id) {
  (void)id;
  return malloc(size);
}

void* malloc_type_calloc(size_t count, size_t size, type_id_t id) {
  (void)id;
  return calloc(count, size);
}

void malloc_type_free(void* p, type_id_t id) {
  (void)id;
  free(p);
}

void* malloc_type_realloc(void* p, size_t size, type_id_t id) {
  (void)id;
  return realloc(p, size);
}

void* malloc_type_valloc(size_t size, type_id_t id) {
  (void)id;
  return valloc(size);
}

void* malloc_type_aligned_alloc(size_t align, size_t size, type_id_t id) {
  (void)id;
  return aligned_alloc(align, size);
}

int malloc_type_posix_memalign(void** p, size_t align, size_t size, type_id_t id) {
  (void)id;
  return posix_memalign(p, align, size);
}

void* malloc_type_zone_malloc(malloc_zone_t* zone, size_t size, type_id_t id) {
  (void)id;
  return malloc_zone_malloc(zone, size);
}

void* malloc_type_zone_calloc(malloc_zone_t* zone, size_t count, size_t size, type_id_t id) {
  (void)id;
  return malloc_zone_calloc(zone, count, size);
}

void malloc_type_zone_free(malloc_zone_t* zone, void* p, type_id_t id) {
  (void)id;
  malloc_zone_free(zone, p);
}

void* malloc_type_zone_realloc(malloc_zone_t* zone, void* p, size_t size, type_id_t id) {
  (void)id;
  return malloc_zone_realloc(zone, p, size);
}

void* malloc_type_zone_valloc(malloc_zone_t* zone, size_t size, type_id_t id) {
  (void)id;
  return malloc_zone_valloc(zone, size);
}

void* malloc_type_zone_memalign(malloc_zone_t* zone, size_t align, size_t size, type_id_t id) {
  (void)id;
  return malloc_zone_memalign(zone, align, size);
}

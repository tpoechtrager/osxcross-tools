/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* hcreate, hsearch and hdestroy of <search.h>: chains in a table whose size hcreate fixes, as on Darwin, where
   hdestroy also frees the keys. */
#include <errno.h>
#include <search.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct item {
  struct item* next;
  ENTRY entry;
};

static struct item** buckets;
static size_t mask;

static size_t hash(const char* key) {
  uint32_t h = 2166136261u; /* FNV-1a */

  while (*key)
    h = (h ^ (unsigned char)*key++) * 16777619u;
  return h;
}

int hcreate(size_t nel) {
  size_t size = 16;

  if (buckets) {
    errno = EINVAL;
    return 0;
  }

  while (size < nel && size < (1u << 24))
    size *= 2;

  buckets = calloc(size, sizeof *buckets);
  if (!buckets)
    return 0;
  mask = size - 1;
  return 1;
}

void hdestroy(void) {
  if (!buckets)
    return;

  for (size_t i = 0; i <= mask; i++)
    for (struct item *p = buckets[i], *next; p; p = next) {
      next = p->next;
      free(p->entry.key);
      free(p);
    }

  free(buckets);
  buckets = NULL;
}

ENTRY* hsearch(ENTRY e, ACTION action) {
  if (!buckets)
    return NULL;

  struct item** bucket = &buckets[hash(e.key) & mask];

  for (struct item* p = *bucket; p; p = p->next)
    if (!strcmp(p->entry.key, e.key))
      return &p->entry;

  if (action == FIND)
    return NULL;

  struct item* p = malloc(sizeof *p);

  if (!p)
    return NULL;
  p->entry = e;
  p->next = *bucket;
  *bucket = p;
  return &p->entry;
}

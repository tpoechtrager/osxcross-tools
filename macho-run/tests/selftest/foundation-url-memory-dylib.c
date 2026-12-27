// Lets every realloc of 32 MiB or more fail (foundation-url-memory.m).
#include <stdlib.h>

static void* small_realloc(void* memory, size_t size) {
  return size >= 32u << 20 ? NULL : realloc(memory, size);
}

__attribute__((used, section("__DATA,__interpose"))) static const struct {
  const void* replacement;
  const void* original;
} interpose = {(const void*)small_realloc, (const void*)realloc};

// free() clears a block of up to 1008 bytes, as on macOS 26, which only leaves a few bytes of its own free lists in
// it (links in the first 16 bytes, a size word further up). Programs that read memory after freeing it depend on this: llvm-size of the Command Line Tools keeps a
// pointer into a freed string and prints every slice of a universal file because of it. Larger blocks keep their
// contents on macOS. Exit status 0, or the number of the step that failed.
#include <stdlib.h>
#include <string.h>

// Reads through a volatile pointer: the compiler must not use what it knows about freed memory.
static int cleared(const unsigned char* volatile p, size_t n)
{
  size_t left = 0;
  for (size_t i = 0; i < n; i++)
    left += p[i] != 0;
  return left <= 16;
}

int main(void)
{
  static const size_t sizes[] = {32, 48, 100, 256, 512, 1008};
  void* (*volatile alloc)(size_t) = malloc;
  void (*volatile release)(void*) = free;

  for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++)
    {
      unsigned char* p = alloc(sizes[i]);
      void* guard = alloc(sizes[i]);
      memset(p, 0xaa, sizes[i]);
      release(p);
      if (!cleared(p, sizes[i]))
        return 1;
      release(guard);
    }

  // The string of a target triple: nothing of it is left at the start either.
  char* s = alloc(32);
  strcpy(s, "x86_64-apple-darwin25.0.0");
  release(s);
  if (!memcmp(s, "x86_64", 6))
    return 2;

  // A block that was freed is cleared when malloc returns it again.
  unsigned char* p = alloc(16);
  memset(p, 0xaa, 16);
  release(p);
  p = alloc(16);
  if (!!memcmp(p, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16))
    return 3;
  release(p);

  // realloc frees the old block when it moves.
  p = alloc(100);
  void* guard = alloc(100);
  memset(p, 0xaa, 100);
  void* q = realloc(p, 5000);
  if (q != (void*)p && !cleared(p, 100))
    return 4;
  release(q);
  release(guard);

  // An aligned block.
  void* a;
  if (posix_memalign(&a, 256, 200))
    return 5;
  memset(a, 0xaa, 200);
  release(a);
  if (!cleared(a, 200))
    return 6;
  return 0;
}

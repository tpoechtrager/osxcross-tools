// MAP_FIXED replaces what is mapped there. The loader hands out mmap addresses from 64 GB to 252 GB; the ranges here lie
// at both ends of that area and reach out of it, and the one at the start covers the first mapping, the C library's heap
// chunk. The program prints with write and ends with _exit, because the C library's data is gone then. The expected
// output, mmap-fixed-replace.expected, is from macOS 26.
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void say(const char* s)
{
  write(1, s, strlen(s));
}

static void* fixed(uintptr_t addr, size_t len)
{
  return mmap((void*)addr, len, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0);
}

static void region(const char* name, uintptr_t base, size_t len)
{
  char* a = (char*)fixed(base, len);
  int ok = (uintptr_t)a == base;

  say(name);
  say(ok ? ": mapped at the address\n" : ": FAILED to map at the address\n");

  if (!ok)
    return;

  a[0] = 1;
  a[len / 2] = 2;
  a[len - 1] = 3;

  // Over the middle, then over everything again.
  char* b = (char*)fixed(base + len / 2 - 0x100000, 0x200000);

  say(name);
  say((uintptr_t)b == base + len / 2 - 0x100000 && a[0] == 1 && a[len - 1] == 3 && a[len / 2] == 0 ? ": middle replaced, the rest kept\n"
                                                                                                      : ": FAILED to replace the middle\n");
  b = (char*)fixed(base, len);
  say(name);
  say((uintptr_t)b == base && a[0] == 0 && a[len - 1] == 0 ? ": everything replaced\n" : ": FAILED to replace everything\n");
  munmap(a, len);
}

int main(void)
{
  region("up to 252 GB", 0x3eff000000ull, 0x2000000);
  region("from 64 GB", 0x0fff000000ull, 0x2000000);
  _exit(0);
}

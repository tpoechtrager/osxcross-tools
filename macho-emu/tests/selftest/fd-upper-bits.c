/* A descriptor argument is an int: the upper half of a 64-bit register that carries it does not count. */
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

/* The libc functions, declared so that the whole register can be set. */
extern long wideDup2(uintptr_t from, uintptr_t to) __asm__("_dup2");
extern long wideWrite(uintptr_t fd, const void* buf, size_t n) __asm__("_write");
extern long wideLseek(uintptr_t fd, long long off, int whence) __asm__("_lseek");
extern long wideClose(uintptr_t fd) __asm__("_close");

static uintptr_t junk(int fd) {
#if UINTPTR_MAX > 0xffffffff
  return (uintptr_t)fd | (uintptr_t)0x5a5a5a5a << 32;
#else
  return fd;
#endif
}

int main(int argc, char** argv) {
  setvbuf(stdout, 0, _IONBF, 0);
  printf("dup2: %d\n", (int)wideDup2(junk(1), junk(2)));
  printf("write: %d\n", (int)wideWrite(junk(2), "x\n", 2));
  printf("dup2: %d\n", (int)wideDup2(junk(0), junk(20)));
  printf("close: %d\n", (int)wideClose(junk(20)));
  FILE* f = fopen(argv[0], "r");
  printf("lseek: %d\n", (int)wideLseek(junk(fileno(f)), 4, SEEK_SET));
  printf("close: %d\n", (int)wideClose(junk(2)));
  return 0;
}

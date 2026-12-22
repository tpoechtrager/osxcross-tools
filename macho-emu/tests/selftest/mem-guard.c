/* An access that the protection of a page forbids faults (MODE=read, write, exec, none), and the program
   ends with the status of the fault. MODE=ok makes the same accesses where they are allowed. */
#include <ptrauth.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

int main(void) {
  const char* mode = getenv("MODE");
  size_t pg = (size_t)getpagesize();
  volatile unsigned char* p = mmap(0, 3 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (!mode || p == MAP_FAILED)
    return 2;
  p[pg] = 1;
  if (!strcmp(mode, "read") || !strcmp(mode, "write") || !strcmp(mode, "ok")) {
    /* A guard page in the middle: read-only for "write", inaccessible for "read". */
    if (mprotect((void*)(p + pg), pg, !strcmp(mode, "write") ? PROT_READ : !strcmp(mode, "ok") ? PROT_READ | PROT_WRITE : PROT_NONE))
      return 3;
    p[0] = p[2 * pg] = 4; /* the neighbors stay writable */
    if (!strcmp(mode, "write"))
      return p[pg] == 1 ? (p[pg + 8] = 5, 0) : 4;
    return p[pg + 8] == 0 ? 0 : 0;
  }
  if (!strcmp(mode, "none")) { /* PROT_NONE from mmap on */
    volatile unsigned char* q = mmap(0, pg, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    return q == MAP_FAILED ? 2 : q[1];
  }
  if (!strcmp(mode, "exec")) { /* a jump into a page without PROT_EXEC */
    void (*f)(void) = (void (*)(void))ptrauth_sign_unauthenticated((void*)(p + pg), ptrauth_key_asia, 0);
    f();
    return 0;
  }
  return 2;
}

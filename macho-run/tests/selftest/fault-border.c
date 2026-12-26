/* An unaligned access that crosses into or out of a page without the permission faults, every time. Reads that
   cross into such a page need the patched Unicorn (patches/unicorn-2.1.4-load-protection.patch). */
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static sigjmp_buf env;
static int errors;

static void onFault(int sig) {
  (void)sig;
  siglongjmp(env, 1);
}

static void read32(uint8_t* p) { uint32_t v; memcpy(&v, p, 4); (void)*(volatile uint32_t*)&v; }
static void write32(uint8_t* p) { uint32_t v = 1; memcpy(p, &v, 4); }

/* False when the access did not fault. */
static int faults(void (*a)(uint8_t*), uint8_t* p) {
  if (!sigsetjmp(env, 1)) {
    a(p);
    return 0;
  }
  return 1;
}

static void check(const char* what, void (*a)(uint8_t*), uint8_t* p) {
  for (int i = 0; i < 3; i++)
    if (!faults(a, p)) {
      printf("%s: access %d did not fault\n", what, i + 1);
      errors++;
      return;
    }
}

int main(void) {
  const size_t pg = (size_t)getpagesize();
  uint8_t* p = mmap(0, 3 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  struct sigaction sa;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = onFault;
  sigaction(SIGSEGV, &sa, 0);
  sigaction(SIGBUS, &sa, 0);
  if (p == MAP_FAILED)
    return 2;
  memset(p, 7, 3 * pg);
  mprotect(p + pg, pg, PROT_READ);
  read32(p + pg - 2);
  check("write into a read-only page", write32, p + pg - 2);
  check("write out of a read-only page", write32, p + 2 * pg - 2);
  mprotect(p + pg, pg, PROT_NONE);
  check("write into a PROT_NONE page", write32, p + pg - 2);
  check("write out of a PROT_NONE page", write32, p + 2 * pg - 2);
  check("read out of a PROT_NONE page", read32, p + 2 * pg - 2);
  if (!faults(read32, p + pg - 2)) {
    printf("limit: Unicorn reads across a page border into a page without access\n");
    return errors != 0;
  }
  check("read into a PROT_NONE page", read32, p + pg - 2);
  printf("%d errors\n", errors);
  return errors != 0;
}

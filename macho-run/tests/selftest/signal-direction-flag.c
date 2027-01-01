// A signal handler starts with the direction flag clear (x86), also when the flag was set where the signal came, and
// the return sets it again. ARM has no such flag.
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#if defined(__x86_64__) || defined(__i386__)
static char *page;
static unsigned long in_handler = ~0ul;
static char copy[64]; // the middle: a copy that goes backwards stays inside

static unsigned long flags(void) {
  unsigned long f;
  __asm__ volatile("pushf\n pop %0" : "=r"(f));
  return f;
}

static void on_fault(int sig) {
  in_handler = flags();
  static const char text[16] = "forward";
  void *to = copy + 32;
  const void *from = text;
  unsigned long n = 8;
  __asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(n) : : "memory");

  if (mprotect(page, 4096, PROT_READ | PROT_WRITE))
    _exit(2);
}

int main(void) {
  signal(SIGSEGV, on_fault);
  signal(SIGBUS, on_fault);
  page = mmap(0, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (page == MAP_FAILED)
    return 2;

  unsigned long after;
  __asm__ volatile("std\n movb $1, (%1)\n pushf\n pop %0\n cld" : "=r"(after) : "r"(page) : "memory", "cc");

  if (in_handler & 0x400 || !(after & 0x400) || strcmp(copy + 32, "forward")) {
    fprintf(stderr, "signal-direction-flag: in the handler %#lx, after it %#lx, copied \"%.7s\"\n", in_handler, after, copy + 32);
    return 1;
  }

  puts("signal-direction-flag: ok");
  return 0;
}
#else
int main(void) {
  puts("signal-direction-flag: ok");
  return 0;
}
#endif

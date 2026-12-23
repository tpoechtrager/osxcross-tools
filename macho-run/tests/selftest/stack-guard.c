/* The stack of the main thread: a program may put a guard page at its lowest address, as Rust programs do before main, and
   use the rest of the stack down to it. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

__attribute__((noinline)) static int deep(char* limit, int n) {
  char frame[4096];

  memset(frame, n, sizeof frame);
  __asm__ volatile("" : : "r"(frame) : "memory");
  return frame - 3 * sizeof frame < limit ? n : deep(limit, n + 1) + (frame[1] != (char)n);
}

int main(void) {
  char* top = pthread_get_stackaddr_np(pthread_self());
  size_t size = pthread_get_stacksize_np(pthread_self()), page = (size_t)getpagesize();
  char here;
  char* low = top - size;
  void* p;

  printf("in the stack: %d\n", &here < top && &here > low);
  p = mmap(low, page, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
  printf("guard page: %d\n", p == low);
  printf("used down to it: %d\n", deep(low + page, 0) > 1000);
  return p != low;
}

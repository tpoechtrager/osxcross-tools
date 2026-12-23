// LeakSanitizer (off by default on macOS) with threads that run: it suspends them and looks for pointers in their
// registers and stacks. One thread has the only pointer to a block in a register that a call preserves, one on its
// stack, and two are in the allocator most of the time. Only the block of leak() is reported.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int __lsan_do_recoverable_leak_check(void);

static int ready, stop;

// The stack has only the complement of the pointer; the pointer itself is in rbx or x19 while the thread waits.
__attribute__((noinline)) static void* in_register(void* a) {
  uintptr_t v = ~(uintptr_t)malloc(333);

#if defined(__x86_64__)
  __asm__ volatile("movq %0, %%rbx\n notq %%rbx\n lock incl %1\n"
                   "1: movl %2, %%eax\n testl %%eax, %%eax\n je 1b\n xorl %%ebx, %%ebx"
                   :
                   : "r"(v), "m"(ready), "m"(stop)
                   : "rax", "rbx", "cc", "memory");
#elif defined(__aarch64__)
  __asm__ volatile("mvn x19, %0\n"
                   "2: ldaxr w8, [%1]\n add w8, w8, #1\n stlxr w9, w8, [%1]\n cbnz w9, 2b\n"
                   "1: ldar w8, [%2]\n cbz w8, 1b\n mov x19, #0"
                   :
                   : "r"(v), "r"(&ready), "r"(&stop)
                   : "x8", "x9", "x19", "cc", "memory");
#endif
  free((void*)~v);
  return a;
}

static void* on_stack(void* a) {
  void* volatile p = malloc(444);

  __atomic_add_fetch(&ready, 1, __ATOMIC_SEQ_CST);
  while (!__atomic_load_n(&stop, __ATOMIC_SEQ_CST))
    usleep(1000);
  free(p);
  return a;
}

static void* allocator(void* a) {
  __atomic_add_fetch(&ready, 1, __ATOMIC_SEQ_CST);
  while (!__atomic_load_n(&stop, __ATOMIC_SEQ_CST))
    free(malloc(50));
  return a;
}

__attribute__((noinline)) static void leak(void) {
  void* volatile p = malloc(1234);

  memset(p, 1, 10);
  p = 0;
}

int main(void) {
  void* (*fn[4])(void*) = {in_register, on_stack, allocator, allocator};
  pthread_t t[4];

  for (int i = 0; i < 4; i++)
    pthread_create(&t[i], 0, fn[i], 0);
  while (__atomic_load_n(&ready, __ATOMIC_SEQ_CST) != 4)
    usleep(1000);

  int leaks = 0;

  for (int i = 0; i < 10; i++)
    leaks += __lsan_do_recoverable_leak_check() != 0;
  printf("no leak: %d\n", leaks);
  leak();
  printf("leak: %d\n", __lsan_do_recoverable_leak_check() != 0);
  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  for (int i = 0; i < 4; i++)
    pthread_join(t[i], 0);
  fflush(stdout);
  _exit(0); // no other check at exit
}

//--- thr-fixed-slots.c
/* The thread data that programs reach without a call, at %gs on x86_64 and TPIDRRO_EL0 on arm64: a slot per pthread key,
   the first key of a program is 258, and slot 6 is for the language runtimes (Go keeps its goroutine there on x86_64). Linked with
   dyld, because the loader changes the system register in the code of a dyld-linked arm64 program. The expected output is
   what macOS 27 prints. */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>

static pthread_key_t key;

static void** slots(void) {
  uintptr_t base;

#if defined(__x86_64__)
  __asm__ volatile("movq %%gs:0, %0" : "=r"(base)); /* %gs:0 is the pthread_t, which has the slots at a fixed offset */
  return (void**)base;
#else
  __asm__ volatile("mrs %0, TPIDRRO_EL0" : "=r"(base));
  return (void**)(base & ~(uintptr_t)7);
#endif
}

static void* slot(long i) {
#if defined(__x86_64__)
  void* v;

  __asm__ volatile("movq %%gs:(%1), %0" : "=r"(v) : "r"(i * 8));
  return v;
#else
  return slots()[i];
#endif
}

static void set_slot(long i, void* v) {
#if defined(__x86_64__)
  __asm__ volatile("movq %0, %%gs:(%1)" : : "r"(v), "r"(i * 8));
#else
  slots()[i] = v;
#endif
}

static void* work(void* arg) {
  long bad = 0;

  if (slot(6) != 0 || slot((long)key) != 0)
    return (void*)1;
  pthread_setspecific(key, arg);
  set_slot(6, arg);
  for (int i = 0; i < 200; i++) {
    errno = i;
    bad += slot(6) != arg || slot((long)key) != arg || pthread_getspecific(key) != arg || slot(0) != (void*)pthread_self();
    sched_yield();
  }
  return (void*)bad;
}

int main(void) {
  pthread_t t[4];
  pthread_key_t last = 0, k;
  void* r;
  long bad = 0;
  int count = 1;

  setvbuf(stdout, 0, _IONBF, 0);
  printf("create: %d first key %lu\n", pthread_key_create(&key, 0), (unsigned long)key);
  for (long i = 0; i < 4; i++)
    pthread_create(&t[i], 0, work, (void*)(0x1000 + i));
  bad = (long)work((void*)0x2000);
  for (int i = 0; i < 4; i++) {
    pthread_join(t[i], &r);
    bad += (long)r;
  }
  printf("slots: %ld wrong\n", bad);

  while (pthread_key_create(&k, 0) == 0) {
    last = k;
    count++;
  }
  printf("last key %lu, %d keys\n", (unsigned long)last, count);
  printf("set: %d %d %d\n", pthread_setspecific(last, &k), pthread_setspecific(768, &k), pthread_setspecific(6, &k));
  printf("delete: %d, then get %p\n", pthread_key_delete(last), pthread_getspecific(last) == &k ? (void*)1 : (void*)0);
  return 0;
}
//--- thr-fixed-slots.expected
create: 0 first key 258
slots: 0 wrong
last key 767, 510 keys
set: 0 22 22
delete: 0, then get 0x0

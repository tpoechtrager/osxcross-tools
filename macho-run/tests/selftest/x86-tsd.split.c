/* Darwin's thread data at the segment register of i386 and x86_64. */
//--- i386-tsd.c
/* Darwin's thread data at %gs on i386: %gs:0 is the pthread_t of the thread, %gs:4 the address of its errno. Several
   threads check it while they take turns (sched_yield), together with a pthread key and a __thread variable. */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>

static pthread_key_t key;
static __thread long tlv;
static int bad;

static void* gs_word(int i)
{
  void* v;
  if (i == 0)
    __asm__ volatile("movl %%gs:0, %0" : "=r"(v));
  else
    __asm__ volatile("movl %%gs:4, %0" : "=r"(v));
  return v;
}

static int check(long id)
{
  if (gs_word(0) != (void*) pthread_self())
    return 1;
  if (gs_word(1) != (void*) &errno)
    return 2;
  if (pthread_getspecific(key) != (void*) (id + 100) || tlv != id)
    return 3;
  return 0;
}

static void* work(void* arg)
{
  long id = (long) arg;
  pthread_setspecific(key, (void*) (id + 100));
  tlv = id;
  errno = (int) id;
  for (int i = 0; i < 300; i++) {
    int e = check(id);
    if (e || errno != (int) id) {
      printf("thread %ld: check %d failed in round %d\n", id, e ? e : 4, i);
      __atomic_store_n(&bad, 1, __ATOMIC_SEQ_CST);
      break;
    }
    sched_yield();
  }
  return 0;
}

int main(void)
{
  pthread_t t[4];
  pthread_key_create(&key, 0);
  if (work((void*) 0), bad)
    return 1;
  for (long i = 1; i < 4; i++)
    pthread_create(&t[i], 0, work, (void*) i);
  work((void*) 0);
  for (int i = 1; i < 4; i++)
    pthread_join(t[i], 0);
  if (bad)
    return 1;
  printf("ok\n");
  return 0;
}
//--- x86_64-tsd.c
/* Darwin's thread data at %gs on x86_64: %gs:0 is the pthread_t of the thread, %gs:8 the address of its errno
   (AddressSanitizer reads %gs:0). Several threads check it while they take turns (sched_yield), together with a
   pthread key and a __thread variable. */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>

static pthread_key_t key;
static __thread long tlv;
static int bad;

static void* gs_word(int i) {
  void* v;

  if (i == 0)
    __asm__ volatile("movq %%gs:0, %0" : "=r"(v));
  else
    __asm__ volatile("movq %%gs:8, %0" : "=r"(v));
  return v;
}

static int check(long id) {
  if (gs_word(0) != (void*)pthread_self())
    return 1;
  if (gs_word(1) != (void*)&errno)
    return 2;
  if (pthread_getspecific(key) != (void*)(id + 100) || tlv != id)
    return 3;
  return 0;
}

static void* work(void* arg) {
  long id = (long)arg;

  pthread_setspecific(key, (void*)(id + 100));
  tlv = id;
  errno = (int)id;
  for (int i = 0; i < 300; i++) {
    int e = check(id);

    if (e || errno != (int)id) {
      printf("thread %ld: check %d failed in round %d\n", id, e ? e : 4, i);
      __atomic_store_n(&bad, 1, __ATOMIC_SEQ_CST);
      break;
    }
    sched_yield();
  }
  return 0;
}

int main(void) {
  pthread_t t[4];

  pthread_key_create(&key, 0);
  if (work((void*)0), bad)
    return 1;
  for (long i = 1; i < 4; i++)
    pthread_create(&t[i], 0, work, (void*)i);
  work((void*)0);
  for (int i = 1; i < 4; i++)
    pthread_join(t[i], 0);
  if (bad)
    return 1;
  printf("ok\n");
  return 0;
}

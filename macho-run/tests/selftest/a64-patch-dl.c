/* macho-run --native replaces instructions in the text of dylibs (a64-patch.c): two dylibs that take turns at the same
   address, while several threads execute the instructions of each for the first time and one runs in the program.
   Arguments: the two dylibs, the number of rounds. */
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define THREADS 4
static uint64_t (*lib_sites)(uint64_t *words);
static uint64_t words[2], arrived, stop, own;
static int failed;

#define CHECK(cond)                                                      \
  do {                                                                   \
    if (!(cond)) {                                                       \
      printf("a64-patch-dl: line %d: %s\n", __LINE__, #cond);            \
      __atomic_store_n(&failed, 1, __ATOMIC_SEQ_CST);                    \
    }                                                                    \
  } while (0)

static void *run_lib(void *arg)
{
  (void) arg;
  __atomic_add_fetch(&arrived, 1, __ATOMIC_SEQ_CST);
  while (__atomic_load_n(&arrived, __ATOMIC_ACQUIRE) < THREADS)
    ;
  CHECK(lib_sites(words) == 0);
  return 0;
}

__attribute__((target("lse"))) static void *run_program(void *arg)
{
  uint64_t n = 0;

  for (; !__atomic_load_n(&stop, __ATOMIC_RELAXED); n++) {
    uint64_t old, one = 1;

    __asm__ volatile("ldaddal %1, %0, [%2]" : "=r"(old) : "r"(one), "r"((uint64_t) &own) : "memory");
    CHECK(old == n);
  }

  return arg;
}

int main(int argc, char **argv)
{
  void *first = 0;
  int same = 0;
  pthread_t t[THREADS], program;

  if (argc != 4)
    return 2;
  pthread_create(&program, 0, run_program, 0);
  for (int i = 0; i < atoi(argv[3]); i++) {
    void *lib = dlopen(argv[1 + i % 2], RTLD_NOW);

    if (!lib) {
      printf("a64-patch-dl: %s\n", dlerror());
      return 1;
    }
    *(void **) &lib_sites = dlsym(lib, "lib_sites");
    if (!i)
      first = *(void **) &lib_sites;
    same += *(void **) &lib_sites == first;

    words[0] = arrived = 0;
    words[1] = 7;
    for (int k = 0; k < THREADS; k++)
      pthread_create(&t[k], 0, run_lib, 0);
    for (int k = 0; k < THREADS; k++)
      pthread_join(t[k], 0);
    CHECK(words[0] == THREADS * 500 * (uint64_t) (1 + i % 2));
    CHECK(dlclose(lib) == 0);
  }

  __atomic_store_n(&stop, 1, __ATOMIC_SEQ_CST);
  pthread_join(program, 0);
  if (!failed)
    printf("%s\n", same > 1 ? "ok" : "limit: each dylib had an address of its own");
  return failed;
}

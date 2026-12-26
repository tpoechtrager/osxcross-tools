/* A program whose dylibs have instructions that --native replaces (patch_check). */
//--- a64-patch-dl.c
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
//--- a64-patch-lib.c
/* The dylib of a64-patch-dl.c, built twice. The instructions of the two add another number and use other registers. */
#include <stdint.h>

uint64_t lib_sites(uint64_t *words);

#if STEP == 1
#define ADD "ldadd x9, x13, [x10]"
#else
#define ADD "ldadd x9, x11, [x10]"
#endif
#define STRING(x) #x
#define NUMBER(x) STRING(x)

/* 500 instructions of LSE, 500 loads of words[1], which has to be 7. Returns the number of other values. */
__asm__(".text\n"
        ".arch_extension lse\n"
        ".arch_extension rcpc\n"
        ".globl _lib_sites\n"
        ".p2align 2\n"
        "_lib_sites:\n"
        "  mov x9, #" NUMBER(STEP) "\n"
        "  mov x10, x0\n"
        "  add x12, x0, #8\n"
        "  mov x0, #0\n"
        "  mov x11, #0\n"
        "  mov x13, #0\n"
        ".rept 500\n"
        "  " ADD "\n"
        "  ldapr x14, [x12]\n"
        "  cmp x14, #7\n"
        "  cinc x0, x0, ne\n"
        ".endr\n"
#if STEP == 1
        "  cmp x11, #0\n"
#else
        "  cmp x13, #0\n"
#endif
        "  cinc x0, x0, ne\n"
        "  ret\n");

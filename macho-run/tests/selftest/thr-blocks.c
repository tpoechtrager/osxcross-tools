/* The reference counts of a block and of a __block variable on the heap, changed by 8 threads that start together:
   the counts must be the same afterwards. ROUNDS (environment) sets the rounds of each thread. A count that reaches
   its maximum stays there. Needs -fblocks. */
#include <Block.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#define NT 8

struct block { /* the ABI of Clang, as is that of a __block variable below */
  void* isa;
  int flags; /* with the reference count */
};

static long rounds = 20000;
static volatile int go;
static int (^shared)(void);

static void* work(void* arg) {
  (void)arg;
  while (!__atomic_load_n(&go, __ATOMIC_ACQUIRE))
    ;
  for (long i = 0; i < rounds; i++)
    Block_release(Block_copy(shared));
  return 0;
}

static void* work_variable(void* arg) {
  int (^make)(void) = arg;
  while (!__atomic_load_n(&go, __ATOMIC_ACQUIRE))
    ;
  for (long i = 0; i < rounds; i++)
    make();
  return 0;
}

static void run(void* (*fn)(void*), void* arg) {
  pthread_t t[NT];

  __atomic_store_n(&go, 0, __ATOMIC_RELEASE);
  for (int i = 0; i < NT; i++)
    if (pthread_create(&t[i], 0, fn, arg))
      exit(2);
  __atomic_store_n(&go, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < NT; i++)
    pthread_join(t[i], 0);
}

int main(void) {
  __block int variable = 42;

  if (getenv("ROUNDS"))
    rounds = atol(getenv("ROUNDS"));
  shared = Block_copy(^{
    return variable;
  });
  /* The flags are followed by the size and the value: after the copy, &VARIABLE is that of the heap. */
  int *block_flags = &((struct block*)shared)->flags, *variable_flags = &variable - 2;
  int block_before = *block_flags, variable_before = *variable_flags;

  run(work, 0);
  printf("block: %s\n", *block_flags == block_before ? "same count" : "wrong count");
  int bad = *block_flags != block_before;

  /* A copy of a block on the stack takes a reference to the variable. */
  run(work_variable, ^{
    int (^copy)(void) = Block_copy(^{
      return variable;
    });
    int v = copy();
    Block_release(copy);
    return v;
  });
  printf("variable: %s, value %d\n", *variable_flags == variable_before ? "same count" : "wrong count", variable);
  bad |= *variable_flags != variable_before || variable != 42;
  Block_release(shared);

  /* The count has 16 bits: with more references than it holds, the block is never freed. It must not be freed while
     references are left. */
  int (^many)(void) = Block_copy(^{
    return variable;
  });
  int *many_flags = &((struct block*)many)->flags;

  for (long i = 0; i < 65536; i++)
    (void)Block_copy(many);
  int full = *many_flags & 0xffff;
  Block_release(many);
  printf("65537 references: %s\n", full == 0xffff && (*many_flags & 0xffff) == 0xffff ? "count stays" : "wrong count");
  bad |= full != 0xffff || (*many_flags & 0xffff) != 0xffff;
  return bad;
}

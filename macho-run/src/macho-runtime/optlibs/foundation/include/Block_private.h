// The layout of a block object, from Clang's block ABI specification.
#ifndef MRUN_BLOCK_PRIVATE_H
#define MRUN_BLOCK_PRIVATE_H
#include <Block.h>
#include <stdbool.h>
#include <stdint.h>

enum {
  BLOCK_NEEDS_FREE = 1 << 24,
  BLOCK_HAS_COPY_DISPOSE = 1 << 25,
  BLOCK_IS_GLOBAL = 1 << 28,
  BLOCK_USE_STRET = 1 << 29,
  BLOCK_HAS_SIGNATURE = 1 << 30,
  BLOCK_HAS_EXTENDED_LAYOUT = 1u << 31,
};

struct Block_descriptor_1 {
  uintptr_t reserved;
  uintptr_t size;
};

struct Block_descriptor_2 {
  void (*copy)(void* dst, const void* src);
  void (*dispose)(const void*);
};

struct Block_descriptor_3 {
  const char* signature;
  const char* layout;
};

struct Block_layout {
  void* isa;
  volatile int32_t flags;
  int32_t reserved;
  void (*invoke)(void*, ...);
  struct Block_descriptor_1* descriptor;
};

extern void* _NSConcreteMallocBlock[32];
typedef void (*BlockInvokeFunction)(void*, ...);
__BEGIN_DECLS
const char* _Block_signature(void*);
bool _Block_tryRetain(const void*);
bool _Block_isDeallocating(const void*);
__END_DECLS
#endif

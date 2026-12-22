// Code written into MAP_JIT memory between the write-protection switches of the JIT API runs, as GCC's heap
// trampolines for nested functions do it. macOS 26 on an Intel Mac prints the same lines (supported=0).
// The functions are declared here because the SDK marks some of them unavailable for iOS.
#include <ptrauth.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#ifndef MAP_JIT
#define MAP_JIT 0x800
#endif

extern void jit_protect(int) __asm__("_pthread_jit_write_protect_np");
extern int jit_supported(void) __asm__("_pthread_jit_write_protect_supported_np");
extern int jit_with_callback(int (*)(void*), void*) __asm__("_pthread_jit_write_with_callback_np");

static int add_one(void* ctx) {
  return *(int*)ctx + 1;
}

int main(void) {
#if defined(__x86_64__) || defined(__i386__)
  static const unsigned char code[] = {0xb8, 0x2a, 0, 0, 0, 0xc3}; // mov $42, %eax; ret
#else
  static const unsigned code[] = {0x52800540, 0xd65f03c0}; // mov w0, #42; ret
#endif
  int v = 41;
  void* p = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
  if (p == MAP_FAILED) return 1;
  printf("supported=%d\n", jit_supported());
  jit_protect(0);
  memcpy(p, code, sizeof code);
  jit_protect(1);
  __builtin___clear_cache((char*)p, (char*)p + sizeof code);
  int r = ((int (*)(void))ptrauth_sign_unauthenticated(p, ptrauth_key_asia, 0))();
  printf("call=%d\n", r);
  int c = jit_with_callback(add_one, &v);
  printf("callback=%d\n", c);
  return r == 42 && c == 42 ? 0 : 2;
}

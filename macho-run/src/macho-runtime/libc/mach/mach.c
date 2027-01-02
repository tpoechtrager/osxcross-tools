/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

#include <mach/vm_types.h>
#include <mrun-ptrauth.h>
#include <stddef.h>
#include <string.h>

/* The Mach virtual memory functions that the trampolines of libgcc use (vm_allocate, vm_deallocate and
   vm_remap), vm_protect and the mach_vm_* variants. The emulator has one address space and no kernel: vm_remap makes
   a copy of the pages. vm_allocate ignores VM_FLAGS_FIXED and returns an address of its own. */
/* vm_address_t and vm_size_t are 32 or 64 bit, as the architecture. mach_port_t is always 32 bit. */
typedef unsigned long u32;
typedef unsigned int port_t;

int __armv7run_vm_allocate(u32* addr, u32 size);
int __armv7run_vm_deallocate(u32 addr, u32 size);
int __armv7run_vm_remap(u32* block);

port_t mach_task_self_ = 1;

port_t mach_task_self(void) {
  return mach_task_self_;
}

/* The host port of mach_host_self: a fixed value, like the task port. */
port_t mach_host_self(void) {
  return 2;
}

int getpagesize(void) {
#if defined(__x86_64__)
  return 4096;
#elif defined(__LP64__) || defined(__ARM64_ARCH_8_32__)
  return 16384;
#else
  return 4096;
#endif
}

int vm_allocate(port_t task, u32* addr, u32 size, int flags) {
  (void)task;
  (void)flags;
  return __armv7run_vm_allocate(addr, size);
}

int vm_deallocate(port_t task, u32 addr, u32 size) {
  (void)task;
  return __armv7run_vm_deallocate(addr, size);
}

int vm_remap(port_t task, u32* target, u32 size, u32 mask, int flags, port_t src_task, u32 src,
             int copy, int* cur, int* max, int inherit) {
  u32 block[6] = {*target, size, src, (u32)flags, 0, 0};
  int r;
  (void)task;
  (void)mask;
  (void)src_task;
  (void)copy;
  (void)inherit;
  r = __armv7run_vm_remap(block);

  if (r == 0) {
    *cur = (int)block[4];
    *max = (int)block[5];
  }

  return r;
}

extern long mrun_mprotect(void*, size_t, int);

/* SET_MAXIMUM is accepted and changes nothing: there is no maximum protection. */
int vm_protect(port_t task, u32 addr, u32 size, int set_maximum, int prot) {
  u32 page = (u32)getpagesize(), a = addr & ~(page - 1);
  long r;
  (void)task;

  if (set_maximum)
    return 0;
  r = mrun_mprotect((void*)a, addr + size - a, prot & 7);
  return r == 0 ? 0 : r == -13 ? 2 : r == -12 ? 1 : 4; /* KERN_PROTECTION_FAILURE, KERN_INVALID_ADDRESS */
}

extern long mrun_msync(void*, size_t, int);

/* msync of the pages of the range (ranlib and libtool call it on their mappings). VM_SYNC_ASYNCHRONOUS (1),
   VM_SYNC_SYNCHRONOUS (2) and VM_SYNC_INVALIDATE (4) become MS_ASYNC (1), MS_SYNC (0x10) and MS_INVALIDATE (2). */
int vm_msync(port_t task, u32 addr, u32 size, int flags) {
  u32 page = (u32)getpagesize(), a = addr & ~(page - 1);
  long r;
  (void)task;

  r = mrun_msync((void*)a, addr + size - a, (flags & 1 ? 1 : 0x10) | (flags & 4 ? 2 : 0));
  return r == 0 ? 0 : r == -12 ? 1 : 4; /* KERN_INVALID_ADDRESS, KERN_INVALID_ARGUMENT */
}

/* The mach_vm_* variants take 64-bit addresses and sizes, also in 32-bit programs, but not below iOS 5.0. */
int mach_vm_allocate(port_t task, mach_vm_address_t* addr, mach_vm_size_t size, int flags) {
  u32 a = (u32)*addr;
  int r;

  if (size != (u32)size)
    return 3; /* KERN_NO_SPACE */
  r = vm_allocate(task, &a, (u32)size, flags);
  if (r == 0)
    *addr = a;
  return r;
}

int mach_vm_deallocate(port_t task, mach_vm_address_t addr, mach_vm_size_t size) {
  return vm_deallocate(task, (u32)addr, (u32)size);
}

int mach_vm_protect(port_t task, mach_vm_address_t addr, mach_vm_size_t size, int set_maximum, int prot) {
  return vm_protect(task, (u32)addr, (u32)size, set_maximum, prot);
}

/* host_page_size is the page size of the target, as getpagesize. */
int host_page_size(port_t host, u32* size) {
  (void)host;
  *size = (u32)getpagesize();
  return 0; /* KERN_SUCCESS */
}

/* Thread lists and control, as LeakSanitizer stops the world with them. The threads are listed by their ports (the
   numbers that mach_thread_self returns). The list is memory of vm_allocate, which the caller gives back with
   vm_deallocate. */
extern unsigned mach_thread_self(void);
extern unsigned mrun_thread_ids(unsigned* out, unsigned max);
extern long mrun_thread_ctl(long op, unsigned thread, void* buffer, long size);

int task_threads(port_t task, port_t** list, unsigned* count) {
  u32 a = 0;
  unsigned n;

  if (task != mach_task_self_)
    return 4; /* KERN_INVALID_ARGUMENT */
  if (vm_allocate(task, &a, (u32)getpagesize(), 1) != 0)
    return 6; /* KERN_RESOURCE_SHORTAGE */
  *list = (port_t*)a;
  n = mrun_thread_ids((unsigned*)a, (unsigned)getpagesize() / sizeof(port_t));
  if (!n) { /* never: the caller is one */
    (*list)[0] = mach_thread_self();
    n = 1;
  }
  *count = n;
  return 0;
}

/* The flavors of thread_get_state and thread_set_state that the loader's register words fit: the general registers.
   The loader's words are 64 bit on x86_64, arm64 and arm64_32 and 32 bit on i386 and 32-bit ARM, in the order of
   Darwin's x86_thread_state64_t, arm_thread_state64_t, x86_thread_state32_t and arm_thread_state_t. */
#if defined(__x86_64__)
#define NWORDS 21
#define STATE_WORDS 42 /* unsigned ints of x86_thread_state64_t */
#elif defined(__aarch64__)
#define NWORDS 34
#define STATE_WORDS 68 /* x0 to x28, fp, lr, sp, pc, cpsr and a pad: ARM_THREAD_STATE64_COUNT */
#elif defined(__arm__)
#define NWORDS 17
#define STATE_WORDS 17 /* ARM_THREAD_STATE_COUNT */
#elif defined(__i386__)
#define NWORDS 16
#define STATE_WORDS 16 /* x86_THREAD_STATE32_COUNT */
#endif

#if defined(__x86_64__) || defined(__aarch64__)
typedef unsigned long long word_t;
#else
typedef unsigned int word_t;
#endif

#if defined(__x86_64__)
#define FLAVOR 4 /* x86_THREAD_STATE64 */
#elif defined(__aarch64__)
#define FLAVOR 6 /* ARM_THREAD_STATE64 */
#else
#define FLAVOR 1 /* ARM_THREAD_STATE, x86_THREAD_STATE32 */
#endif

/* Whether FLAVOR is known, the offset of its data and the size of the whole state in unsigned ints. x86_THREAD_STATE (7)
   has a header of flavor and count, and its size is that of the 64-bit state in 32-bit programs too. */
static int state_layout(int flavor, unsigned* header, unsigned* size) {
  *header = 0;
  *size = STATE_WORDS;
#if defined(__x86_64__) || defined(__i386__)
  if (flavor == 7) {
    *header = 2;
    *size = 44;
    return 1;
  }
#endif
  return flavor == FLAVOR;
}

int thread_suspend(port_t thread) {
  return (int)mrun_thread_ctl(0, thread, 0, 0);
}

int thread_resume(port_t thread) {
  return (int)mrun_thread_ctl(1, thread, 0, 0);
}

int thread_get_state(port_t thread, int flavor, unsigned* state, unsigned* count) {
  word_t words[NWORDS];
  unsigned header, size;
  long n;

  if (!state_layout(flavor, &header, &size) || *count < size)
    return 4; /* KERN_INVALID_ARGUMENT */
  n = mrun_thread_ctl(2, thread, words, NWORDS);
  if (n < 0)
    return (int)-n;
  if (n != NWORDS)
    return 5; /* KERN_FAILURE */
  for (unsigned i = 0; i < size; i++)
    state[i] = 0;
  if (header) {
    state[0] = FLAVOR;
    state[1] = STATE_WORDS;
  }
#if defined(__aarch64__) /* cpsr is 32 bit, after pc */
  memcpy(state, words, 33 * sizeof *words);
  state[66] = (unsigned)words[33];
#ifdef __arm64e__
  state[67] = 1; /* __DARWIN_ARM_THREAD_STATE64_FLAGS_NO_PTRAUTH: fp, lr, sp and pc are not signed */
#endif
#else
  memcpy(state + header, words, sizeof words);
#endif
  *count = size;
  return 0;
}

int thread_set_state(port_t thread, int flavor, const unsigned* state, unsigned count) {
  word_t words[NWORDS];
  unsigned header, size;

  if (!state_layout(flavor, &header, &size) || count < size)
    return 4;
#if defined(__aarch64__)
  memcpy(words, state, 33 * sizeof *words);
#ifdef __arm64e__
  words[32] = MRUN_FUNCTION_ADDRESS(words[32]);
#endif
  words[33] = state[66];
#else
  memcpy(words, state + header, sizeof words);
#endif
  return (int)mrun_thread_ctl(3, thread, words, NWORDS);
}

/* The guard exceptions of the task (task_info.h: TASK_EXC_GUARD_*): kept, not acted on. As measured on macOS 26, the
   value starts at 0, and another task fails as a message to a dead port does. */
static unsigned exc_guard;

int task_get_exc_guard_behavior(port_t task, unsigned* behavior) {
  if (task != mach_task_self_)
    return 0x10000003; /* MACH_SEND_INVALID_DEST */
  *behavior = exc_guard;
  return 0;
}

int task_set_exc_guard_behavior(port_t task, unsigned behavior) {
  if (task != mach_task_self_)
    return 0x10000003;
  exc_guard = behavior;
  return 0;
}

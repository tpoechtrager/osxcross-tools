#include <stddef.h>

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

extern long emu_mprotect(void*, size_t, int);

/* SET_MAXIMUM is accepted and changes nothing: there is no maximum protection. */
int vm_protect(port_t task, u32 addr, u32 size, int set_maximum, int prot) {
  u32 page = (u32)getpagesize(), a = addr & ~(page - 1);
  long r;
  (void)task;

  if (set_maximum)
    return 0;
  r = emu_mprotect((void*)a, addr + size - a, prot & 7);
  return r == 0 ? 0 : r == -13 ? 2 : r == -12 ? 1 : 4; /* KERN_PROTECTION_FAILURE, KERN_INVALID_ADDRESS */
}

extern long emu_msync(void*, size_t, int);

/* msync of the pages of the range (ranlib and libtool call it on their mappings). VM_SYNC_ASYNCHRONOUS (1),
   VM_SYNC_SYNCHRONOUS (2) and VM_SYNC_INVALIDATE (4) become MS_ASYNC (1), MS_SYNC (0x10) and MS_INVALIDATE (2). */
int vm_msync(port_t task, u32 addr, u32 size, int flags) {
  u32 page = (u32)getpagesize(), a = addr & ~(page - 1);
  long r;
  (void)task;

  r = emu_msync((void*)a, addr + size - a, (flags & 1 ? 1 : 0x10) | (flags & 4 ? 2 : 0));
  return r == 0 ? 0 : r == -12 ? 1 : 4; /* KERN_INVALID_ADDRESS, KERN_INVALID_ARGUMENT */
}

/* The mach_vm_* variants take 64-bit addresses and sizes, also in 32-bit programs. */
typedef unsigned long long u64;

int mach_vm_allocate(port_t task, u64* addr, u64 size, int flags) {
  u32 a = (u32)*addr;
  int r;

  if (size != (u32)size)
    return 3; /* KERN_NO_SPACE */
  r = vm_allocate(task, &a, (u32)size, flags);
  if (r == 0)
    *addr = a;
  return r;
}

int mach_vm_deallocate(port_t task, u64 addr, u64 size) {
  return vm_deallocate(task, (u32)addr, (u32)size);
}

int mach_vm_protect(port_t task, u64 addr, u64 size, int set_maximum, int prot) {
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
   vm_deallocate. A thread can be suspended and its registers read and written when the loader schedules the threads
   (Unicorn, --native --green-threads); with real threads of the host they fail with KERN_FAILURE. */
extern unsigned mach_thread_self(void);
extern unsigned emu_thread_ids(unsigned* out, unsigned max);
extern long emu_thread_ctl(long op, unsigned thread, void* buffer, long size);

int task_threads(port_t task, port_t** list, unsigned* count) {
  u32 a = 0;
  unsigned n;

  if (task != mach_task_self_)
    return 4; /* KERN_INVALID_ARGUMENT */
  if (vm_allocate(task, &a, (u32)getpagesize(), 1) != 0)
    return 6; /* KERN_RESOURCE_SHORTAGE */
  *list = (port_t*)a;
  n = emu_thread_ids((unsigned*)a, (unsigned)getpagesize() / sizeof(port_t));
  if (!n) { /* never: the caller is one */
    (*list)[0] = mach_thread_self();
    n = 1;
  }
  *count = n;
  return 0;
}

/* The flavors of thread_get_state and thread_set_state that the loader's register words fit: the general registers.
   The loader's words are 64 bit on x86_64 and arm64 and 32 bit on 32-bit ARM, in the order of Darwin's
   x86_thread_state64_t, arm_thread_state64_t and arm_thread_state_t. */
#if defined(__x86_64__)
#define NWORDS 21
#define STATE_WORDS 42 /* unsigned ints of x86_thread_state64_t */
#elif defined(__aarch64__) && defined(__LP64__)
#define NWORDS 34
#define STATE_WORDS 68 /* x0 to x28, fp, lr, sp, pc, cpsr and a pad: ARM_THREAD_STATE64_COUNT */
#elif defined(__arm__)
#define NWORDS 17
#define STATE_WORDS 17 /* ARM_THREAD_STATE_COUNT */
#endif

/* The flavor that the state has and the offset of its data in unsigned ints: x86_THREAD_STATE (7) is the same with a
   header of flavor and count. */
static int state_layout(int flavor, int* header) {
#if defined(__x86_64__)
  *header = flavor == 7 ? 2 : 0;
  return flavor == 4 || flavor == 7;
#elif defined(__aarch64__) && defined(__LP64__)
  *header = 0;
  return flavor == 6;
#elif defined(__arm__)
  *header = 0;
  return flavor == 1;
#else
  (void)flavor;
  *header = 0;
  return 0;
#endif
}

int thread_suspend(port_t thread) {
  return (int)emu_thread_ctl(0, thread, 0, 0);
}

int thread_resume(port_t thread) {
  return (int)emu_thread_ctl(1, thread, 0, 0);
}

int thread_get_state(port_t thread, int flavor, unsigned* state, unsigned* count) {
#ifdef NWORDS
  unsigned long words[NWORDS];
  int header;
  long n;

  if (!state_layout(flavor, &header) || *count < (unsigned)(header + STATE_WORDS))
    return 4; /* KERN_INVALID_ARGUMENT */
  n = emu_thread_ctl(2, thread, words, NWORDS);
  if (n <= 5) /* the error of the loader (KERN_INVALID_ARGUMENT, KERN_FAILURE), else the number of words */
    return n > 0 ? (int)n : 5;
  if (n > NWORDS)
    return 4;
  for (unsigned i = 0; i < (unsigned)(header + STATE_WORDS); i++)
    state[i] = 0;
  if (header) {
    state[0] = 4; /* x86_THREAD_STATE64 */
    state[1] = STATE_WORDS;
  }
  for (long i = 0; i < n; i++) {
#if defined(__arm__)
    state[header + i] = (unsigned)words[i];
#elif defined(__aarch64__)
    if (i == 33) { /* cpsr is 32 bit, after pc */
      state[header + 66] = (unsigned)words[i];
      continue;
    }
    ((unsigned long*)(state + header))[i] = words[i];
#else
    ((unsigned long*)(state + header))[i] = words[i];
#endif
  }
  *count = (unsigned)(header + STATE_WORDS);
  return 0;
#else
  (void)thread;
  (void)flavor;
  (void)state;
  (void)count;
  return 4;
#endif
}

int thread_set_state(port_t thread, int flavor, const unsigned* state, unsigned count) {
#ifdef NWORDS
  unsigned long words[NWORDS];
  int header;

  if (!state_layout(flavor, &header) || count < (unsigned)(header + STATE_WORDS))
    return 4;
  for (long i = 0; i < NWORDS; i++) {
#if defined(__arm__)
    words[i] = state[header + i];
#elif defined(__aarch64__)
    words[i] = i == 33 ? state[header + 66] : ((const unsigned long*)(state + header))[i];
#else
    words[i] = ((const unsigned long*)(state + header))[i];
#endif
  }
  return (int)emu_thread_ctl(3, thread, words, NWORDS);
#else
  (void)thread;
  (void)flavor;
  (void)state;
  (void)count;
  return 4;
#endif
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

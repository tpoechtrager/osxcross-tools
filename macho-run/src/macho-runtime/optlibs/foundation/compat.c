// Functions that the Darling sources import and that neither the runtime nor the built sources have. Compiled
// into CoreFoundation, as Objective-C.
#include <Block_private.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CFDistributedNotificationInternal.h>
#include <CFStringLocalizedFormat.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <xpc/xpc.h>
#include <objc/objc-internal.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

void __CFInitialize(void);

// Darling runs __CFInitialize with ld's -init, which the loader does not have.
__attribute__((constructor)) static void emu_cf_initialize(void) {
  __CFInitialize();
}

// --- Message forwarding -----------------------------------------------------------------------------------------------
// Darling forwards in NSForwarding.m, which is under the GPL. NSInvocation.m installs these as forward handlers: a
// message that no method answers gets -doesNotRecognizeSelector:, which raises. There is no -forwardInvocation:.
static void unrecognized(id self, SEL _cmd) {
  SEL does_not = sel_registerName("doesNotRecognizeSelector:");
  if (class_respondsToSelector(object_getClass(self), does_not))
    ((void (*)(id, SEL, SEL))objc_msgSend)(self, does_not, _cmd);
  fprintf(stderr, "objc: -[%s %s]: unrecognized selector sent to instance %p\n", object_getClassName(self),
          sel_getName(_cmd), (void*)self);
  abort();
}

void _CF_forwarding_prep_0(id self, SEL _cmd) {
  unrecognized(self, _cmd);
}

// For a result in memory (x86_64), whose address is the first argument.
void _CF_forwarding_prep_1(void* result, id self, SEL _cmd) {
  unrecognized(self, _cmd);
}

// Forwarding of a block's invocation.
void _CF_forwarding_prep_b(void) {
  abort();
}

// --- What the left out files define -----------------------------------------------------------------------------------
// CFDistributedNotification.c: there is no notification server.
CF_PRIVATE void _CFDistributedAddObserver(const void* observer, CFNotificationCallback callBack, CFStringRef name,
                                          CFStringRef object, CFNotificationSuspensionBehavior behavior) {
}

CF_PRIVATE Boolean _CFDistributedIsSuspended(void) {
  return false;
}

CF_PRIVATE void _CFDistributedPost(CFStringRef name, CFStringRef object, CFDictionaryRef userInfo, Boolean immediately) {
}

CF_PRIVATE void _CFDistributedRemoveObserver(const void* observer, CFStringRef name, CFStringRef object) {
}

CF_PRIVATE void _CFDistributedSetSuspended(Boolean suspended) {
}

// CFStringLocalizedFormat.m: the plural rules of .stringsdict files are not applied.
CF_PRIVATE CFStringRef __CFStringCreateLocalizedFormat(CFStringRef format, CFDictionaryRef configuration) {
  return (CFStringRef)CFRetain(format);
}

CF_PRIVATE CFDictionaryRef __CFStringGetLocalizedFormatConfiguration(CFStringRef string) {
  return NULL;
}

// --- Thread specific data ---------------------------------------------------------------------------------------------
// Darwin reserves fixed keys for CoreFoundation; here each one is an ordinary key. It is created by the first
// pthread_key_init_np or set, with the destructor known then; a get before that returns NULL, as CoreFoundation
// installs its destructor only after it has found no value.
static pthread_key_t direct_keys[64];
static char direct_made[64];
static pthread_mutex_t direct_lock = PTHREAD_MUTEX_INITIALIZER;

static int direct_create(unsigned long slot, void (*destructor)(void*)) {
  pthread_mutex_lock(&direct_lock);
  int error = 0;
  if (!direct_made[slot]) {
    error = pthread_key_create(&direct_keys[slot], destructor);
    if (!error)
      __atomic_store_n(&direct_made[slot], 1, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&direct_lock);
  return error;
}

int pthread_key_init_np(int slot, void (*destructor)(void*)) {
  return direct_create(slot & 63, destructor);
}

void* _pthread_getspecific_direct(unsigned long slot) {
  slot &= 63;
  return __atomic_load_n(&direct_made[slot], __ATOMIC_ACQUIRE) ? pthread_getspecific(direct_keys[slot]) : NULL;
}

int _pthread_setspecific_direct(unsigned long slot, void* value) {
  slot &= 63;
  int error = direct_create(slot, NULL);
  return error ? error : pthread_setspecific(direct_keys[slot], value);
}

// --- Run loop ---------------------------------------------------------------------------------------------------------
// The Mach ports and timers are those of corefoundation/emu-cf.c. Darling's CFRunLoop.c passes the time of a timer
// as a struct UnsignedWide, which has the layout of a uint64_t.
mach_port_name_t emu_cf_mk_timer_create(void);
kern_return_t emu_cf_mk_timer_destroy(mach_port_name_t name);
kern_return_t emu_cf_mk_timer_arm(mach_port_name_t name, uint64_t expire_time);
kern_return_t emu_cf_mk_timer_cancel(mach_port_name_t name, void* result_time);
void emu_cf_dispatch_source_set_timer(dispatch_source_t source, dispatch_time_t start, uint64_t interval,
                                      uint64_t leeway);

mach_port_name_t mk_timer_create(void) {
  return emu_cf_mk_timer_create();
}

kern_return_t mk_timer_destroy(mach_port_name_t name) {
  return emu_cf_mk_timer_destroy(name);
}

kern_return_t mk_timer_arm(mach_port_name_t name, uint64_t expire_time) {
  return emu_cf_mk_timer_arm(name, expire_time);
}

kern_return_t mk_timer_cancel(mach_port_name_t name, void* result_time) {
  return emu_cf_mk_timer_cancel(name, result_time);
}

void _dispatch_source_set_runloop_timer_4CF(dispatch_source_t source, dispatch_time_t start, uint64_t interval,
                                            uint64_t leeway) {
  emu_cf_dispatch_source_set_timer(source, start, interval, leeway);
}

// The private root queues for run loop timers of other threads.
dispatch_queue_t _dispatch_runloop_root_queue_create_4CF(const char* label, unsigned long flags) {
  return dispatch_queue_create(label, NULL);
}

mach_port_t _dispatch_runloop_root_queue_get_port_4CF(dispatch_queue_t queue) {
  return MACH_PORT_NULL;
}

Boolean _dispatch_runloop_root_queue_perform_4CF(dispatch_queue_t queue) {
  return false;
}

// CFMachPort makes dispatch sources of these types, which the runtime's libdispatch does not have.
const long emu_source_type_mach_recv __asm__("__dispatch_source_type_mach_recv");
const long emu_source_type_mach_send __asm__("__dispatch_source_type_mach_send");

kern_return_t mach_port_space_info(task_read_t task, ipc_info_space_t* info, ipc_info_name_array_t* table,
                                   mach_msg_type_number_t* table_count, ipc_info_tree_name_array_t* tree,
                                   mach_msg_type_number_t* tree_count) {
  return KERN_FAILURE;
}

kern_return_t mach_vm_map(vm_map_t target, mach_vm_address_t* address, mach_vm_size_t size, mach_vm_offset_t mask,
                          int flags, mem_entry_name_port_t object, memory_object_offset_t offset, boolean_t copy,
                          vm_prot_t cur, vm_prot_t max, vm_inherit_t inheritance) {
  return KERN_FAILURE;
}

// --- Blocks -----------------------------------------------------------------------------------------------------------
void* _NSConcreteAutoBlock[32];
void* _NSConcreteFinalizingBlock[32];
void* _NSConcreteWeakBlockVariable[32];

// The reference count of a block on the heap is in the low 16 bits of its flags (blocks/blocks-rt.c).
#define BLOCK_COUNT_MASK 0xffff

bool _Block_isDeallocating(const void* block) {
  int32_t flags = __atomic_load_n(&((const struct Block_layout*)block)->flags, __ATOMIC_ACQUIRE);
  return (flags & BLOCK_NEEDS_FREE) && !(flags & BLOCK_COUNT_MASK);
}

// Retains the block itself: a global one needs nothing, one on the stack cannot be retained.
bool _Block_tryRetain(const void* block) {
  struct Block_layout* b = (struct Block_layout*)block;
  int32_t flags = __atomic_load_n(&b->flags, __ATOMIC_ACQUIRE);
  for (;;) {
    if (flags & BLOCK_IS_GLOBAL)
      return true;
    if (!(flags & BLOCK_NEEDS_FREE) || !(flags & BLOCK_COUNT_MASK) || (flags & BLOCK_COUNT_MASK) == BLOCK_COUNT_MASK)
      return false;
    if (__atomic_compare_exchange_n(&b->flags, &flags, flags + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
      return true;
  }
}

// --- launchd and XPC: neither is there --------------------------------------------------------------------------------
size_t _vproc_transaction_count(void) {
  return 0;
}

void _vproc_transactions_enable(void) {
}

void _vproc_transaction_begin(void) {
}

void _vproc_transaction_end(void) {
}

int _vproc_transaction_try_exit(int status) {
  return 0;
}

// Foundation imports the two exported ones. Apple's headers give them default visibility, the open SDK's do not.
__attribute__((visibility("default"))) xpc_object_t xpc_array_create(xpc_object_t const* objects, size_t count) {
  return NULL;
}

void xpc_array_set_string(xpc_object_t array, size_t index, const char* string) {
}

__attribute__((visibility("default"))) void xpc_dictionary_set_value(xpc_object_t dictionary, const char* key, xpc_object_t value) {
}

// --- Directory search paths -------------------------------------------------------------------------------------------
unsigned int sysdir_start_search_path_enumeration(unsigned dir, unsigned domain_mask);
unsigned int sysdir_get_next_search_path_enumeration(unsigned int state, char* path);

__attribute__((visibility("default"))) unsigned int NSStartSearchPathEnumeration(unsigned dir, unsigned domain_mask) {
  return sysdir_start_search_path_enumeration(dir, domain_mask);
}

__attribute__((visibility("default"))) unsigned int NSGetNextSearchPathEnumeration(unsigned int state, char* path) {
  return sysdir_get_next_search_path_enumeration(state, path);
}

/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Parts of CoreFoundation that swift-corelibs-foundation does not have for Darwin, and the functions of libSystem that
// CoreFoundation calls and the runtime lacks. Everything here is private to CoreFoundation.dylib (-fvisibility=hidden),
// so the definitions take precedence over libSystem only inside CoreFoundation.
#include "CFBase.h"
#include <dlfcn.h>
#include <errno.h>
#include <mach-o/dyld.h>
#include <mach-o/fat.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <xlocale.h>
#include <unistd.h>
#include <Block.h>
#include <dispatch/dispatch.h>
#include <libkern/OSAtomic.h>
#include <os/log.h>
#include "CFRuntime.h"

#define EXPORT __attribute__((visibility("default")))

// --- Run loop (mrun-cf-mach.h) -----------------------------------------------------------------------------------
// The messages of the runtime carry no vouchers.
voucher_mach_msg_state_t mrun_cf_voucher_mach_msg_adopt(mach_msg_header_t* msg) {
  (void)msg;
  return VOUCHER_MACH_MSG_STATE_UNCHANGED;
}

void mrun_cf_voucher_mach_msg_revert(voucher_mach_msg_state_t state) {
  (void)state;
}

// --- CFMachPort ------------------------------------------------------------------------------------------------------
// CFMachPort.c is not part of swift-corelibs-foundation. The runtime table names its class; there are no instances.
#ifndef MRUN_CF_DARLING
static CFStringRef mrun_machport_copy_description(CFTypeRef cf) {
  (void)cf;
  return NULL;
}

const CFRuntimeClass __CFMachPortClass = {
    0, "CFMachPort", NULL, NULL, NULL, NULL, NULL, NULL, mrun_machport_copy_description,
};
#endif

EXPORT void __CFMachMessageCheckForAndDestroyUnsentMessage(kern_return_t kr, mach_msg_header_t* msg) {
  if (kr == MACH_SEND_TIMED_OUT)
    mach_msg_destroy(msg);
}

// --- Functions of the Swift build that CoreFoundation for Darwin uses -------------------------------------------
#ifndef MRUN_CF_DARLING
Boolean _CFGetCurrentDirectory(char* path, int maxlen) {
  return getcwd(path, maxlen) != NULL;
}
#endif

EXPORT int _CFThreadSetName(pthread_t thread, const char* name) {
  if (pthread_equal(pthread_self(), thread))
    return pthread_setname_np(name);
  return EINVAL;
}

// --- libSystem functions that the runtime lacks -------------------------------------------------------------------
// ASL: CFLog writes to stderr as well, which is what a program sees here.
void* asl_open(const char* ident, const char* facility, uint32_t opts) {
  (void)ident;
  (void)facility;
  (void)opts;
  return NULL;
}
void* asl_new(uint32_t type) {
  (void)type;
  return NULL;
}
int asl_set(void* msg, const char* key, const char* value) {
  (void)msg;
  (void)key;
  (void)value;
  return 0;
}
int asl_send(void* client, void* msg) {
  (void)client;
  (void)msg;
  return 0;
}
void asl_free(void* msg) {
  (void)msg;
}
void asl_close(void* client) {
  (void)client;
}

bool dlopen_preflight(const char* path) {
  struct stat st;
  return stat(path, &st) == 0;
}

const char* dyld_image_path_containing_address(const void* addr) {
  Dl_info info;
  return dladdr(addr, &info) ? info.dli_fname : NULL;
}

int fprintf_l(FILE* f, locale_t loc, const char* fmt, ...) {
  (void)loc;
  va_list ap;
  va_start(ap, fmt);
  int r = vfprintf(f, fmt, ap);
  va_end(ap);
  return r;
}

long strtol_l(const char* s, char** end, int base, locale_t loc) {
  (void)loc;
  return strtol(s, end, base);
}

long long strtoll_l(const char* s, char** end, int base, locale_t loc) {
  (void)loc;
  return strtoll(s, end, base);
}

unsigned long strtoul_l(const char* s, char** end, int base, locale_t loc) {
  (void)loc;
  return strtoul(s, end, base);
}

// No user database: CoreFoundation then takes the home directory from HOME.
struct passwd* getpwnam(const char* name) {
  (void)name;
  return NULL;
}

struct passwd* getpwuid(uid_t uid) {
  (void)uid;
  return NULL;
}

int issetugid(void) {
  return 0;
}

#ifdef __LP64__
typedef struct mach_header_64 mrun_mh;
typedef struct segment_command_64 mrun_seg;
typedef struct section_64 mrun_sect;
#define MRUN_LC_SEG LC_SEGMENT_64
#else
typedef struct mach_header mrun_mh;
typedef struct segment_command mrun_seg;
typedef struct section mrun_sect;
#define MRUN_LC_SEG LC_SEGMENT
#endif

static const mrun_seg* find_seg(const mrun_mh* mh, const char* segname) {
  const struct load_command* lc = (const struct load_command*)(mh + 1);
  for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const struct load_command*)((const char*)lc + lc->cmdsize))
    if (lc->cmd == MRUN_LC_SEG && !strncmp(((const mrun_seg*)lc)->segname, segname, 16))
      return (const mrun_seg*)lc;
  return NULL;
}

#ifdef __LP64__
const struct section_64* getsectbynamefromheader_64(const struct mach_header_64* mh, const char* segname,
                                                    const char* sectname) {
#else
const struct section* getsectbynamefromheader(const struct mach_header* mh, const char* segname, const char* sectname) {
#endif
  const mrun_seg* seg = find_seg(mh, segname);
  if (!seg)
    return NULL;
  const mrun_sect* s = (const mrun_sect*)(seg + 1);
  for (uint32_t i = 0; i < seg->nsects; i++)
    if (!strncmp(s[i].sectname, sectname, 16))
      return &s[i];
  return NULL;
}

const mrun_seg* getsegbyname(const char* segname) {
  return find_seg((const mrun_mh*)_dyld_get_image_header(0), segname);
}

const struct mach_header* _NSGetMachExecuteHeader(void) {
  return _dyld_get_image_header(0);
}

// The runtime keeps no argc and argv for libraries; CoreFoundation then has no arguments of the process.
static int mrun_argc;
static char* mrun_argv[1];
static char** mrun_argvp = mrun_argv;

int* _NSGetArgc(void) {
  return &mrun_argc;
}

char*** _NSGetArgv(void) {
  return &mrun_argvp;
}

const struct fat_arch* NXFindBestFatArch(cpu_type_t type, cpu_subtype_t subtype, const struct fat_arch* archs,
                                         uint32_t n) {
  (void)subtype;
  for (uint32_t i = 0; i < n; i++)
    if ((cpu_type_t)OSSwapBigToHostInt32((uint32_t)archs[i].cputype) == type)
      return &archs[i];
  return NULL;
}

kern_return_t mach_vm_region(vm_map_read_t task, mach_vm_address_t* address, mach_vm_size_t* size,
                             vm_region_flavor_t flavor, vm_region_info_t info, mach_msg_type_number_t* count,
                             mach_port_t* object_name) {
  (void)task;
  (void)address;
  (void)size;
  (void)flavor;
  (void)info;
  (void)count;
  (void)object_name;
  return KERN_INVALID_ADDRESS;
}

kern_return_t vm_purgable_control(vm_map_t task, vm_address_t address, vm_purgable_t control, int* state) {
  (void)task;
  (void)address;
  (void)control;
  (void)state;
  return KERN_INVALID_ARGUMENT;
}

int32_t OSAtomicAdd32(int32_t v, volatile int32_t* p) {
  return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST);
}
int64_t OSAtomicAdd64(int64_t v, volatile int64_t* p) {
  return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST);
}
int32_t OSAtomicIncrement32(volatile int32_t* p) {
  return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST);
}
int32_t OSAtomicDecrement32(volatile int32_t* p) {
  return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST);
}
bool OSAtomicCompareAndSwap32Barrier(int32_t old, int32_t new_, volatile int32_t* p) {
  return __atomic_compare_exchange_n(p, &old, new_, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
bool OSAtomicCompareAndSwapPtrBarrier(void* old, void* new_, void* volatile* p) {
  return __atomic_compare_exchange_n(p, &old, new_, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
void OSMemoryBarrier(void) {
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
}
void OSSpinLockLock(volatile OSSpinLock* l) {
  while (__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE))
    sched_yield();
}
void OSSpinLockUnlock(volatile OSSpinLock* l) {
  __atomic_store_n(l, 0, __ATOMIC_RELEASE);
}

// os_log: no log store. CFLog prints to stderr itself when os_log is not enabled.
struct os_log_s {
  int unused;
};
struct os_log_s _os_log_default;

bool os_log_type_enabled(os_log_t log, os_log_type_t type) {
  (void)log;
  (void)type;
  return false;
}

void _os_log_impl(void* dso, os_log_t log, os_log_type_t type, const char* format, uint8_t* buf, uint32_t size) {
  (void)dso;
  (void)log;
  (void)type;
  (void)format;
  (void)buf;
  (void)size;
}

void _os_log_debug_impl(void* dso, os_log_t log, os_log_type_t type, const char* format, uint8_t* buf, uint32_t size) {
  _os_log_impl(dso, log, type, format, buf, size);
}

void _os_log_error_impl(void* dso, os_log_t log, os_log_type_t type, const char* format, uint8_t* buf, uint32_t size) {
  _os_log_impl(dso, log, type, format, buf, size);
}

void _os_log_fault_impl(void* dso, os_log_t log, os_log_type_t type, const char* format, uint8_t* buf, uint32_t size) {
  _os_log_impl(dso, log, type, format, buf, size);
}

void os_release(void* object) {
  (void)object;
}

int pthread_attr_set_qos_class_np(pthread_attr_t* attr, qos_class_t qos, int prio) {
  (void)attr;
  (void)qos;
  (void)prio;
  return 0;
}

qos_class_t qos_class_main(void) {
  return QOS_CLASS_USER_INTERACTIVE;
}

int pthread_getugid_np(uid_t* uid, gid_t* gid) {
  (void)uid;
  (void)gid;
  return ESRCH;
}

// CoreFoundation asks first in its initializer, which runs in the main thread.
static pthread_t mrun_main_thread;

pthread_t pthread_main_thread_np(void) {
  if (!mrun_main_thread && pthread_main_np())
    mrun_main_thread = pthread_self();
  return mrun_main_thread;
}

typedef unsigned int sysdir_search_path_enumeration_state;
sysdir_search_path_enumeration_state sysdir_start_search_path_enumeration(unsigned dir, unsigned domain_mask) {
  (void)dir;
  (void)domain_mask;
  return 0;
}

sysdir_search_path_enumeration_state sysdir_get_next_search_path_enumeration(sysdir_search_path_enumeration_state s,
                                                                              char* path) {
  (void)s;
  if (path)
    *path = 0;
  return 0;
}

// The two ICU functions that CoreFoundation needs to work: the others fail (icu-stubs.c).
#include <_foundation_unicode/ustring.h>
int32_t u_strlen(const UChar* s) {
  int32_t n = 0;
  while (s[n])
    n++;
  return n;
}

void u_charsToUChars(const char* cs, UChar* us, int32_t length) {
  for (int32_t i = 0; i < length; i++)
    us[i] = (unsigned char)cs[i];
}

// The structures of Apple's modern Objective-C runtime as the compiler emits them (objc4's objc-runtime-new.h),
// and the types of the runtime's interface. The runtime is C and does not use the SDK's objc headers, whose
// struct objc_class hides the fields.
#ifndef MRUN_OBJC_PRIVATE_H
#define MRUN_OBJC_PRIVATE_H
#include "../include/mrun-ptrauth.h"
#include <stddef.h>
#include <stdint.h>

typedef struct objc_class* Class;
typedef struct objc_object* id;
typedef struct objc_selector* SEL;
typedef void (*IMP)(void);
typedef struct objc_object Protocol;
typedef struct objc_method* Method;
#if defined(__arm64__) || defined(__aarch64__) || defined(__ARM_ARCH_7K__)
typedef _Bool BOOL;
#else
typedef signed char BOOL;
#endif
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((id)0)
#define Nil ((Class)0)

struct objc_object {
  Class MRUN_ISA isa;
};

// cache: the empty cache of the compiler (_objc_empty_cache, 0), later the class's struct class_info.
// bits: the class_ro_t; the low bits carry flags of Swift classes.
struct objc_class {
  Class MRUN_ISA isa;
  Class MRUN_SUPERCLASS superclass;
  void* cache[2];
  MRUN_CLASS_BITS bits;
};

#ifdef __LP64__
#define FAST_DATA_MASK ((uintptr_t)0x00007ffffffffff8ull)
#else
#define FAST_DATA_MASK ((uintptr_t)0xfffffffcu)
#endif

enum {
  RO_META = 1 << 0,
  RO_ROOT = 1 << 1,
  RO_HAS_CXX_STRUCTORS = 1 << 2,
};

struct class_ro {
  uint32_t flags;
  uint32_t instance_start;
  uint32_t instance_size;
#ifdef __LP64__
  uint32_t reserved;
#endif
  const uint8_t* ivar_layout;
  const char* name;
  const struct method_list* MRUN_METHOD_LIST base_methods;
  struct protocol_list* base_protocols;
  const struct ivar_list* ivars;
  const uint8_t* weak_ivar_layout;
  const void* base_properties;
};

// entsize_and_flags: the size of an entry in the low 16 bits (without the two lowest), flags in the high 16.
// A small (relative) method list has three int32_t offsets per method, each relative to its own field: the
// selector reference, the type string, the implementation.
#define METHOD_LIST_FLAG_MASK 0xffff0003u
#define METHOD_LIST_SMALL 0x80000000u

struct method_list {
  uint32_t entsize_and_flags;
  uint32_t count;
};

struct objc_method {
  SEL name;
  const char* types;
  IMP MRUN_METHOD_IMP imp;
};

struct ivar_list {
  uint32_t entsize_and_flags;
  uint32_t count;
};

// offset points to the OBJC_IVAR_$ variable; only its low 32 bits are used (it is 64 bits wide on x86_64).
struct ivar {
  int32_t* offset;
  const char* name;
  const char* type;
  uint32_t alignment_raw;
  uint32_t size;
};

struct protocol_list {
  uintptr_t count;
  Protocol* list[];
};

struct protocol {
  Class isa;
  const char* mangled_name;
  struct protocol_list* protocols;
  const struct method_list* instance_methods;
  const struct method_list* class_methods;
  const struct method_list* optional_instance_methods;
  const struct method_list* optional_class_methods;
  const void* instance_properties;
  uint32_t size;
  uint32_t flags;
  const char** extended_method_types; // there if size covers it
};

struct category {
  const char* name;
  Class cls;
  const struct method_list* MRUN_METHOD_LIST instance_methods;
  const struct method_list* MRUN_METHOD_LIST class_methods;
  struct protocol_list* protocols;
  const void* instance_properties;
  const void* class_properties;
};

extern void objc_msgSend(void);
void _objc_fatal(const char* fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
Class object_getClass(id obj);
const char* class_getName(Class cls);
BOOL class_isMetaClass(Class cls);
SEL sel_registerName(const char* name);
id objc_retain(id obj);
void objc_release(id obj);
id objc_autorelease(id obj);
#endif

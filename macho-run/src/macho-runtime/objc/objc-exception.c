/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Objective-C exceptions of the modern runtime: an @throw is a C++ exception of libc++abi whose type_info is a
// struct objc_typeinfo (objc4's objc-exception.mm). Clang emits an OBJC_EHTYPE_$_<class> for each @catch class,
// with the vtable objc_ehtype_vtable+2; libc++abi's personality calls its can_catch slot, which matches by class.
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include "objc-private.h"

void* __cxa_allocate_exception(size_t size);
void __cxa_throw(void* exc, void* tinfo, void (*destructor)(void*)) __attribute__((noreturn));
void __cxa_rethrow(void) __attribute__((noreturn));
void* __cxa_begin_catch(void* exc);
void __cxa_end_catch(void);
int __gxx_personality_v0(int version, int actions, uint64_t exception_class, void* exception, void* context);

#if defined(__arm64e__) && __has_feature(ptrauth_calls)
#define EHTYPE_VTABLE __ptrauth(ptrauth_key_cxx_vtable_pointer, 0, 0)
// Virtual functions are signed with their slot and the mangled name of the function that declares them.
#define CAN_CATCH                                                                                                  \
  ptrauth_sign_constant((const void*)exception_do_catch, ptrauth_key_process_independent_code,                      \
                        ptrauth_blend_discriminator(&objc_ehtype_vtable[6],                                         \
                                                    ptrauth_string_discriminator(                                   \
                                                        "_ZNK10__cxxabiv116__shim_type_info9can_catchEPKS0_RPv")))
#else
#define EHTYPE_VTABLE
#define CAN_CATCH exception_do_catch
#endif

struct objc_typeinfo {
  const void* const* EHTYPE_VTABLE vtable; // objc_ehtype_vtable + 2
  const char* name;
  Class cls;
};

struct objc_exception {
  id obj;
  struct objc_typeinfo tinfo;
};

static void exception_noop(void) {
}

static int exception_false(void) {
  return 0;
}

static void exception_abort(void) {
  _objc_fatal("exception type_info: a vtable slot that the runtime does not implement was called");
}

static int exception_do_catch(struct objc_typeinfo* catch_tinfo, struct objc_typeinfo* throw_tinfo,
                              void** throw_obj_p);

extern const void* const objc_ehtype_vtable[];
extern const struct objc_typeinfo OBJC_EHTYPE_id;

// The slots after the two header words are those of libc++abi's __shim_type_info: two destructors, noop1, noop2,
// can_catch, search_above_dst, search_below_dst, has_unambiguous_public_base.
const void* const objc_ehtype_vtable[] = {
    0,
    &OBJC_EHTYPE_id,
    (const void*)exception_noop,
    (const void*)exception_noop,
    (const void*)exception_noop,
    (const void*)exception_noop,
    (const void*)(CAN_CATCH),
    (const void*)exception_false,
    (const void*)exception_false,
    (const void*)exception_abort,
    (const void*)exception_abort,
    (const void*)exception_abort,
};

const struct objc_typeinfo OBJC_EHTYPE_id = {objc_ehtype_vtable + 2, "id", 0};

static int exception_do_catch(struct objc_typeinfo* catch_tinfo, struct objc_typeinfo* throw_tinfo,
                              void** throw_obj_p) {
  if (throw_tinfo->vtable != objc_ehtype_vtable + 2)
    return 0; // a C++ exception
  // libc++abi passes the address of the thrown object (the id); the handler wants the id itself.
  *throw_obj_p = **(void***)throw_obj_p;
  if (catch_tinfo == &OBJC_EHTYPE_id)
    return 1;
  id exception = *(id*)throw_obj_p;
  Class handler = catch_tinfo->cls;
  if (!handler)
    return 0; // a weak-imported class that this system lacks matches nothing
  for (Class c = object_getClass(exception); c; c = c->superclass)
    if (c == handler)
      return 1;
  return 0;
}

int __objc_personality_v0(int version, int actions, uint64_t exception_class, void* exception, void* context) {
  return __gxx_personality_v0(version, actions, exception_class, exception, context);
}

static void exception_destructor(void* exc) {
  objc_release(((struct objc_exception*)exc)->obj);
}

// Foundation's preprocessor records the call stack in the exception before it is thrown.
typedef id (*objc_exception_preprocessor)(id exception);
static objc_exception_preprocessor preprocessor;

objc_exception_preprocessor objc_setExceptionPreprocessor(objc_exception_preprocessor fn) {
  return __atomic_exchange_n(&preprocessor, fn, __ATOMIC_ACQ_REL);
}

void objc_exception_throw(id obj) {
  objc_exception_preprocessor preprocess = __atomic_load_n(&preprocessor, __ATOMIC_ACQUIRE);
  if (preprocess)
    obj = preprocess(obj);
  struct objc_exception* exc = __cxa_allocate_exception(sizeof *exc);
  objc_retain(obj);
  exc->obj = obj;
  exc->tinfo.vtable = objc_ehtype_vtable + 2;
  exc->tinfo.name = obj ? class_getName(object_getClass(obj)) : "nil";
  exc->tinfo.cls = obj ? object_getClass(obj) : Nil;
  __cxa_throw(exc, &exc->tinfo, exception_destructor);
}

void objc_exception_rethrow(void) {
  __cxa_rethrow();
}

id objc_begin_catch(void* exc) {
  return (id)__cxa_begin_catch(exc);
}

void objc_end_catch(void) {
  __cxa_end_catch();
}

// The handler for an exception that nothing catches. std::terminate calls it, then the handler of libc++abi.
typedef void (*objc_uncaught_exception_handler)(id exception);
static objc_uncaught_exception_handler uncaught_handler;
static void (*next_terminate)(void);

void* __cxa_current_primary_exception(void);
void __cxa_decrement_exception_refcount(void* exc);
void* __cxa_current_exception_type(void);
void (*set_terminate(void (*handler)(void)))(void) __asm__("__ZSt13set_terminatePFvvE");

static pthread_key_t in_handler; // set while this thread runs the handler
static pthread_once_t install_once = PTHREAD_ONCE_INIT;

static void terminate_handler(void) {
  const struct objc_typeinfo* t = __cxa_current_exception_type();
  objc_uncaught_exception_handler handler = __atomic_load_n(&uncaught_handler, __ATOMIC_ACQUIRE);
  // An exception that leaves the handler must not call it again.
  if (t && t->vtable == objc_ehtype_vtable + 2 && handler && !pthread_getspecific(in_handler)) {
    struct objc_exception* exc = __cxa_current_primary_exception();
    pthread_setspecific(in_handler, exc);
    if (exc)
      handler(exc->obj);
  }
  next_terminate();
  abort();
}

static void install_terminate_handler(void) {
  pthread_key_create(&in_handler, 0);
  next_terminate = set_terminate(terminate_handler);
}

objc_uncaught_exception_handler objc_setUncaughtExceptionHandler(objc_uncaught_exception_handler fn) {
  if (fn)
    pthread_once(&install_once, install_terminate_handler);
  return __atomic_exchange_n(&uncaught_handler, fn, __ATOMIC_ACQ_REL);
}

void std_terminate(void) __asm__("__ZSt9terminatev") __attribute__((noreturn));

// Called by code that Clang emits where an exception must not pass (a cleanup that throws).
void objc_terminate(void) {
  std_terminate();
}

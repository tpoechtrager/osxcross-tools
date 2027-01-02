/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The Objective-C runtime of the emulator (/usr/lib/libobjc.A.dylib): it reads the metadata that Clang emits for the
// modern runtime of Apple (__objc_classlist, class_ro_t, method lists in the big and the relative format,
// categories, protocols, selector references) from every image that dyld loads, and implements message dispatch,
// reference counting, weak references, autorelease pools, associated objects, @synchronized, +load and +initialize.
// The structures follow objc4's objc-runtime-new.h. objc-msg-*.S has objc_msgSend, NSObject.m the root class,
// objc-exception.c the exceptions.
//
// Objects have a plain isa pointer. The extra retain count of an object is kept in a table, as are weak references.
// The two words of a class that the compiler fills with the empty cache (`cache`) point to the class's
// struct class_info once the class is realized; `bits` keeps pointing to the class_ro_t of the image.
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "objc-private.h"
#include "../include/mrun-objc.h"

// --- Locks ------------------------------------------------------------------------------------------------------
// runtime_lock: classes, selectors, protocols, method tables (recursive: the functions that take it call each other).
// load_lock: held while the +load methods of an image run, as in objc4. Recursive, because +load may load images.
// Taken before runtime_lock, which +load runs without: it may wait for a thread that uses the runtime.
// rr_lock: retain counts (no calls out while it is held).
// weak_lock: weak references. assoc_lock: associated objects. Both are recursive, because a weak load and the getter
// of an associated object retain under them, which for some classes is a method of theirs: the object cannot be
// freed in between, since its deallocation needs the same lock. They are taken before rr_lock.
static pthread_mutex_t runtime_lock;
static pthread_mutex_t rr_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t load_lock, weak_lock, assoc_lock; // set up with runtime_lock
static pthread_once_t locks_once = PTHREAD_ONCE_INIT;

static void init_locks(void) {
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&runtime_lock, &a);
  pthread_mutex_init(&load_lock, &a);
  pthread_mutex_init(&weak_lock, &a);
  pthread_mutex_init(&assoc_lock, &a);
}

static void lock_recursive(pthread_mutex_t* lock) {
  pthread_once(&locks_once, init_locks);
  pthread_mutex_lock(lock);
}

static void lock_runtime(void) {
  pthread_once(&locks_once, init_locks);
  pthread_mutex_lock(&runtime_lock);
}

static void unlock_runtime(void) {
  pthread_mutex_unlock(&runtime_lock);
}

void _objc_fatal(const char* fmt, ...) {
  va_list ap;
  char buf[1024];
  int n = snprintf(buf, sizeof buf, "objc[%d]: ", (int)getpid());
  va_start(ap, fmt);
  vsnprintf(buf + n, sizeof buf - n, fmt, ap);
  va_end(ap);
  fprintf(stderr, "%s\n", buf);
  abort();
}

// --- Hash tables --------------------------------------------------------------------------------------------------
// ptrmap: open addressing, pointer keys (never 0 or 1), pointer-sized values.
struct ptrmap {
  uintptr_t* keys;
  uintptr_t* vals;
  size_t cap, used, tomb;
};

#define PM_TOMB ((uintptr_t)1)

static size_t pm_hash(uintptr_t k, size_t cap) {
  k ^= k >> 17;
  k *= (uintptr_t)0x9e3779b97f4a7c15ull;
  k ^= k >> 29;
  return (size_t)k & (cap - 1);
}

static uintptr_t* pm_find(struct ptrmap* m, uintptr_t k) {
  if (!m->cap)
    return NULL;
  for (size_t i = pm_hash(k, m->cap);; i = (i + 1) & (m->cap - 1)) {
    if (m->keys[i] == k)
      return &m->vals[i];
    if (!m->keys[i])
      return NULL;
  }
}

static void pm_put(struct ptrmap* m, uintptr_t k, uintptr_t v);

static void pm_grow(struct ptrmap* m) {
  struct ptrmap old = *m;
  m->cap = old.cap ? old.cap * 2 : 64;
  if (old.used - old.tomb < old.cap / 4 && old.cap)
    m->cap = old.cap; // mostly tombstones: rehash at the same size
  m->keys = calloc(m->cap, sizeof(uintptr_t));
  m->vals = calloc(m->cap, sizeof(uintptr_t));
  m->used = m->tomb = 0;
  for (size_t i = 0; i < old.cap; i++)
    if (old.keys[i] > PM_TOMB)
      pm_put(m, old.keys[i], old.vals[i]);
  free(old.keys);
  free(old.vals);
}

static void pm_put(struct ptrmap* m, uintptr_t k, uintptr_t v) {
  uintptr_t* p = pm_find(m, k);
  if (p) {
    *p = v;
    return;
  }
  if ((m->used + 1) * 4 >= m->cap * 3)
    pm_grow(m);
  size_t i = pm_hash(k, m->cap);
  while (m->keys[i] > PM_TOMB)
    i = (i + 1) & (m->cap - 1);
  if (m->keys[i] == PM_TOMB)
    m->tomb--;
  else
    m->used++;
  m->keys[i] = k;
  m->vals[i] = v;
}

static void pm_del(struct ptrmap* m, uintptr_t k) {
  uintptr_t* p = pm_find(m, k);
  if (p) {
    m->keys[p - m->vals] = PM_TOMB;
    m->tomb++;
  }
}

// String hash for selectors, class names and protocol names.
static size_t str_hash(const char* s) {
  size_t h = 5381;
  while (*s)
    h = h * 33 + (unsigned char)*s++;
  return h;
}

struct strmap {
  const char** keys;
  void** vals;
  size_t cap, used;
};

static void** sm_slot(struct strmap* m, const char* k, int insert) {
  if (insert && (m->used + 1) * 2 >= m->cap) {
    struct strmap old = *m;
    m->cap = old.cap ? old.cap * 2 : 1024;
    m->keys = calloc(m->cap, sizeof(char*));
    m->vals = calloc(m->cap, sizeof(void*));
    m->used = 0;
    for (size_t i = 0; i < old.cap; i++)
      if (old.keys[i])
        *sm_slot(m, old.keys[i], 1) = old.vals[i];
    free(old.keys);
    free(old.vals);
  }
  if (!m->cap)
    return NULL;
  for (size_t i = str_hash(k) & (m->cap - 1);; i = (i + 1) & (m->cap - 1)) {
    if (!m->keys[i]) {
      if (!insert)
        return NULL;
      m->keys[i] = k;
      m->used++;
      return &m->vals[i];
    }
    if (!strcmp(m->keys[i], k))
      return &m->vals[i];
  }
}

// --- Selectors ----------------------------------------------------------------------------------------------------
static struct strmap selectors;

SEL sel_registerName(const char* name) {
  if (!name)
    return NULL;
  lock_runtime();
  void** p = sm_slot(&selectors, name, 0);
  SEL s;
  if (p) {
    s = *p;
  } else {
    char* copy = strdup(name);
    p = sm_slot(&selectors, copy, 1);
    *p = copy;
    s = (SEL)copy;
  }
  unlock_runtime();
  return s;
}

SEL sel_getUid(const char* name) {
  return sel_registerName(name);
}

const char* sel_getName(SEL sel) {
  return sel ? (const char*)sel : "<null selector>";
}

BOOL sel_isEqual(SEL a, SEL b) {
  return a == b;
}

BOOL sel_isMapped(SEL sel) {
  if (!sel)
    return NO;
  lock_runtime();
  void** p = sm_slot(&selectors, (const char*)sel, 0);
  BOOL r = p && *p == (void*)sel;
  unlock_runtime();
  return r;
}

static SEL SEL_initialize, SEL_load, SEL_dealloc, SEL_retain, SEL_release, SEL_autorelease,
    SEL_alloc, SEL_allocWithZone, SEL_init, SEL_new, SEL_cxx_construct, SEL_cxx_destruct, SEL_resolveInstanceMethod,
    SEL_resolveClassMethod, SEL_forwardingTargetForSelector, SEL_copy, SEL_mutableCopy,
    SEL_isKindOfClass, SEL_respondsToSelector, SEL_retainWeakReference, SEL_tryRetain, SEL_allowsWeakReference;

static void init_selectors(void) {
  SEL_initialize = sel_registerName("initialize");
  SEL_load = sel_registerName("load");
  SEL_dealloc = sel_registerName("dealloc");
  SEL_retain = sel_registerName("retain");
  SEL_release = sel_registerName("release");
  SEL_autorelease = sel_registerName("autorelease");
  SEL_alloc = sel_registerName("alloc");
  SEL_allocWithZone = sel_registerName("allocWithZone:");
  SEL_init = sel_registerName("init");
  SEL_new = sel_registerName("new");
  SEL_cxx_construct = sel_registerName(".cxx_construct");
  SEL_cxx_destruct = sel_registerName(".cxx_destruct");
  SEL_resolveInstanceMethod = sel_registerName("resolveInstanceMethod:");
  SEL_resolveClassMethod = sel_registerName("resolveClassMethod:");
  SEL_forwardingTargetForSelector = sel_registerName("forwardingTargetForSelector:");
  SEL_copy = sel_registerName("copy");
  SEL_mutableCopy = sel_registerName("mutableCopy");
  SEL_isKindOfClass = sel_registerName("isKindOfClass:");
  SEL_respondsToSelector = sel_registerName("respondsToSelector:");
  SEL_retainWeakReference = sel_registerName("retainWeakReference");
  SEL_tryRetain = sel_registerName("_tryRetain");
  SEL_allowsWeakReference = sel_registerName("allowsWeakReference");
}

// --- Classes ------------------------------------------------------------------------------------------------------
// A method table maps SEL to struct objc_method*. Each class has its own methods (base methods and those of its
// categories; a category method replaces a base method of the same name) and a cache of lookups through the
// superclasses. method_generation changes whenever any method table changes; a cache of an older generation is
// cleared before use.
struct method_table {
  struct objc_method** slots;
  size_t cap, used;
};

static unsigned long method_generation = 1;

static struct objc_method* mt_get(struct method_table* t, SEL sel) {
  if (!t->cap)
    return NULL;
  for (size_t i = pm_hash((uintptr_t)sel, t->cap);; i = (i + 1) & (t->cap - 1)) {
    if (!t->slots[i])
      return NULL;
    if (t->slots[i]->name == sel)
      return t->slots[i];
  }
}

static void mt_put(struct method_table* t, struct objc_method* m) {
  if ((t->used + 1) * 2 >= t->cap) {
    struct method_table old = *t;
    t->cap = old.cap ? old.cap * 2 : 16;
    t->slots = calloc(t->cap, sizeof(*t->slots));
    t->used = 0;
    for (size_t i = 0; i < old.cap; i++)
      if (old.slots[i])
        mt_put(t, old.slots[i]);
    free(old.slots);
  }
  for (size_t i = pm_hash((uintptr_t)m->name, t->cap);; i = (i + 1) & (t->cap - 1)) {
    if (!t->slots[i]) {
      t->slots[i] = m;
      t->used++;
      return;
    }
    if (t->slots[i]->name == m->name) {
      t->slots[i] = m;
      return;
    }
  }
}

// The cache maps SEL to IMP; it also remembers misses (imp NULL) until the next change.
struct cache_entry {
  SEL sel;
  IMP imp;
};

struct class_info {
  Class cls;
  Class nonmeta;              // for a metaclass: its class
  const char* name;
  uint32_t instance_size;
  uint32_t flags;             // CI_*; atomic once other threads can see the class
  struct method_table methods;
  // The class's own .cxx_construct and .cxx_destruct, or NULL. Objects are made and destroyed without
  // runtime_lock, so these are not looked up in `methods`, which another thread may be growing.
  struct objc_method* cxx_construct;
  struct objc_method* cxx_destruct;
  struct cache_entry* cache;
  size_t cache_cap, cache_used;
  unsigned long cache_generation;
  unsigned long rr_generation;
  struct protocol_list** protocols; // of the class and its categories
  size_t nprotocols;
  const struct property_list** properties; // of the categories, in the order they were attached
  size_t nproperties;
  uint32_t instance_start;    // of class_ro, moved along if the superclass has grown
  pthread_t initializing_thread;
  struct class_info* next_initializing;
};

enum {
  CI_META = 1,
  CI_INITIALIZED = 2,
  CI_INITIALIZING = 4,
  CI_CUSTOM_RR = 8,       // overrides retain/release/autorelease/retainCount
  CI_LOADED = 64,         // +load was called
  CI_ROOT = 128,
  CI_INSTANTIATED = 256,  // the runtime has made an instance
  CI_INITIALIZE_LOST = 512, // fork left the thread behind that runs +initialize
};

// The empty cache that the compiler puts into the class structures. A realized class has its class_info there.
uintptr_t _objc_empty_cache[2];
uintptr_t _objc_empty_vtable[1];

static struct class_ro* class_ro(Class cls) {
  return (struct class_ro*)((uintptr_t)cls->bits & FAST_DATA_MASK);
}

static struct class_info* class_info(Class cls) {
  void* p = cls->cache[0];
  return p == (void*)_objc_empty_cache || !p ? NULL : p;
}

static struct strmap class_names;
static struct strmap protocol_names;

static void add_method_list(struct class_info* ci, const struct method_list* list) {
  if (!list)
    return;
  uint32_t entsize = list->entsize_and_flags & ~METHOD_LIST_FLAG_MASK;
  int small = (list->entsize_and_flags & METHOD_LIST_SMALL) != 0;
  const char* p = (const char*)(list + 1);
  struct objc_method* ms = calloc(list->count ? list->count : 1, sizeof *ms);
  for (uint32_t i = 0; i < list->count; i++, p += entsize) {
    struct objc_method* m = &ms[i];
    if (small) {
      const int32_t* rel = (const int32_t*)p;
      const char** selref = (const char**)(p + rel[0]);
      m->name = sel_registerName(*selref);
      m->types = rel[1] ? p + 4 + rel[1] : NULL;
      m->imp = (IMP)MRUN_SIGN_FUNCTION((uintptr_t)(p + 8 + rel[2]));
    } else {
      const struct objc_method* big = (const struct objc_method*)p;
      m->name = sel_registerName((const char*)big->name);
      m->types = big->types;
      m->imp = big->imp;
    }
    mt_put(&ci->methods, m);
  }
  method_generation++;
}

static void add_protocols(struct class_info* ci, struct protocol_list* pl) {
  if (!pl || !pl->count)
    return;
  ci->protocols = realloc(ci->protocols, (ci->nprotocols + 1) * sizeof(*ci->protocols));
  ci->protocols[ci->nprotocols++] = pl;
}

static void add_properties(struct class_info* ci, const struct property_list* list) {
  if (!list)
    return;
  ci->properties = realloc(ci->properties, (ci->nproperties + 1) * sizeof(*ci->properties));
  ci->properties[ci->nproperties++] = list;
}

static void cache_cxx_methods(struct class_info* ci) {
  __atomic_store_n(&ci->cxx_construct, mt_get(&ci->methods, SEL_cxx_construct), __ATOMIC_RELEASE);
  __atomic_store_n(&ci->cxx_destruct, mt_get(&ci->methods, SEL_cxx_destruct), __ATOMIC_RELEASE);
}

static void realize_class(Class cls);

static Protocol* remap_protocol(Protocol* p);

static void realize_class(Class cls) {
  if (!cls || class_info(cls))
    return;
  struct class_ro* ro = class_ro(cls);
  struct class_info* ci = calloc(1, sizeof *ci);
  ci->cls = cls;
  ci->name = ro->name;
  if (ro->flags & RO_META)
    ci->flags |= CI_META;
  if (ro->flags & RO_ROOT)
    ci->flags |= CI_ROOT;
  cls->cache[0] = ci;
  cls->cache[1] = 0;
  realize_class(cls->superclass);
  if (cls->isa != cls)
    realize_class(cls->isa);
  if (!(ci->flags & CI_META))
    class_info(cls->isa)->nonmeta = cls;
  // Non-fragile instance variables: the superclass may be larger than when this class was compiled.
  uint32_t size = ro->instance_size;
  ci->instance_start = ro->instance_start;
  if (cls->superclass && !(ci->flags & CI_META)) {
    uint32_t super_size = class_info(cls->superclass)->instance_size;
    if (super_size > ro->instance_start) {
      uint32_t diff = super_size - ro->instance_start;
      diff = (diff + 7) & ~7u;
      if (ro->ivars) {
        const char* p = (const char*)(ro->ivars + 1);
        uint32_t esize = ro->ivars->entsize_and_flags & ~3u;
        for (uint32_t i = 0; i < ro->ivars->count; i++, p += esize) {
          const struct ivar* iv = (const struct ivar*)p;
          if (iv->offset)
            *iv->offset += diff;
        }
      }
      size += diff;
      ci->instance_start += diff;
    }
  }
  ci->instance_size = size;
  add_method_list(ci, ro->base_methods);
  add_protocols(ci, ro->base_protocols);
  if (ro->base_protocols)
    for (uintptr_t i = 0; i < ro->base_protocols->count; i++)
      ro->base_protocols->list[i] = remap_protocol(ro->base_protocols->list[i]);
  cache_cxx_methods(ci);
  if (!(ci->flags & CI_META)) {
    void** slot = sm_slot(&class_names, ro->name, 1);
    if (!*slot)
      *slot = cls;
  }
}

// Classes made by objc_allocateClassPair and the block classes have no image; their class_ro is built here.
static struct class_ro* new_ro(const char* name, uint32_t flags, uint32_t size) {
  struct class_ro* ro = calloc(1, sizeof *ro);
  ro->flags = flags;
  ro->instance_start = size;
  ro->instance_size = size;
  ro->name = strdup(name);
  return ro;
}

// --- Method lookup ------------------------------------------------------------------------------------------------
static IMP cache_get(struct class_info* ci, SEL sel, int* found) {
  if (ci->cache_generation != method_generation || !ci->cache_cap) {
    *found = 0;
    return NULL;
  }
  for (size_t i = pm_hash((uintptr_t)sel, ci->cache_cap);; i = (i + 1) & (ci->cache_cap - 1)) {
    if (!ci->cache[i].sel) {
      *found = 0;
      return NULL;
    }
    if (ci->cache[i].sel == sel) {
      *found = 1;
      return ci->cache[i].imp;
    }
  }
}

static void cache_put(struct class_info* ci, SEL sel, IMP imp) {
  if (ci->cache_generation != method_generation) {
    if (ci->cache)
      memset(ci->cache, 0, ci->cache_cap * sizeof *ci->cache);
    ci->cache_used = 0;
    ci->cache_generation = method_generation;
  }
  if ((ci->cache_used + 1) * 2 >= ci->cache_cap) {
    struct cache_entry* old = ci->cache;
    size_t oldcap = ci->cache_cap;
    ci->cache_cap = oldcap ? oldcap * 2 : 32;
    ci->cache = calloc(ci->cache_cap, sizeof *ci->cache);
    ci->cache_used = 0;
    for (size_t i = 0; i < oldcap; i++)
      if (old[i].sel)
        cache_put(ci, old[i].sel, old[i].imp);
    free(old);
  }
  size_t i = pm_hash((uintptr_t)sel, ci->cache_cap);
  while (ci->cache[i].sel && ci->cache[i].sel != sel)
    i = (i + 1) & (ci->cache_cap - 1);
  if (!ci->cache[i].sel)
    ci->cache_used++;
  ci->cache[i].sel = sel;
  ci->cache[i].imp = imp;
}

static struct objc_method* find_method(Class cls, SEL sel) {
  for (; cls; cls = cls->superclass) {
    struct class_info* ci = class_info(cls);
    struct objc_method* m = ci ? mt_get(&ci->methods, sel) : NULL;
    if (m)
      return m;
  }
  return NULL;
}

// The IMP for sel in cls or its superclasses, or NULL. Takes runtime_lock.
static IMP lookup_imp(Class cls, SEL sel) {
  lock_runtime();
  realize_class(cls);
  struct class_info* ci = class_info(cls);
  int found;
  IMP imp = cache_get(ci, sel, &found);
  if (!found) {
    struct objc_method* m = find_method(cls, sel);
    imp = m ? m->imp : NULL;
    cache_put(ci, sel, imp);
  }
  unlock_runtime();
  return imp;
}

static void initialize_class(Class cls);

static BOOL resolve_method(id receiver, Class cls, SEL sel) {
  int meta = (class_info(cls)->flags & CI_META) != 0;
  Class target = meta ? class_info(cls)->nonmeta : cls;
  SEL resolver = meta ? SEL_resolveClassMethod : SEL_resolveInstanceMethod;
  (void)receiver;
  IMP r = lookup_imp(target->isa, resolver);
  if (!r)
    return NO;
  BOOL ok = ((BOOL(*)(Class, SEL, SEL))r)(target, resolver, sel);
  return ok && lookup_imp(cls, sel) != NULL;
}

// objc_setForwardHandler: the messengers jump to the handler with the arguments of the message that no method
// answers, to the second one for a result in memory (x86_64). Without a handler the program ends.
static void* forward_handler;
static void* forward_stret_handler;

void objc_setForwardHandler(void* handler, void* stret_handler) {
  __atomic_store_n(&forward_handler, handler, __ATOMIC_RELEASE);
  __atomic_store_n(&forward_stret_handler, stret_handler, __ATOMIC_RELEASE);
}

__attribute__((visibility("hidden"))) id _mrun_objc_unrecognized(id self, SEL _cmd) {
  Class cls = object_getClass(self);
  int meta = class_isMetaClass(cls);
  // objc4's default forward handler.
  _objc_fatal("%c[%s %s]: unrecognized selector sent to instance %p (no message forward handler is installed)",
              meta ? '+' : '-', class_getName(cls), sel_getName(_cmd), (void*)self);
  return nil;
}

// Called by objc_msgSend and the other messengers (objc-msg-*.S) with a pointer to the saved receiver register:
// the IMP to jump to. A forwarding target replaces the receiver there. `start` is the class to start the search
// in for objc_msgSendSuper, else NULL.
IMP _mrun_objc_lookup(id* receiver, SEL sel, Class start) {
  id self = *receiver;
  Class cls = start ? start : self->isa;
  struct class_info* ci = class_info(cls);
  /* Acquire: what +initialize wrote must be visible with the flag. */
  if (!ci || !(__atomic_load_n(&class_info(ci->flags & CI_META ? ci->nonmeta : cls)->flags, __ATOMIC_ACQUIRE) &
               CI_INITIALIZED)) {
    lock_runtime();
    realize_class(cls);
    ci = class_info(cls);
    Class nm = ci->flags & CI_META ? ci->nonmeta : cls;
    unlock_runtime();
    if (sel != SEL_initialize)
      initialize_class(nm);
  }
  IMP imp = lookup_imp(cls, sel);
  if (imp)
    return imp;
  if (resolve_method(self, cls, sel)) {
    imp = lookup_imp(cls, sel);
    if (imp)
      return imp;
  }
  IMP ft = lookup_imp(self->isa, SEL_forwardingTargetForSelector);
  if (ft) {
    id target = ((id(*)(id, SEL, SEL))ft)(self, SEL_forwardingTargetForSelector, sel);
    if (target && target != self) {
      *receiver = target;
      return _mrun_objc_lookup(receiver, sel, NULL);
    }
  }
  void* handler = __atomic_load_n(&forward_handler, __ATOMIC_ACQUIRE);
  return handler ? (IMP)handler : (IMP)_mrun_objc_unrecognized;
}

#if defined(__x86_64__)
// For the _stret messengers, where the first argument is the result: a message that no method answers must not
// reach a function of the ordinary kind.
extern void _mrun_objc_unrecognized_stret(void);

IMP _mrun_objc_lookup_stret(id* receiver, SEL sel, Class start) {
  IMP imp = _mrun_objc_lookup(receiver, sel, start);
  if (imp == (IMP)_mrun_objc_unrecognized)
    return (IMP)_mrun_objc_unrecognized_stret;
  void* handler = __atomic_load_n(&forward_handler, __ATOMIC_ACQUIRE);
  if (handler && imp == (IMP)handler) {
    void* stret = __atomic_load_n(&forward_stret_handler, __ATOMIC_ACQUIRE);
    return stret ? (IMP)stret : (IMP)_mrun_objc_unrecognized_stret;
  }
  return imp;
}
#endif

IMP class_getMethodImplementation(Class cls, SEL sel) {
  if (!cls || !sel)
    return NULL;
  IMP imp = lookup_imp(cls, sel);
  return imp ? imp : (IMP)_mrun_objc_unrecognized;
}

IMP objc_msg_lookup(id self, SEL sel) {
  if (!self)
    return NULL;
  return _mrun_objc_lookup(&self, sel, NULL);
}

// --- +initialize -----------------------------------------------------------------------------------------------
static pthread_mutex_t init_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t init_cond = PTHREAD_COND_INITIALIZER;
static struct class_info* initializing; // the classes whose +initialize runs; under init_lock

static void initialize_class(Class cls) {
  struct class_info* ci = class_info(cls);
  if (__atomic_load_n(&ci->flags, __ATOMIC_ACQUIRE) & CI_INITIALIZED)
    return;
  if (cls->superclass)
    initialize_class(cls->superclass);
  pthread_mutex_lock(&init_lock);
  for (;;) {
    if (ci->flags & CI_INITIALIZED) {
      pthread_mutex_unlock(&init_lock);
      return;
    }
    if (ci->flags & CI_INITIALIZE_LOST) {
      pthread_mutex_unlock(&init_lock); // abort may run a handler of the program
      _objc_fatal("+[%s initialize] may have been in progress in another thread when fork() was called. "
                  "We cannot safely call it or ignore it in the fork() child process. Crashing instead.", ci->name);
    }
    if (!(ci->flags & CI_INITIALIZING))
      break;
    if (pthread_equal(ci->initializing_thread, pthread_self())) {
      // A message from +initialize to its own class goes through.
      pthread_mutex_unlock(&init_lock);
      return;
    }
    pthread_cond_wait(&init_cond, &init_lock);
  }
  __atomic_fetch_or(&ci->flags, CI_INITIALIZING, __ATOMIC_RELAXED);
  ci->initializing_thread = pthread_self();
  ci->next_initializing = initializing;
  initializing = ci;
  pthread_mutex_unlock(&init_lock);
  IMP imp = lookup_imp(cls->isa, SEL_initialize);
  if (imp)
    ((void (*)(Class, SEL))imp)(cls, SEL_initialize);
  pthread_mutex_lock(&init_lock);
  __atomic_fetch_or(&ci->flags, CI_INITIALIZED, __ATOMIC_RELEASE);
  __atomic_fetch_and(&ci->flags, ~CI_INITIALIZING, __ATOMIC_RELAXED);
  for (struct class_info** p = &initializing; *p; p = &(*p)->next_initializing)
    if (*p == ci) {
      *p = ci->next_initializing;
      break;
    }
  pthread_cond_broadcast(&init_cond);
  pthread_mutex_unlock(&init_lock);
}

// --- Images -----------------------------------------------------------------------------------------------------
#ifdef __LP64__
typedef struct mach_header_64 mh_t;
typedef struct segment_command_64 seg_t;
typedef struct section_64 sect_t;
#define LC_SEG LC_SEGMENT_64
#else
typedef struct mach_header mh_t;
typedef struct segment_command seg_t;
typedef struct section sect_t;
#define LC_SEG LC_SEGMENT
#endif

// The contents of section `name` in any data segment of the image, or NULL.
static void* image_section(const struct mach_header* mh, intptr_t slide, const char* name, size_t* count,
                           size_t elem) {
  const struct load_command* lc = (const struct load_command*)((const mh_t*)mh + 1);
  for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const struct load_command*)((const char*)lc + lc->cmdsize)) {
    if (lc->cmd != LC_SEG)
      continue;
    const seg_t* seg = (const seg_t*)lc;
    if (strncmp(seg->segname, "__DATA", 6) && strncmp(seg->segname, "__TEXT", 16))
      continue;
    const sect_t* s = (const sect_t*)(seg + 1);
    for (uint32_t j = 0; j < seg->nsects; j++)
      if (!strncmp(s[j].sectname, name, 16)) {
        *count = s[j].size / elem;
        return (void*)(uintptr_t)(s[j].addr + slide);
      }
  }
  *count = 0;
  return NULL;
}

static Class protocol_class;

static Protocol* remap_protocol(Protocol* p) {
  if (!p)
    return p;
  struct protocol* pr = (struct protocol*)p;
  void** slot = sm_slot(&protocol_names, pr->mangled_name, 1);
  if (!*slot) {
    *slot = pr;
    if (!pr->isa)
      pr->isa = protocol_class;
  }
  return *slot;
}

static void attach_category(struct category* cat) {
  Class cls = cat->cls;
  if (!cls)
    return; // the class is weak-linked and missing
  realize_class(cls);
  struct class_info* ci = class_info(cls);
  struct class_info* mi = class_info(cls->isa);
  add_method_list(ci, cat->instance_methods);
  add_method_list(mi, cat->class_methods);
  add_protocols(ci, cat->protocols);
  // (Class properties of categories are not listed.)
  add_properties(ci, cat->instance_properties);
  if (cat->protocols)
    for (uintptr_t i = 0; i < cat->protocols->count; i++)
      cat->protocols->list[i] = remap_protocol(cat->protocols->list[i]);
  cache_cxx_methods(ci);
}

// The +load of a method list (of the class itself or of one category), or NULL.
static IMP own_load_method(const struct method_list* list) {
  if (!list)
    return NULL;
  uint32_t entsize = list->entsize_and_flags & ~METHOD_LIST_FLAG_MASK;
  const char* p = (const char*)(list + 1);
  for (uint32_t j = 0; j < list->count; j++, p += entsize) {
    if (list->entsize_and_flags & METHOD_LIST_SMALL) {
      const int32_t* rel = (const int32_t*)p;
      if (sel_registerName(*(const char**)(p + rel[0])) == SEL_load)
        return (IMP)MRUN_SIGN_FUNCTION((uintptr_t)(p + 8 + rel[2]));
    } else if (sel_registerName((const char*)((const struct objc_method*)p)->name) == SEL_load) {
      return ((const struct objc_method*)p)->imp;
    }
  }
  return NULL;
}

static void call_load(Class cls) {
  struct class_info* ci = class_info(cls);
  if (ci->flags & CI_LOADED)
    return;
  if (cls->superclass)
    call_load(cls->superclass);
  __atomic_fetch_or(&ci->flags, CI_LOADED, __ATOMIC_RELAXED);
  IMP imp = own_load_method(class_ro(cls->isa)->base_methods);
  if (imp)
    ((void (*)(Class, SEL))imp)(cls, SEL_load);
}

intptr_t _dyld_get_image_slide(const void* mh);
static void setup_library_classes(void);
extern const struct mach_header __dso_handle; // this library
static int self_mapped;

static void map_image(const struct mach_header* mh, intptr_t slide) {
  size_t n;
  if (!image_section(mh, slide, "__objc_imageinfo", &n, 1) || (mh == &__dso_handle && self_mapped))
    return;
  lock_runtime();
  if (!SEL_initialize)
    init_selectors();
  // Selector references, uniqued.
  SEL* selrefs = image_section(mh, slide, "__objc_selrefs", &n, sizeof(SEL));
  for (size_t i = 0; i < n; i++)
    selrefs[i] = sel_registerName((const char*)selrefs[i]);
  Protocol** protos = image_section(mh, slide, "__objc_protolist", &n, sizeof(Protocol*));
  for (size_t i = 0; i < n; i++)
    remap_protocol(protos[i]);
  Protocol** protorefs = image_section(mh, slide, "__objc_protorefs", &n, sizeof(Protocol*));
  for (size_t i = 0; i < n; i++)
    protorefs[i] = remap_protocol(protorefs[i]);
  Class* classes = image_section(mh, slide, "__objc_classlist", &n, sizeof(Class));
  for (size_t i = 0; i < n; i++)
    realize_class(classes[i]);
  if (!protocol_class) {
    void** pc = sm_slot(&class_names, "Protocol", 0);
    if (pc && *pc) {
      protocol_class = *pc;
      for (size_t i = 0; i < protocol_names.cap; i++)
        if (protocol_names.keys[i] && !((struct protocol*)protocol_names.vals[i])->isa)
          ((struct protocol*)protocol_names.vals[i])->isa = protocol_class;
    }
  }
  if (mh == &__dso_handle) {
    setup_library_classes();
    self_mapped = 1;
  }
  struct category** cats = image_section(mh, slide, "__objc_catlist", &n, sizeof(struct category*));
  for (size_t i = 0; i < n; i++)
    attach_category(cats[i]);
  struct category** cats2 = image_section(mh, slide, "__objc_catlist2", &n, sizeof(struct category*));
  for (size_t i = 0; i < n; i++)
    attach_category(cats2[i]);
  unlock_runtime();
}

// Called right before the initializers of the image run, so after those of the images that it depends on: a +load
// may use Foundation.
static void load_image(const void* header) {
  const struct mach_header* mh = header;
  intptr_t slide = _dyld_get_image_slide(mh);
  size_t n;
  if (!image_section(mh, slide, "__objc_imageinfo", &n, 1))
    return;
  lock_recursive(&load_lock);
  // +load: the classes of __objc_nlclslist (superclasses first), then the categories of __objc_nlcatlist.
  Class* nl = image_section(mh, slide, "__objc_nlclslist", &n, sizeof(Class));
  for (size_t i = 0; i < n; i++)
    call_load(nl[i]);
  struct category** nlcats = image_section(mh, slide, "__objc_nlcatlist", &n, sizeof(struct category*));
  for (size_t i = 0; i < n; i++) {
    struct category* cat = nlcats[i];
    IMP imp = cat->cls ? own_load_method(cat->class_methods) : NULL;
    if (imp) {
      call_load(cat->cls);
      ((void (*)(Class, SEL))imp)(cat->cls, SEL_load);
    }
  }
  pthread_mutex_unlock(&load_lock);
}

static void fork_prepare(void);
static void fork_release(void);
static void fork_child(void);

static const struct mrun_os_objects* os_objects;
static void destruct_os_object(void* obj);
void* objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void* token);

__attribute__((visibility("hidden"))) const struct mrun_os_objects* _mrun_objc_os_objects(void) {
  return os_objects;
}

__attribute__((constructor)) static void objc_init(void) {
  // Before the callbacks below: the prepare handlers that the program registers run before this one and may
  // send messages.
  pthread_atfork(fork_prepare, fork_release, fork_child);
  // Of crt/mod-init.c and dispatch/objc-classes.c. The SDK's libSystem, which this library is linked against, does not
  // have them.
  void (*set_image_init_func)(void (*)(const void*)) =
      (void (*)(void (*)(const void*)))dlsym(RTLD_DEFAULT, "mrun_set_image_init_func");
  const struct mrun_os_objects* (*attach)(const struct mrun_objc_hooks*) =
      (const struct mrun_os_objects* (*)(const struct mrun_objc_hooks*))dlsym(RTLD_DEFAULT, "mrun_objc_attach");
  if (!set_image_init_func || !attach)
    _objc_fatal("the C library is older than libobjc: build the runtime again");
  static const struct mrun_objc_hooks hooks = {
    .retain = (void* (*)(void*))objc_retain,
    .release = (void (*)(void*))objc_release,
    .destruct = destruct_os_object,
    .pool_push = objc_autoreleasePoolPush,
    .pool_pop = objc_autoreleasePoolPop,
  };
  os_objects = attach(&hooks);
  // This library first: the classes of the other images may have superclasses in libSystem's storage.
  map_image(&__dso_handle, _dyld_get_image_slide(&__dso_handle));
  _dyld_register_func_for_add_image(map_image);
  set_image_init_func(load_image);
}

// --- Classes in libSystem -----------------------------------------------------------------------------------------
// The objects of libSystem point to class structures in its own data, which are zeros until this library is loaded:
// _NSConcrete*Block for blocks (32 words) and the classes of mrun_os_objects (dispatch queues, os_log handles, ...;
// five words). They become copies of the classes of NSObject.m and os-objects.m, as on Darwin, so that these objects
// answer messages and the reference counting functions below.
extern void* _NSConcreteStackBlock[32];
extern void* _NSConcreteMallocBlock[32];
extern void* _NSConcreteGlobalBlock[32];

static void move_class(const char* name, void* storage) {
  void** slot = sm_slot(&class_names, name, 0);
  if (!slot)
    _objc_fatal("the C library has the class %s, which libobjc does not know: build the runtime again", name);
  Class model = *slot;
  Class c = (Class)storage;
#ifdef __arm64e__
  *c = *model; // signs the pointers for the new address
#else
  memcpy(c, model, sizeof(struct objc_class));
#endif
  // The superclass may have moved before.
  c->superclass = *sm_slot(&class_names, class_ro(model->superclass)->name, 0);
  struct class_info* ci = calloc(1, sizeof *ci);
  *ci = *class_info(model);
  ci->cls = c;
  ci->cache = NULL;
  ci->cache_cap = ci->cache_used = 0;
  ci->flags |= CI_INITIALIZED;
  c->cache[0] = ci;
  class_info(c->isa)->nonmeta = c;
  *slot = c;
}

static void setup_library_classes(void) {
  move_class("__NSStackBlock__", _NSConcreteStackBlock);
  move_class("__NSMallocBlock__", _NSConcreteMallocBlock);
  move_class("__NSGlobalBlock__", _NSConcreteGlobalBlock);
  for (const struct mrun_os_class* c = os_objects->classes; c->name; c++)
    move_class(c->name, c->storage);
}

// --- Object functions ---------------------------------------------------------------------------------------------
Class object_getClass(id obj) {
  return obj ? obj->isa : Nil;
}

Class object_setClass(id obj, Class cls) {
  if (!obj)
    return Nil;
  Class old = obj->isa;
  obj->isa = cls;
  return old;
}

const char* object_getClassName(id obj) {
  return obj ? class_getName(obj->isa) : "nil";
}

BOOL object_isClass(id obj) {
  return obj && class_isMetaClass(obj->isa);
}

const char* class_getName(Class cls) {
  if (!cls)
    return "nil";
  return class_ro(cls)->name;
}

Class class_getSuperclass(Class cls) {
  return cls ? cls->superclass : Nil;
}

BOOL class_isMetaClass(Class cls) {
  return cls && (class_ro(cls)->flags & RO_META) != 0;
}

size_t class_getInstanceSize(Class cls) {
  if (!cls)
    return 0;
  lock_runtime();
  realize_class(cls);
  size_t s = class_info(cls)->instance_size;
  unlock_runtime();
  // As objc4: rounded up to the pointer size, which is also where object_getIndexedIvars starts.
  return (s + sizeof(void*) - 1) & ~(sizeof(void*) - 1);
}

int class_getVersion(Class cls) {
  (void)cls;
  return 0;
}

void class_setVersion(Class cls, int version) {
  (void)cls;
  (void)version;
}

Class objc_getClass(const char* name) {
  if (!name)
    return Nil;
  lock_runtime();
  void** p = sm_slot(&class_names, name, 0);
  Class c = p ? *p : Nil;
  unlock_runtime();
  return c;
}

Class objc_lookUpClass(const char* name) {
  return objc_getClass(name);
}

id objc_getRequiredClass(const char* name) {
  Class c = objc_getClass(name);
  if (!c)
    _objc_fatal("link error: class '%s' not found.", name);
  return (id)c;
}

Class objc_getMetaClass(const char* name) {
  Class c = objc_getClass(name);
  return c ? c->isa : Nil;
}

int objc_getClassList(Class* buffer, int count) {
  lock_runtime();
  int n = 0;
  for (size_t i = 0; i < class_names.cap; i++)
    if (class_names.keys[i]) {
      if (buffer && n < count)
        buffer[n] = class_names.vals[i];
      n++;
    }
  unlock_runtime();
  return n;
}

Class* objc_copyClassList(unsigned int* out) {
  int n = objc_getClassList(NULL, 0);
  Class* list = calloc(n + 1, sizeof(Class));
  n = objc_getClassList(list, n);
  if (out)
    *out = n;
  return list;
}

static int class_has_default_rr(Class cls);

// Instances: calloc'd memory with the isa; .cxx_construct of each class from the root down.
static void call_cxx_construct(id obj, Class cls) {
  if (!cls)
    return;
  call_cxx_construct(obj, cls->superclass);
  struct objc_method* m = __atomic_load_n(&class_info(cls)->cxx_construct, __ATOMIC_ACQUIRE);
  if (m)
    ((id(*)(id, SEL))m->imp)(obj, SEL_cxx_construct);
}

id objc_constructInstance(Class cls, void* bytes) {
  if (!cls || !bytes)
    return nil;
  id obj = bytes;
  obj->isa = cls;
  struct class_info* ci = class_info(cls);
  if (ci && !(ci->flags & CI_INSTANTIATED))
    __atomic_fetch_or(&ci->flags, CI_INSTANTIATED, __ATOMIC_RELAXED);
  call_cxx_construct(obj, cls);
  return obj;
}

id class_createInstance(Class cls, size_t extra) {
  if (!cls)
    return nil;
  size_t size = class_getInstanceSize(cls);
  if (extra > SIZE_MAX - size)
    return nil;
  size += extra;
  if (size < sizeof(void*))
    size = sizeof(void*);
  void* bytes = calloc(1, size);
  return bytes ? objc_constructInstance(cls, bytes) : nil;
}

static void weak_clear(id obj);
static void assoc_remove(id obj);

void* objc_destructInstance(id obj) {
  if (!obj)
    return obj;
  for (Class c = obj->isa; c; c = c->superclass) {
    struct objc_method* m = __atomic_load_n(&class_info(c)->cxx_destruct, __ATOMIC_ACQUIRE);
    if (m)
      ((void (*)(id, SEL))m->imp)(obj, SEL_cxx_destruct);
  }
  assoc_remove(obj);
  weak_clear(obj);
  return obj;
}

// An object of libSystem, whose memory libSystem frees.
static void destruct_os_object(void* obj) {
  objc_destructInstance(obj);
}

static struct ptrmap refcounts; // object -> extra retains, with RC_DEALLOCATING once it is being deallocated
#define RC_DEALLOCATING ((uintptr_t)1 << (sizeof(uintptr_t) * 8 - 1))

id object_dispose(id obj) {
  if (!obj)
    return nil;
  objc_destructInstance(obj);
  pthread_mutex_lock(&rr_lock);
  pm_del(&refcounts, (uintptr_t)obj);
  pthread_mutex_unlock(&rr_lock);
  free(obj);
  return nil;
}

// --- Reference counting -------------------------------------------------------------------------------------------
// The retain/release functions of NSObject (NSObject.m) call these. objc_retain and the other entry points of ARC
// call them directly unless the class overrides one of the reference counting methods.
// NSObject's own implementations, to see whether a class overrides them. Looked up together under runtime_lock.
static struct {
  IMP alloc, allocWithZone, retain, release, autorelease, retainWeakReference, tryRetain, allowsWeakReference;
} nsobject;

static int nsobject_imps(void) {
  static int done;
  if (__atomic_load_n(&done, __ATOMIC_ACQUIRE))
    return 1;
  lock_runtime();
  Class ns = objc_getClass("NSObject");
  if (ns) {
    nsobject.alloc = lookup_imp(ns->isa, SEL_alloc);
    nsobject.allocWithZone = lookup_imp(ns->isa, SEL_allocWithZone);
    nsobject.retain = lookup_imp(ns, SEL_retain);
    nsobject.release = lookup_imp(ns, SEL_release);
    nsobject.autorelease = lookup_imp(ns, SEL_autorelease);
    nsobject.retainWeakReference = lookup_imp(ns, SEL_retainWeakReference);
    nsobject.tryRetain = lookup_imp(ns, SEL_tryRetain);
    nsobject.allowsWeakReference = lookup_imp(ns, SEL_allowsWeakReference);
    __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
  }
  unlock_runtime();
  return ns != Nil;
}

id _objc_rootRetain(id obj) {
  pthread_mutex_lock(&rr_lock);
  uintptr_t* p = pm_find(&refcounts, (uintptr_t)obj);
  if (p)
    ++*p;
  else
    pm_put(&refcounts, (uintptr_t)obj, 1);
  pthread_mutex_unlock(&rr_lock);
  return obj;
}

BOOL _objc_rootTryRetain(id obj) {
  pthread_mutex_lock(&rr_lock);
  uintptr_t* p = pm_find(&refcounts, (uintptr_t)obj);
  BOOL ok = YES;
  if (p && (*p & RC_DEALLOCATING))
    ok = NO;
  else if (p)
    ++*p;
  else
    pm_put(&refcounts, (uintptr_t)obj, 1);
  pthread_mutex_unlock(&rr_lock);
  return ok;
}

BOOL _objc_rootIsDeallocating(id obj) {
  pthread_mutex_lock(&rr_lock);
  uintptr_t* p = pm_find(&refcounts, (uintptr_t)obj);
  BOOL r = p && (*p & RC_DEALLOCATING);
  pthread_mutex_unlock(&rr_lock);
  return r;
}

// YES if the object must be deallocated now.
static BOOL root_release(id obj) {
  pthread_mutex_lock(&rr_lock);
  uintptr_t* p = pm_find(&refcounts, (uintptr_t)obj);
  BOOL dealloc = NO;
  if (!p) {
    pm_put(&refcounts, (uintptr_t)obj, RC_DEALLOCATING);
    dealloc = YES;
  } else if (!(*p & RC_DEALLOCATING)) {
    if (*p == 1)
      pm_del(&refcounts, (uintptr_t)obj);
    else
      --*p;
  }
  pthread_mutex_unlock(&rr_lock);
  return dealloc;
}

void _objc_rootRelease(id obj) {
  if (root_release(obj))
    ((void (*)(id, SEL))objc_msgSend)(obj, SEL_dealloc);
}

BOOL _objc_rootReleaseWasZero(id obj) {
  return root_release(obj);
}

uintptr_t _objc_rootRetainCount(id obj) {
  pthread_mutex_lock(&rr_lock);
  uintptr_t* p = pm_find(&refcounts, (uintptr_t)obj);
  uintptr_t n = p ? (*p & ~RC_DEALLOCATING) + 1 : 1;
  pthread_mutex_unlock(&rr_lock);
  return n;
}

void _objc_rootDealloc(id obj) {
  object_dispose(obj);
}

id _objc_rootAutorelease(id obj);

static int class_has_default_rr(Class cls) {
  struct class_info* ci = class_info(cls);
  if (!ci || __atomic_load_n(&ci->rr_generation, __ATOMIC_ACQUIRE) != method_generation) {
    if (!nsobject_imps())
      return 1;
    /* Before the lookups: a method that another thread adds during them leaves the result out of date. */
    unsigned long generation = __atomic_load_n(&method_generation, __ATOMIC_ACQUIRE);
    int custom = lookup_imp(cls, SEL_retain) != nsobject.retain || lookup_imp(cls, SEL_release) != nsobject.release ||
                 lookup_imp(cls, SEL_autorelease) != nsobject.autorelease;
    ci = class_info(cls);
    lock_runtime();
    if (custom)
      __atomic_fetch_or(&ci->flags, CI_CUSTOM_RR, __ATOMIC_RELAXED);
    else
      __atomic_fetch_and(&ci->flags, ~CI_CUSTOM_RR, __ATOMIC_RELAXED);
    __atomic_store_n(&ci->rr_generation, generation, __ATOMIC_RELEASE);
    unlock_runtime();
  }
  return !(ci->flags & CI_CUSTOM_RR);
}

id objc_retain(id obj) {
  if (!obj)
    return obj;
  if (class_has_default_rr(obj->isa))
    return _objc_rootRetain(obj);
  return ((id(*)(id, SEL))objc_msgSend)(obj, SEL_retain);
}

void objc_release(id obj) {
  if (!obj)
    return;
  if (class_has_default_rr(obj->isa))
    _objc_rootRelease(obj);
  else
    ((void (*)(id, SEL))objc_msgSend)(obj, SEL_release);
}

id objc_autorelease(id obj) {
  if (!obj)
    return obj;
  if (class_has_default_rr(obj->isa))
    return _objc_rootAutorelease(obj);
  return ((id(*)(id, SEL))objc_msgSend)(obj, SEL_autorelease);
}

id objc_retainAutorelease(id obj) {
  return objc_autorelease(objc_retain(obj));
}

// --- Return values without the autorelease pool -------------------------------------------------------------------
// A method that returns an object at +0 (objc_autoreleaseReturnValue) and a caller that takes it at +1
// (objc_retainAutoreleasedReturnValue) skip the autorelease and the retain when they recognize each other, as in
// objc4 (objc-object.h, prepareOptimizedReturn): the object is then freed as soon as the caller drops it, not when
// the pool ends. On arm64 the two calls hand over through thread-local storage and must come from neighboring
// instructions (one apart, or two with the marker `mov x29, x29` between them); on x86_64 the returning side
// checks that the caller's next instructions are `movq %rax, %rdi; callq objc_retainAutoreleasedReturnValue`.
struct pool_stack;
static struct pool_stack* pool_stack(void);
static id pool_add(id obj);

struct return_handoff {
  id obj;          // arm64: the object at +1, or nil
  const void* ra;  // arm64: the return address of the method's call
  int plus1;       // x86_64: the caller takes the object at +1
};

static struct return_handoff* handoff(void);

#if defined(__arm64__) || defined(__aarch64__)
static void handoff_to_pool(struct return_handoff* h) {
  if (h->obj)
    pool_add(h->obj);
  h->obj = nil;
}

__attribute__((noinline)) static id prepare_return(id obj, const void* ra) {
  struct return_handoff* h = handoff();
  handoff_to_pool(h);
  h->obj = obj;
  h->ra = ra;
  return obj;
}

// YES if the object comes at +1.
__attribute__((noinline)) static BOOL accept_return(id obj, const void* ra, int expects_nop) {
  struct return_handoff* h = handoff();
  if (!h->obj)
    return NO;
  id held = h->obj;
  const void* prev = h->ra;
  h->obj = nil;
  uintptr_t delta = (uintptr_t)ra - (uintptr_t)prev;
  if (held == obj && (delta == (expects_nop ? 8u : 4u) || (expects_nop && *(const uint32_t*)prev == 0xaa1d03fd)))
    return YES;
  pool_add(held);
  return NO;
}

id objc_autoreleaseReturnValue(id obj) {
  if (!obj)
    return obj;
  return prepare_return(obj, __builtin_return_address(0));
}

id objc_retainAutoreleaseReturnValue(id obj) {
  if (!obj)
    return obj;
  return prepare_return(objc_retain(obj), __builtin_return_address(0));
}

id objc_retainAutoreleasedReturnValue(id obj) {
  return accept_return(obj, __builtin_return_address(0), 1) ? obj : objc_retain(obj);
}

id objc_claimAutoreleasedReturnValue(id obj) {
  return accept_return(obj, __builtin_return_address(0), 0) ? obj : objc_retain(obj);
}

id objc_unsafeClaimAutoreleasedReturnValue(id obj) {
  if (accept_return(obj, __builtin_return_address(0), 1))
    objc_release(obj);
  return obj;
}
#else
id objc_retainAutoreleasedReturnValue(id obj);
id objc_unsafeClaimAutoreleasedReturnValue(id obj);

static void handoff_to_pool(struct return_handoff* h) {
  (void)h;
}

__attribute__((noinline)) static int caller_accepts(const uint8_t* ra) {
#if defined(__x86_64__)
  uint32_t w;
  memcpy(&w, ra, 4);
  if (w != 0xe8c78948) // movq %rax, %rdi; callq
    return 0;
  int32_t rel;
  memcpy(&rel, ra + 4, 4);
  const uint8_t* stub = ra + 8 + rel;
  if (stub[0] != 0xff || stub[1] != 0x25) // jmpq *slot(%rip)
    return 0;
  memcpy(&rel, stub + 2, 4);
  const void* const* slot = (const void* const*)(stub + 6 + rel);
  return *slot == (const void*)objc_retainAutoreleasedReturnValue ||
         *slot == (const void*)objc_unsafeClaimAutoreleasedReturnValue;
#else
  (void)ra;
  return 0;
#endif
}

id objc_autoreleaseReturnValue(id obj) {
  if (obj && caller_accepts(__builtin_return_address(0))) {
    handoff()->plus1 = 1;
    return obj;
  }
  return objc_autorelease(obj);
}

id objc_retainAutoreleaseReturnValue(id obj) {
  if (obj && caller_accepts(__builtin_return_address(0)))
    return obj;
  return objc_autorelease(objc_retain(obj));
}

static int take_plus1(void) {
  struct return_handoff* h = handoff();
  int r = h->plus1;
  h->plus1 = 0;
  return r;
}

id objc_retainAutoreleasedReturnValue(id obj) {
  return take_plus1() ? obj : objc_retain(obj);
}

id objc_claimAutoreleasedReturnValue(id obj) {
  return take_plus1() ? obj : objc_retain(obj);
}

id objc_unsafeClaimAutoreleasedReturnValue(id obj) {
  if (take_plus1())
    objc_release(obj);
  return obj;
}
#endif

void objc_storeStrong(id* location, id obj) {
  id old = *location;
  objc_retain(obj);
  *location = obj;
  objc_release(old);
}

extern void* _Block_copy(const void*);
extern void _Block_release(const void*);

id objc_retainBlock(id block) {
  return (id)_Block_copy(block);
}

id _objc_rootAllocWithZone(Class cls, void* zone) {
  (void)zone;
  return class_createInstance(cls, 0);
}

static int class_has_default_alloc(Class cls) {
  return !nsobject_imps() || (lookup_imp(cls->isa, SEL_alloc) == nsobject.alloc &&
                              lookup_imp(cls->isa, SEL_allocWithZone) == nsobject.allocWithZone);
}

// +[NSObject alloc]: as in objc4, a class with its own +allocWithZone: (a class cluster) gets that message.
id _objc_rootAlloc(Class cls) {
  if (!nsobject_imps() || lookup_imp(cls->isa, SEL_allocWithZone) == nsobject.allocWithZone)
    return class_createInstance(cls, 0);
  return ((id(*)(Class, SEL, void*))objc_msgSend)(cls, SEL_allocWithZone, NULL);
}

static void ensure_initialized(Class cls) {
  lock_runtime();
  realize_class(cls);
  unlock_runtime();
  initialize_class(cls);
}

id objc_alloc(Class cls) {
  if (!cls)
    return nil;
  ensure_initialized(cls);
  if (class_has_default_alloc(cls))
    return class_createInstance(cls, 0);
  return ((id(*)(Class, SEL))objc_msgSend)(cls, SEL_alloc);
}

id objc_allocWithZone(Class cls) {
  if (!cls)
    return nil;
  ensure_initialized(cls);
  if (class_has_default_alloc(cls))
    return class_createInstance(cls, 0);
  return ((id(*)(Class, SEL, void*))objc_msgSend)(cls, SEL_allocWithZone, NULL);
}

id objc_alloc_init(Class cls) {
  id obj = objc_alloc(cls);
  return obj ? ((id(*)(id, SEL))objc_msgSend)(obj, SEL_init) : nil;
}

id objc_opt_new(Class cls) {
  if (!cls)
    return nil;
  return ((id(*)(Class, SEL))objc_msgSend)(cls, SEL_new);
}

id objc_opt_self(id obj) {
  return obj;
}

Class objc_opt_class(id obj) {
  if (!obj)
    return Nil;
  if (class_isMetaClass(obj->isa))
    return (Class)obj;
  return obj->isa;
}

BOOL objc_opt_isKindOfClass(id obj, Class other) {
  if (!obj)
    return NO;
  return ((BOOL(*)(id, SEL, Class))objc_msgSend)(obj, SEL_isKindOfClass, other);
}

BOOL objc_opt_respondsToSelector(id obj, SEL sel) {
  if (!obj)
    return NO;
  return ((BOOL(*)(id, SEL, SEL))objc_msgSend)(obj, SEL_respondsToSelector, sel);
}

// --- Autorelease pools --------------------------------------------------------------------------------------------
// One stack of objects per thread; a pool token is the depth of the stack at objc_autoreleasePoolPush plus one.
struct pool_stack {
  id* objs;
  size_t n, cap;
  struct return_handoff handoff;
};

static pthread_key_t pool_key;
static pthread_once_t pool_once = PTHREAD_ONCE_INIT;

static void pool_thread_exit(void* p) {
  struct pool_stack* s = p;
  while (s->n)
    objc_release(s->objs[--s->n]);
  free(s->objs);
  free(s);
}

static void pool_key_init(void) {
  pthread_key_create(&pool_key, pool_thread_exit);
}

static struct pool_stack* pool_stack(void) {
  pthread_once(&pool_once, pool_key_init);
  struct pool_stack* s = pthread_getspecific(pool_key);
  if (!s) {
    s = calloc(1, sizeof *s);
    pthread_setspecific(pool_key, s);
  }
  return s;
}

static id pool_add(id obj) {
  struct pool_stack* s = pool_stack();
  if (s->n == s->cap) {
    s->cap = s->cap ? s->cap * 2 : 256;
    s->objs = realloc(s->objs, s->cap * sizeof(id));
  }
  s->objs[s->n++] = obj;
  return obj;
}

id _objc_rootAutorelease(id obj) {
  return pool_add(obj);
}

static struct return_handoff* handoff(void) {
  return &pool_stack()->handoff;
}

// The pool marker is a nil entry, so that the stack also shows where each pool begins.
void* objc_autoreleasePoolPush(void) {
  handoff_to_pool(handoff());
  pool_add(nil);
  return (void*)(uintptr_t)pool_stack()->n;
}

void objc_autoreleasePoolPop(void* token) {
  struct pool_stack* s = pool_stack();
  size_t depth = (uintptr_t)token;
  if (!depth || depth > s->n)
    return;
  while (s->n >= depth) {
    id obj = s->objs[--s->n];
    if (obj)
      objc_release(obj);
  }
}

void _objc_autoreleasePoolPrint(void) {
  struct pool_stack* s = pool_stack();
  fprintf(stderr, "objc[%d]: %zu autorelease pool entries\n", (int)getpid(), s->n);
}

// --- Weak references ----------------------------------------------------------------------------------------------
// object -> struct weak_refs, the addresses of the __weak variables that point to it.
struct weak_refs {
  id** locs;
  size_t n, cap;
};

static struct ptrmap weak_table;

static void weak_register(id obj, id* loc) {
  uintptr_t* p = pm_find(&weak_table, (uintptr_t)obj);
  struct weak_refs* w;
  if (p) {
    w = (struct weak_refs*)*p;
  } else {
    w = calloc(1, sizeof *w);
    pm_put(&weak_table, (uintptr_t)obj, (uintptr_t)w);
  }
  if (w->n == w->cap) {
    w->cap = w->cap ? w->cap * 2 : 4;
    w->locs = realloc(w->locs, w->cap * sizeof(id*));
  }
  w->locs[w->n++] = loc;
}

static void weak_unregister(id obj, id* loc) {
  uintptr_t* p = pm_find(&weak_table, (uintptr_t)obj);
  if (!p)
    return;
  struct weak_refs* w = (struct weak_refs*)*p;
  for (size_t i = 0; i < w->n; i++)
    if (w->locs[i] == loc) {
      w->locs[i] = w->locs[--w->n];
      break;
    }
  if (!w->n) {
    pm_del(&weak_table, (uintptr_t)obj);
    free(w->locs);
    free(w);
  }
}

static void weak_clear(id obj) {
  lock_recursive(&weak_lock);
  uintptr_t* p = pm_find(&weak_table, (uintptr_t)obj);
  if (p) {
    struct weak_refs* w = (struct weak_refs*)*p;
    for (size_t i = 0; i < w->n; i++)
      if (*w->locs[i] == obj)
        *w->locs[i] = nil;
    pm_del(&weak_table, (uintptr_t)obj);
    free(w->locs);
    free(w);
  }
  pthread_mutex_unlock(&weak_lock);
}

static int deallocating(id obj) {
  pthread_mutex_lock(&rr_lock);
  uintptr_t* p = pm_find(&refcounts, (uintptr_t)obj);
  int r = p && (*p & RC_DEALLOCATING);
  pthread_mutex_unlock(&rr_lock);
  return r;
}

id objc_storeWeak(id* location, id obj) {
  // As in objc4, a class with its own allowsWeakReference is asked. The lookups take runtime_lock, so they come before
  // weak_lock; the caller holds the object.
  if (obj && nsobject_imps()) {
    IMP ask = lookup_imp(obj->isa, SEL_allowsWeakReference);
    if (ask && ask != nsobject.allowsWeakReference && !((BOOL(*)(id, SEL))ask)(obj, SEL_allowsWeakReference))
      obj = nil;
  }
  lock_recursive(&weak_lock);
  id old = *location;
  if (old)
    weak_unregister(old, location);
  if (obj && deallocating(obj))
    obj = nil;
  if (obj)
    weak_register(obj, location);
  *location = obj;
  pthread_mutex_unlock(&weak_lock);
  return obj;
}

id objc_initWeak(id* location, id obj) {
  *location = nil;
  return objc_storeWeak(location, obj);
}

id objc_initWeakOrNil(id* location, id obj) {
  return objc_initWeak(location, obj);
}

id objc_storeWeakOrNil(id* location, id obj) {
  return objc_storeWeak(location, obj);
}

void objc_destroyWeak(id* location) {
  objc_storeWeak(location, nil);
}

// The object is retained under weak_lock, so that it cannot be freed in between. As in objc4, a class that
// overrides retainWeakReference or _tryRetain is asked; one that only overrides retain gets retain.
id objc_loadWeakRetained(id* location) {
  for (;;) {
    lock_recursive(&weak_lock);
    id obj = *location;
    Class cls = obj ? obj->isa : Nil;
    pthread_mutex_unlock(&weak_lock);
    if (!obj)
      return nil;
    // The lookups take runtime_lock, so they are done without weak_lock.
    int plain = class_has_default_rr(cls);
    IMP ask = NULL;
    if (nsobject_imps() && (lookup_imp(cls, SEL_retainWeakReference) != nsobject.retainWeakReference ||
                            lookup_imp(cls, SEL_tryRetain) != nsobject.tryRetain))
      ask = lookup_imp(cls, SEL_retainWeakReference);
    lock_recursive(&weak_lock);
    if (*location != obj || obj->isa != cls) {
      pthread_mutex_unlock(&weak_lock);
      continue;
    }
    BOOL retained;
    if (ask) {
      retained = ((BOOL(*)(id, SEL))ask)(obj, SEL_retainWeakReference);
    } else if (plain) {
      retained = _objc_rootTryRetain(obj);
    } else {
      retained = !deallocating(obj);
      if (retained)
        objc_retain(obj);
    }
    pthread_mutex_unlock(&weak_lock);
    return retained ? obj : nil;
  }
}

id objc_loadWeak(id* location) {
  return objc_autorelease(objc_loadWeakRetained(location));
}

void objc_copyWeak(id* to, id* from) {
  id obj = objc_loadWeakRetained(from);
  objc_initWeak(to, obj);
  objc_release(obj);
}

void objc_moveWeak(id* to, id* from) {
  objc_copyWeak(to, from);
  objc_destroyWeak(from);
}

// --- Associated objects -------------------------------------------------------------------------------------------
struct assoc {
  struct assoc* next;
  const void* key;
  id value;
  uintptr_t policy;
};

static struct ptrmap assoc_table;

enum { ASSOC_GETTER_RETAIN = 0x100 }; // set in OBJC_ASSOCIATION_RETAIN and OBJC_ASSOCIATION_COPY

static id assoc_acquire(id value, uintptr_t policy) {
  if ((policy & 3) == 3)
    return ((id(*)(id, SEL))objc_msgSend)(value, SEL_copy);
  if (policy & 1)
    return objc_retain(value);
  return value;
}

void objc_setAssociatedObject(id obj, const void* key, id value, uintptr_t policy) {
  if (!obj)
    return;
  id nv = value ? assoc_acquire(value, policy) : nil;
  id old = nil;
  uintptr_t old_policy = 0;
  lock_recursive(&assoc_lock);
  uintptr_t* p = pm_find(&assoc_table, (uintptr_t)obj);
  struct assoc** pp = p ? (struct assoc**)p : NULL;
  struct assoc* a = pp ? *pp : NULL;
  for (; a && a->key != key; a = a->next)
    ;
  if (a) {
    old = a->value;
    old_policy = a->policy;
    a->value = nv;
    a->policy = policy;
  } else if (value) {
    a = calloc(1, sizeof *a);
    a->key = key;
    a->value = nv;
    a->policy = policy;
    a->next = p ? (struct assoc*)*p : NULL;
    pm_put(&assoc_table, (uintptr_t)obj, (uintptr_t)a);
  }
  pthread_mutex_unlock(&assoc_lock);
  if (old && (old_policy & 1))
    objc_release(old);
}

id objc_getAssociatedObject(id obj, const void* key) {
  if (!obj)
    return nil;
  lock_recursive(&assoc_lock);
  uintptr_t* p = pm_find(&assoc_table, (uintptr_t)obj);
  struct assoc* a = p ? (struct assoc*)*p : NULL;
  for (; a && a->key != key; a = a->next)
    ;
  id v = a ? a->value : nil;
  // As objc4: an atomic getter retains the value before the lock is released, so that another thread cannot free
  // it first. A nonatomic one returns it as it is.
  int retain = v && (a->policy & ASSOC_GETTER_RETAIN);
  if (retain)
    objc_retain(v);
  pthread_mutex_unlock(&assoc_lock);
  if (retain)
    objc_autorelease(v);
  return v;
}

static void assoc_remove(id obj) {
  lock_recursive(&assoc_lock);
  uintptr_t* p = pm_find(&assoc_table, (uintptr_t)obj);
  struct assoc* a = p ? (struct assoc*)*p : NULL;
  if (p)
    pm_del(&assoc_table, (uintptr_t)obj);
  pthread_mutex_unlock(&assoc_lock);
  while (a) {
    struct assoc* next = a->next;
    if (a->value && (a->policy & 1))
      objc_release(a->value);
    free(a);
    a = next;
  }
}

void objc_removeAssociatedObjects(id obj) {
  if (obj)
    assoc_remove(obj);
}

// --- @synchronized ----------------------------------------------------------------------------------------------
struct sync_data {
  struct sync_data* next;
  id obj;
  pthread_mutex_t mutex;
  int users;
};

static struct sync_data* sync_list;
static pthread_mutex_t sync_lock = PTHREAD_MUTEX_INITIALIZER;

static void init_sync_mutex(struct sync_data* d) {
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a);
  pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&d->mutex, &a);
}

static struct sync_data* sync_get(id obj, int create) {
  pthread_mutex_lock(&sync_lock);
  struct sync_data* d = sync_list;
  for (; d && d->obj != obj; d = d->next)
    ;
  if (!d && create) {
    d = calloc(1, sizeof *d);
    init_sync_mutex(d);
    d->obj = obj;
    d->next = sync_list;
    sync_list = d;
  }
  if (d && create)
    d->users++;
  pthread_mutex_unlock(&sync_lock);
  return d;
}

int objc_sync_enter(id obj) {
  if (!obj)
    return 0;
  struct sync_data* d = sync_get(obj, 1);
  pthread_mutex_lock(&d->mutex);
  return 0;
}

int objc_sync_exit(id obj) {
  if (!obj)
    return 0;
  struct sync_data* d = sync_get(obj, 0);
  if (!d)
    return -1; // OBJC_SYNC_NOT_OWNING_THREAD_ERROR
  if (pthread_mutex_unlock(&d->mutex))
    return -1;
  pthread_mutex_lock(&sync_lock);
  d->users--;
  pthread_mutex_unlock(&sync_lock);
  return 0;
}

// --- Properties ---------------------------------------------------------------------------------------------------
// Atomic properties take one of a few locks chosen by the address of the instance variable. As in objc4, objects,
// structs and C++ objects have locks of their own: a C++ copy function may use atomic properties of the other kinds.
#define PROP_LOCKS 8
#define PROP_LOCKS_INIT {PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER, \
                         PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER, \
                         PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER}
enum { PROP_CPP, PROP_OBJECT, PROP_STRUCT, PROP_KINDS }; // in the order in which a thread may take them
static pthread_mutex_t prop_locks[PROP_KINDS][PROP_LOCKS] = {PROP_LOCKS_INIT, PROP_LOCKS_INIT, PROP_LOCKS_INIT};

static pthread_mutex_t* prop_lock(int kind, const void* p) {
  return &prop_locks[kind][((uintptr_t)p >> 4) & 7];
}

// The locks of both sides of a copy: one side is the instance variable, the other a variable of the caller, and
// the getter and the setter of a property have them the other way round. As in objc4, in the order of the array.
static void lock_props(int kind, const void* a, const void* b, int on) {
  pthread_mutex_t* x = prop_lock(kind, a);
  pthread_mutex_t* y = prop_lock(kind, b);
  if (x > y) {
    pthread_mutex_t* t = x;
    x = y;
    y = t;
  }
  if (on) {
    pthread_mutex_lock(x);
    if (y != x)
      pthread_mutex_lock(y);
  } else {
    if (y != x)
      pthread_mutex_unlock(y);
    pthread_mutex_unlock(x);
  }
}

id objc_getProperty(id self, SEL _cmd, ptrdiff_t offset, BOOL atomic) {
  (void)_cmd;
  if (offset == 0)
    return (id)object_getClass(self);
  id* slot = (id*)((char*)self + offset);
  if (!atomic)
    return *slot;
  pthread_mutex_t* l = prop_lock(PROP_OBJECT, slot);
  pthread_mutex_lock(l);
  id v = objc_retain(*slot);
  pthread_mutex_unlock(l);
  return objc_autoreleaseReturnValue(v);
}

static void set_property(id self, ptrdiff_t offset, id value, BOOL atomic, int copy) {
  id* slot = (id*)((char*)self + offset);
  if (copy == 1)
    value = ((id(*)(id, SEL))objc_msgSend)(value, SEL_copy);
  else if (copy == 2)
    value = ((id(*)(id, SEL))objc_msgSend)(value, SEL_mutableCopy);
  else
    value = objc_retain(value);
  id old;
  if (atomic) {
    pthread_mutex_t* l = prop_lock(PROP_OBJECT, slot);
    pthread_mutex_lock(l);
    old = *slot;
    *slot = value;
    pthread_mutex_unlock(l);
  } else {
    old = *slot;
    *slot = value;
  }
  objc_release(old);
}

void objc_setProperty(id self, SEL _cmd, ptrdiff_t offset, id value, BOOL atomic, signed char copy) {
  (void)_cmd;
  set_property(self, offset, value, atomic, copy == 0 ? 0 : copy == 2 ? 2 : 1);
}

void objc_setProperty_atomic(id self, SEL _cmd, id value, ptrdiff_t offset) {
  (void)_cmd;
  set_property(self, offset, value, YES, 0);
}

void objc_setProperty_nonatomic(id self, SEL _cmd, id value, ptrdiff_t offset) {
  (void)_cmd;
  set_property(self, offset, value, NO, 0);
}

void objc_setProperty_atomic_copy(id self, SEL _cmd, id value, ptrdiff_t offset) {
  (void)_cmd;
  set_property(self, offset, value, YES, 1);
}

void objc_setProperty_nonatomic_copy(id self, SEL _cmd, id value, ptrdiff_t offset) {
  (void)_cmd;
  set_property(self, offset, value, NO, 1);
}

void objc_copyStruct(void* dest, const void* src, ptrdiff_t size, BOOL atomic, BOOL hasStrong) {
  (void)hasStrong;
  if (atomic) {
    lock_props(PROP_STRUCT, src, dest, 1);
    memmove(dest, src, size);
    lock_props(PROP_STRUCT, src, dest, 0);
  } else {
    memmove(dest, src, size);
  }
}

void objc_copyCppObjectAtomic(void* dest, const void* src, void (*copy)(void*, const void*)) {
  lock_props(PROP_CPP, src, dest, 1);
  copy(dest, src);
  lock_props(PROP_CPP, src, dest, 0);
}

// for-in over a collection that changes: Foundation raises an exception; without Foundation the program ends.
static void (*mutation_handler)(id);

void objc_setEnumerationMutationHandler(void (*handler)(id)) {
  __atomic_store_n(&mutation_handler, handler, __ATOMIC_RELEASE);
}

void objc_enumerationMutation(id obj) {
  void (*handler)(id) = __atomic_load_n(&mutation_handler, __ATOMIC_ACQUIRE);
  if (handler) {
    handler(obj);
    return;
  }
  _objc_fatal("collection %p was mutated while being enumerated", (void*)obj);
}

// --- Methods ------------------------------------------------------------------------------------------------------
Method class_getInstanceMethod(Class cls, SEL sel) {
  if (!cls || !sel)
    return NULL;
  lock_runtime();
  realize_class(cls);
  struct objc_method* m = find_method(cls, sel);
  unlock_runtime();
  if (!m && resolve_method(nil, cls, sel)) {
    lock_runtime();
    m = find_method(cls, sel);
    unlock_runtime();
  }
  return (Method)m;
}

Method class_getClassMethod(Class cls, SEL sel) {
  return cls ? class_getInstanceMethod(cls->isa, sel) : NULL;
}

BOOL class_respondsToSelector(Class cls, SEL sel) {
  if (!cls || !sel)
    return NO;
  if (lookup_imp(cls, sel))
    return YES;
  return resolve_method(nil, cls, sel);
}

BOOL class_addMethod(Class cls, SEL name, IMP imp, const char* types) {
  if (!cls)
    return NO;
  lock_runtime();
  realize_class(cls);
  struct class_info* ci = class_info(cls);
  BOOL ok = mt_get(&ci->methods, name) == NULL;
  if (ok) {
    struct objc_method* m = calloc(1, sizeof *m);
    m->name = name;
    m->types = types ? strdup(types) : NULL;
    m->imp = imp;
    mt_put(&ci->methods, m);
    method_generation++;
  }
  unlock_runtime();
  return ok;
}

IMP class_replaceMethod(Class cls, SEL name, IMP imp, const char* types) {
  if (!cls)
    return NULL;
  lock_runtime();
  realize_class(cls);
  struct objc_method* m = mt_get(&class_info(cls)->methods, name);
  IMP old = NULL;
  if (m) {
    old = m->imp;
    m->imp = imp;
    method_generation++;
  } else {
    class_addMethod(cls, name, imp, types);
  }
  unlock_runtime();
  return old;
}

SEL method_getName(Method m) {
  return m ? ((struct objc_method*)m)->name : NULL;
}

IMP method_getImplementation(Method m) {
  return m ? ((struct objc_method*)m)->imp : NULL;
}

const char* method_getTypeEncoding(Method m) {
  return m ? ((struct objc_method*)m)->types : NULL;
}

IMP method_setImplementation(Method m, IMP imp) {
  if (!m)
    return NULL;
  lock_runtime();
  IMP old = ((struct objc_method*)m)->imp;
  ((struct objc_method*)m)->imp = imp;
  method_generation++;
  unlock_runtime();
  return old;
}

void method_exchangeImplementations(Method a, Method b) {
  if (!a || !b)
    return;
  lock_runtime();
  IMP t = ((struct objc_method*)a)->imp;
  ((struct objc_method*)a)->imp = ((struct objc_method*)b)->imp;
  ((struct objc_method*)b)->imp = t;
  method_generation++;
  unlock_runtime();
}

Method* class_copyMethodList(Class cls, unsigned int* out) {
  if (out)
    *out = 0;
  if (!cls)
    return NULL;
  lock_runtime();
  realize_class(cls);
  struct class_info* ci = class_info(cls);
  Method* list = calloc(ci->methods.used + 1, sizeof(Method));
  unsigned n = 0;
  for (size_t i = 0; i < ci->methods.cap; i++)
    if (ci->methods.slots[i])
      list[n++] = (Method)ci->methods.slots[i];
  unlock_runtime();
  if (out)
    *out = n;
  return list;
}

// --- Protocols ----------------------------------------------------------------------------------------------------
Protocol* objc_getProtocol(const char* name) {
  lock_runtime();
  void** p = sm_slot(&protocol_names, name, 0);
  Protocol* r = p ? *p : NULL;
  unlock_runtime();
  return r;
}

const char* protocol_getName(Protocol* p) {
  return p ? ((struct protocol*)p)->mangled_name : "nil";
}

BOOL protocol_conformsToProtocol(Protocol* p, Protocol* other) {
  if (!p || !other)
    return NO;
  struct protocol* pr = (struct protocol*)p;
  if (!strcmp(pr->mangled_name, ((struct protocol*)other)->mangled_name))
    return YES;
  if (pr->protocols)
    for (uintptr_t i = 0; i < pr->protocols->count; i++)
      if (protocol_conformsToProtocol(pr->protocols->list[i], other))
        return YES;
  return NO;
}

BOOL protocol_isEqual(Protocol* a, Protocol* b) {
  return a == b || (a && b && !strcmp(protocol_getName(a), protocol_getName(b)));
}

BOOL class_conformsToProtocol(Class cls, Protocol* proto) {
  if (!cls || !proto)
    return NO;
  lock_runtime();
  realize_class(cls);
  struct class_info* ci = class_info(cls);
  BOOL r = NO;
  for (size_t i = 0; i < ci->nprotocols && !r; i++)
    for (uintptr_t j = 0; j < ci->protocols[i]->count && !r; j++)
      r = protocol_conformsToProtocol(ci->protocols[i]->list[j], proto);
  unlock_runtime();
  return r;
}

// --- Classes made at run time -------------------------------------------------------------------------------------
Class objc_allocateClassPair(Class superclass, const char* name, size_t extra) {
  if (objc_getClass(name))
    return Nil;
  Class cls = calloc(1, sizeof(struct objc_class) + extra);
  Class meta = calloc(1, sizeof(struct objc_class) + extra);
  uint32_t size = superclass ? (uint32_t)class_getInstanceSize(superclass) : sizeof(void*);
  cls->isa = meta;
  cls->superclass = superclass;
  cls->cache[0] = _objc_empty_cache;
  // bits is a signed pointer on arm64e and an integer elsewhere; + 0 drops the qualifier.
  cls->bits = (__typeof__(cls->bits + 0))new_ro(name, superclass ? 0 : RO_ROOT, size);
  meta->isa = superclass ? superclass->isa->isa : cls;
  meta->superclass = superclass ? superclass->isa : cls;
  meta->cache[0] = _objc_empty_cache;
  meta->bits = (__typeof__(meta->bits + 0))new_ro(name, RO_META | (superclass ? 0 : RO_ROOT), sizeof(struct objc_class));
  return cls;
}

void objc_registerClassPair(Class cls) {
  lock_runtime();
  realize_class(cls);
  unlock_runtime();
}

// The value that the C library's dladdr-based tools show for the runtime image.
const char* class_getImageName(Class cls) {
  Dl_info info;
  return cls && dladdr(cls, &info) ? info.dli_fname : NULL;
}

// --- imp_implementationWithBlock -------------------------------------------------------------------------------
// A fixed pool of trampolines (objc-msg-*.S); trampoline i calls the block in slot i.
#define BLOCK_TRAMPOLINES 512
#if defined(__x86_64__)
#define TRAMPOLINE_SIZE 16
#else
#define TRAMPOLINE_SIZE 32
#endif
extern char _mrun_objc_block_trampolines[];
void* _mrun_objc_block_table[BLOCK_TRAMPOLINES];
static pthread_mutex_t block_imp_lock = PTHREAD_MUTEX_INITIALIZER;

IMP imp_implementationWithBlock(id block) {
  void* copy = _Block_copy(block);
  pthread_mutex_lock(&block_imp_lock);
  for (int i = 0; i < BLOCK_TRAMPOLINES; i++)
    if (!_mrun_objc_block_table[i]) {
      _mrun_objc_block_table[i] = copy;
      pthread_mutex_unlock(&block_imp_lock);
      return (IMP)MRUN_SIGN_FUNCTION((void*)(_mrun_objc_block_trampolines + i * TRAMPOLINE_SIZE));
    }
  pthread_mutex_unlock(&block_imp_lock);
  _objc_fatal("imp_implementationWithBlock: all %d trampolines are in use", BLOCK_TRAMPOLINES);
}

static int trampoline_index(IMP imp) {
  uintptr_t off = MRUN_FUNCTION_ADDRESS(imp) - (uintptr_t)_mrun_objc_block_trampolines;
  if (MRUN_FUNCTION_ADDRESS(imp) < (uintptr_t)_mrun_objc_block_trampolines || off % TRAMPOLINE_SIZE ||
      off / TRAMPOLINE_SIZE >= BLOCK_TRAMPOLINES)
    return -1;
  return (int)(off / TRAMPOLINE_SIZE);
}

id imp_getBlock(IMP imp) {
  int i = trampoline_index(imp);
  return i < 0 ? nil : (id)_mrun_objc_block_table[i];
}

BOOL imp_removeBlock(IMP imp) {
  int i = trampoline_index(imp);
  if (i < 0 || !_mrun_objc_block_table[i])
    return NO;
  pthread_mutex_lock(&block_imp_lock);
  void* b = _mrun_objc_block_table[i];
  _mrun_objc_block_table[i] = NULL;
  pthread_mutex_unlock(&block_imp_lock);
  _Block_release(b);
  return YES;
}

// --- Properties and instance variables of classes ------------------------------------------------------------------
struct property {
  const char* name;
  const char* attributes;
};

struct property_list {
  uint32_t entsize_and_flags;
  uint32_t count;
};

static const struct property* property_at(const struct property_list* l, uint32_t i) {
  return (const struct property*)((const char*)(l + 1) + i * l->entsize_and_flags);
}

// The property lists of a class: those of its categories, the latest first, then its own. List i, or NULL.
static const struct property_list* class_property_list(Class cls, size_t i) {
  struct class_info* ci = class_info(cls);
  size_t n = ci ? ci->nproperties : 0;
  return i < n ? ci->properties[n - 1 - i] : i == n ? class_ro(cls)->base_properties : NULL;
}

static size_t class_property_lists(Class cls) {
  struct class_info* ci = class_info(cls);
  return (ci ? ci->nproperties : 0) + 1;
}

// The properties that the class itself and its categories declare.
const struct property** class_copyPropertyList(Class cls, unsigned int* out) {
  if (out)
    *out = 0;
  if (!cls)
    return NULL;
  lock_runtime();
  realize_class(cls);
  uint32_t n = 0;
  for (size_t j = 0; j < class_property_lists(cls); j++) {
    const struct property_list* l = class_property_list(cls, j);
    n += l ? l->count : 0;
  }
  const struct property** r = n ? calloc(n + 1, sizeof *r) : NULL;
  uint32_t k = 0;
  for (size_t j = 0; r && j < class_property_lists(cls); j++) {
    const struct property_list* l = class_property_list(cls, j);
    for (uint32_t i = 0; l && i < l->count; i++)
      r[k++] = property_at(l, i);
  }
  unlock_runtime();
  if (out)
    *out = n;
  return r;
}

const struct property* class_getProperty(Class cls, const char* name) {
  const struct property* found = NULL;
  if (!name)
    return NULL;
  lock_runtime();
  for (; cls && !found; cls = cls->superclass) {
    realize_class(cls);
    for (size_t j = 0; !found && j < class_property_lists(cls); j++) {
      const struct property_list* l = class_property_list(cls, j);
      for (uint32_t i = 0; !found && l && i < l->count; i++)
        if (!strcmp(property_at(l, i)->name, name))
          found = property_at(l, i);
    }
  }
  unlock_runtime();
  return found;
}

const char* property_getName(const struct property* p) {
  return p ? p->name : "";
}

const char* property_getAttributes(const struct property* p) {
  return p ? p->attributes : NULL;
}

// The attributes are "T<type>,<letter><value>,...", each named by its first character.
char* property_copyAttributeValue(const struct property* p, const char* name) {
  if (!p || !name || !*name || name[1])
    return NULL;
  for (const char* a = p->attributes; *a;) {
    const char* end = a + 1;
    for (int quoted = 0; *end && (quoted || *end != ','); end++)
      if (*end == '"')
        quoted = !quoted;
    if (*a == *name)
      return strndup(a + 1, end - a - 1);
    a = *end ? end + 1 : end;
  }
  return NULL;
}

static const struct ivar* ivar_at(const struct ivar_list* l, uint32_t i) {
  return (const struct ivar*)((const char*)(l + 1) + i * (l->entsize_and_flags & ~3u));
}

const struct ivar** class_copyIvarList(Class cls, unsigned int* out) {
  if (out)
    *out = 0;
  if (!cls)
    return NULL;
  const struct ivar_list* l = class_ro(cls)->ivars;
  if (!l || !l->count)
    return NULL;
  const struct ivar** r = calloc(l->count + 1, sizeof *r);
  unsigned n = 0;
  for (uint32_t i = 0; i < l->count; i++)
    if (ivar_at(l, i)->offset) // not an anonymous bit field
      r[n++] = ivar_at(l, i);
  if (out)
    *out = n;
  return r;
}

const struct ivar* class_getInstanceVariable(Class cls, const char* name) {
  if (!cls || !name)
    return NULL;
  lock_runtime();
  realize_class(cls); // which moves the offsets behind a superclass that has grown
  unlock_runtime();
  for (; cls; cls = cls->superclass) {
    const struct ivar_list* l = class_ro(cls)->ivars;
    for (uint32_t i = 0; l && i < l->count; i++)
      if (ivar_at(l, i)->offset && ivar_at(l, i)->name && !strcmp(ivar_at(l, i)->name, name))
        return ivar_at(l, i);
  }
  return NULL;
}

const char* ivar_getName(const struct ivar* iv) {
  return iv ? iv->name : NULL;
}

const char* ivar_getTypeEncoding(const struct ivar* iv) {
  return iv ? iv->type : NULL;
}

ptrdiff_t ivar_getOffset(const struct ivar* iv) {
  return iv ? *iv->offset : 0;
}

// The ivar layouts of class_ro are bytes of two nibbles: skip that many words, then that many words belong to the
// layout. ARC layouts start at the class's own instance variables.
static int layout_has(const uint8_t* layout, size_t word) {
  size_t index = 0;
  for (; layout && *layout; layout++) {
    index += *layout >> 4;
    if (word < index)
      return 0;
    index += *layout & 0xf;
    if (word < index)
      return 1;
  }
  return 0;
}

static size_t layout_start(Class cls) {
  return (class_info(cls)->instance_start + sizeof(void*) - 1) & ~(sizeof(void*) - 1);
}

enum { IVAR_PLAIN, IVAR_STRONG, IVAR_WEAK };

// How the class that declares the instance variable owns it.
static int ivar_ownership(Class cls, const struct ivar* iv) {
  for (; cls; cls = cls->superclass) {
    const struct ivar_list* l = class_ro(cls)->ivars;
    if (!l || (const char*)iv < (const char*)(l + 1) || iv >= ivar_at(l, l->count))
      continue;
    size_t offset = *iv->offset, start = layout_start(cls);
    if (offset < start)
      return IVAR_PLAIN;
    size_t word = (offset - start) / sizeof(void*);
    return layout_has(class_ro(cls)->ivar_layout, word)        ? IVAR_STRONG
           : layout_has(class_ro(cls)->weak_ivar_layout, word) ? IVAR_WEAK
                                                               : IVAR_PLAIN;
  }
  return IVAR_PLAIN;
}

id object_getIvar(id obj, const struct ivar* iv) {
  if (!obj || !iv)
    return nil;
  id* slot = (id*)((char*)obj + *iv->offset);
  return ivar_ownership(obj->isa, iv) == IVAR_WEAK ? objc_loadWeak(slot) : *slot;
}

void object_setIvar(id obj, const struct ivar* iv, id value) {
  if (!obj || !iv)
    return;
  id* slot = (id*)((char*)obj + *iv->offset);
  switch (ivar_ownership(obj->isa, iv)) {
    case IVAR_STRONG:
      objc_storeStrong(slot, value);
      break;
    case IVAR_WEAK:
      objc_storeWeak(slot, value);
      break;
    default:
      *slot = value;
  }
}

// The bytes that class_createInstance allocated behind the instance variables.
void* object_getIndexedIvars(id obj) {
  if (!obj)
    return NULL;
  return (char*)obj + class_getInstanceSize(obj->isa);
}

id object_copy(id obj, size_t size) {
  if (!obj)
    return nil;
  size_t min = class_getInstanceSize(obj->isa);
  if (size < min)
    size = min;
  id copy = calloc(1, size);
  if (!copy)
    return nil;
  // The bytes are copied, also those of C++ members and behind the instance variables. Then the copy takes its own
  // references for the strong and weak variables of ARC.
  memcpy((void*)copy, obj, size);
  copy->isa = obj->isa; // signed for its address on arm64e
  for (Class c = obj->isa; c; c = c->superclass) {
    const uint8_t* layouts[2] = {class_ro(c)->ivar_layout, class_ro(c)->weak_ivar_layout};
    size_t end = class_info(c)->instance_size;
    for (size_t offset = layout_start(c); offset + sizeof(id) <= end && offset + sizeof(id) <= size;
         offset += sizeof(id)) {
      size_t word = (offset - layout_start(c)) / sizeof(id);
      id* slot = (id*)((char*)copy + offset);
      if (layout_has(layouts[0], word)) {
        objc_retain(*slot);
      } else if (layout_has(layouts[1], word)) {
        id value = objc_loadWeakRetained((id*)((char*)obj + offset));
        *slot = nil;
        objc_storeWeak(slot, value);
        objc_release(value);
      }
    }
  }
  return copy;
}

// --- Changes to classes ----------------------------------------------------------------------------------------------
// Whether cls is super or a subclass of it.
static int is_subclass(Class cls, Class super) {
  for (; cls; cls = cls->superclass)
    if (cls == super)
      return 1;
  return 0;
}

// A new superclass with larger instances: possible while neither cls nor a subclass has instance variables of its
// own (their offsets would have to move) or an instance of the runtime (it could not grow). Foundation does this
// with its bridged classes, whose objects CoreFoundation makes.
static int grow_instances(Class cls, size_t size, int commit) {
  for (size_t i = 0; i < class_names.cap; i++) {
    Class c = class_names.keys[i] ? class_names.vals[i] : Nil;
    if (!c || c == cls || !is_subclass(c, cls))
      continue;
    const struct ivar_list* l = class_ro(c)->ivars;
    if ((l && l->count) || (class_info(c) && (class_info(c)->flags & CI_INSTANTIATED)))
      return 0;
    if (commit && class_info(c))
      class_info(c)->instance_size = class_info(c)->instance_start = size;
  }
  const struct ivar_list* l = class_ro(cls)->ivars;
  if ((l && l->count) || (class_info(cls)->flags & CI_INSTANTIATED))
    return 0;
  if (commit)
    class_info(cls)->instance_size = class_info(cls)->instance_start = size;
  return 1;
}

Class class_setSuperclass(Class cls, Class super) {
  if (!cls || !super)
    return Nil;
  lock_runtime();
  realize_class(cls);
  realize_class(super);
  Class old = cls->superclass;
  int ok = old && !is_subclass(super, cls);
  if (ok && class_getInstanceSize(super) > class_getInstanceSize(old)) {
    size_t size = class_getInstanceSize(super);
    ok = grow_instances(cls, size, 0) && grow_instances(cls, size, 1);
  }
  if (ok) {
    cls->superclass = super;
    cls->isa->superclass = super->isa;
    method_generation++;
  } else {
    fprintf(stderr, "objc[%d]: class_setSuperclass: the layout of %s does not allow the superclass %s, nothing changed\n",
            (int)getpid(), class_getName(cls), class_getName(super));
  }
  unlock_runtime();
  return old;
}

// A class pair in storage of the caller: cls and meta are zeroed memory of the size of a class.
Class objc_initializeClassPair(Class superclass, const char* name, Class cls, Class meta) {
  if (objc_getClass(name))
    return Nil;
  uint32_t size = superclass ? (uint32_t)class_getInstanceSize(superclass) : sizeof(void*);
  cls->isa = meta;
  cls->superclass = superclass;
  cls->cache[0] = _objc_empty_cache;
  cls->bits = (__typeof__(cls->bits + 0))new_ro(name, superclass ? 0 : RO_ROOT, size);
  meta->isa = superclass ? superclass->isa->isa : cls;
  meta->superclass = superclass ? superclass->isa : cls;
  meta->cache[0] = _objc_empty_cache;
  meta->bits = (__typeof__(meta->bits + 0))new_ro(name, RO_META | (superclass ? 0 : RO_ROOT), sizeof(struct objc_class));
  return cls;
}

// A sibling of cls with a copy of its methods; the two share the instance variables and, as in objc4, the metaclass.
Class objc_duplicateClass(Class cls, const char* name, size_t extra) {
  if (!cls)
    return Nil;
  lock_runtime();
  if (objc_getClass(name)) {
    unlock_runtime();
    return Nil;
  }
  realize_class(cls);
  Class copy = calloc(1, sizeof(struct objc_class) + extra);
  struct class_ro* ro = malloc(sizeof *ro);
  *ro = *class_ro(cls);
  ro->name = strdup(name);
  struct class_info* ci = calloc(1, sizeof *ci);
  struct class_info* from = class_info(cls);
  ci->cls = copy;
  ci->name = ro->name;
  ci->instance_size = from->instance_size;
  ci->flags = from->flags & (CI_INITIALIZED | CI_ROOT);
  for (size_t i = 0; i < from->methods.cap; i++)
    if (from->methods.slots[i]) {
      struct objc_method* m = malloc(sizeof *m);
      *m = *from->methods.slots[i];
      mt_put(&ci->methods, m);
    }
  cache_cxx_methods(ci);
  for (size_t i = 0; i < from->nprotocols; i++)
    add_protocols(ci, from->protocols[i]);
  for (size_t i = 0; i < from->nproperties; i++)
    add_properties(ci, from->properties[i]);
  ci->instance_start = from->instance_start;
  copy->isa = cls->isa;
  copy->superclass = cls->superclass;
  copy->cache[0] = ci;
  copy->bits = (__typeof__(copy->bits + 0))ro;
  *sm_slot(&class_names, ro->name, 1) = copy;
  method_generation++;
  unlock_runtime();
  return copy;
}

// There are no future classes: every class of the loaded images is known before an initializer runs. A name that
// no image has gets an empty subclass of NSObject.
Class objc_getFutureClass(const char* name) {
  lock_runtime();
  Class cls = objc_getClass(name);
  if (!cls) {
    cls = objc_allocateClassPair(objc_getClass("NSObject"), name, 0);
    if (cls)
      objc_registerClassPair(cls);
  }
  unlock_runtime();
  return cls;
}

BOOL _class_isFutureClass(Class cls) {
  (void)cls;
  return NO;
}

BOOL class_addProtocol(Class cls, Protocol* proto) {
  if (!cls || !proto)
    return NO;
  lock_runtime();
  BOOL add = !class_conformsToProtocol(cls, proto);
  if (add) {
    struct protocol_list* l = malloc(sizeof *l + sizeof(Protocol*));
    l->count = 1;
    l->list[0] = proto;
    realize_class(cls);
    add_protocols(class_info(cls), l);
  }
  unlock_runtime();
  return add;
}

// --- Method and protocol descriptions --------------------------------------------------------------------------------
// The end of the type at t in a type encoding (without the offset digits that follow it in a method's types).
static const char* skip_type(const char* t) {
  while (*t && strchr("rnNoORVA", *t))
    t++;
  switch (*t) {
    case 0:
      return t;
    case '^':
    case 'j': // _Complex
      return skip_type(t + 1);
    case '{':
    case '(':
    case '[': {
      int depth = 0;
      for (int quoted = 0; *t; t++) {
        if (*t == '"')
          quoted = !quoted;
        else if (!quoted && (*t == '{' || *t == '(' || *t == '['))
          depth++;
        else if (!quoted && (*t == '}' || *t == ')' || *t == ']') && !--depth)
          return t + 1;
      }
      return t;
    }
    case 'b':
      for (t++; *t >= '0' && *t <= '9'; t++)
        ;
      return t;
    case '@':
      t++;
      if (*t == '?')
        return t + 1;
      if (*t == '"')
        for (t++; *t && *t++ != '"';)
          ;
      return t;
    default:
      return t + 1;
  }
}

static const char* skip_offset(const char* t) {
  if (*t == '+' || *t == '-')
    t++;
  while (*t >= '0' && *t <= '9')
    t++;
  return t;
}

// The type number n of a method's types: 0 is the result, 1 self, 2 _cmd. NULL past the last one.
static const char* method_type(Method m, unsigned n) {
  const char* t = method_getTypeEncoding(m);
  while (t && *t && n--)
    t = skip_offset(skip_type(t));
  return t && *t ? t : NULL;
}

unsigned int method_getNumberOfArguments(Method m) {
  unsigned n = 0;
  while (method_type(m, n + 1))
    n++;
  return n;
}

static void copy_type(const char* t, char* dst, size_t len) {
  if (!dst || !len)
    return;
  size_t n = t ? (size_t)(skip_type(t) - t) : 0;
  memset(dst, 0, len);
  memcpy(dst, t, n < len ? n : len - 1);
}

void method_getReturnType(Method m, char* dst, size_t len) {
  copy_type(method_type(m, 0), dst, len);
}

void method_getArgumentType(Method m, unsigned int i, char* dst, size_t len) {
  copy_type(method_type(m, i + 1), dst, len);
}

char* method_copyReturnType(Method m) {
  const char* t = method_type(m, 0);
  return t ? strndup(t, skip_type(t) - t) : NULL;
}

char* method_copyArgumentType(Method m, unsigned int i) {
  const char* t = method_type(m, i + 1);
  return t ? strndup(t, skip_type(t) - t) : NULL;
}

struct method_description {
  SEL name;
  char* types;
};

struct method_description* method_getDescription(Method m) {
  return (struct method_description*)m; // the two first fields of struct objc_method
}

static const struct method_list* protocol_list_of(struct protocol* p, BOOL required, BOOL instance) {
  if (required)
    return instance ? p->instance_methods : p->class_methods;
  return instance ? p->optional_instance_methods : p->optional_class_methods;
}

// Method i of a method list, in either format.
static struct method_description method_list_at(const struct method_list* l, uint32_t i) {
  const char* p = (const char*)(l + 1) + i * (l->entsize_and_flags & ~METHOD_LIST_FLAG_MASK);
  struct method_description d;
  if (l->entsize_and_flags & METHOD_LIST_SMALL) {
    const int32_t* rel = (const int32_t*)p;
    d.name = sel_registerName(*(const char**)(p + rel[0]));
    d.types = rel[1] ? (char*)(p + 4 + rel[1]) : NULL;
  } else {
    const struct objc_method* big = (const struct objc_method*)p;
    d.name = sel_registerName((const char*)big->name);
    d.types = (char*)big->types;
  }
  return d;
}

struct method_description* protocol_copyMethodDescriptionList(Protocol* proto, BOOL required, BOOL instance,
                                                              unsigned int* out) {
  const struct method_list* l = proto ? protocol_list_of((struct protocol*)proto, required, instance) : NULL;
  uint32_t n = l ? l->count : 0;
  if (out)
    *out = n;
  if (!n)
    return NULL;
  struct method_description* r = calloc(n + 1, sizeof *r);
  for (uint32_t i = 0; i < n; i++)
    r[i] = method_list_at(l, i);
  return r;
}

struct method_description protocol_getMethodDescription(Protocol* proto, SEL sel, BOOL required, BOOL instance) {
  struct method_description none = {NULL, NULL};
  if (!proto)
    return none;
  struct protocol* p = (struct protocol*)proto;
  const struct method_list* l = protocol_list_of(p, required, instance);
  for (uint32_t i = 0; l && i < l->count; i++) {
    struct method_description d = method_list_at(l, i);
    if (d.name == sel)
      return d;
  }
  for (uintptr_t i = 0; p->protocols && i < p->protocols->count; i++) {
    struct method_description d = protocol_getMethodDescription(p->protocols->list[i], sel, required, instance);
    if (d.name)
      return d;
  }
  return none;
}

// The encodings with the class names of object types. A protocol has them in one array for its four method lists:
// required instance, required class, optional instance, optional class.
const char* _protocol_getMethodTypeEncoding(Protocol* proto, SEL sel, BOOL required, BOOL instance) {
  if (!proto)
    return NULL;
  struct protocol* p = (struct protocol*)proto;
  uint32_t index = 0;
  for (int k = 0; k < 4; k++) {
    int req = k < 2, inst = !(k & 1);
    const struct method_list* l = protocol_list_of(p, req, inst);
    if (req == !!required && inst == !!instance) {
      for (uint32_t i = 0; l && i < l->count; i++) {
        struct method_description d = method_list_at(l, i);
        if (d.name != sel)
          continue;
        if (p->size >= offsetof(struct protocol, extended_method_types) + sizeof(char**) && p->extended_method_types)
          return p->extended_method_types[index + i];
        return d.types;
      }
      break;
    }
    index += l ? l->count : 0;
  }
  for (uintptr_t i = 0; p->protocols && i < p->protocols->count; i++) {
    const char* types = _protocol_getMethodTypeEncoding(p->protocols->list[i], sel, required, instance);
    if (types)
      return types;
  }
  return NULL;
}

Protocol** protocol_copyProtocolList(Protocol* proto, unsigned int* out) {
  struct protocol_list* l = proto ? ((struct protocol*)proto)->protocols : NULL;
  if (out)
    *out = l ? (unsigned)l->count : 0;
  if (!l || !l->count)
    return NULL;
  Protocol** r = calloc(l->count + 1, sizeof *r);
  for (uintptr_t i = 0; i < l->count; i++)
    r[i] = remap_protocol(l->list[i]);
  return r;
}

// --- Images of classes -----------------------------------------------------------------------------------------------
const char** objc_copyImageNames(unsigned int* out) {
  uint32_t n = _dyld_image_count();
  const char** r = calloc(n + 1, sizeof *r);
  unsigned k = 0;
  for (uint32_t i = 0; i < n; i++) {
    size_t count;
    if (image_section(_dyld_get_image_header(i), _dyld_get_image_vmaddr_slide(i), "__objc_imageinfo", &count, 1))
      r[k++] = _dyld_get_image_name(i);
  }
  if (out)
    *out = k;
  return r;
}

const char** objc_copyClassNamesForImage(const char* image, unsigned int* out) {
  if (out)
    *out = 0;
  for (uint32_t i = 0; image && i < _dyld_image_count(); i++) {
    if (strcmp(_dyld_get_image_name(i), image))
      continue;
    size_t n;
    Class* classes = image_section(_dyld_get_image_header(i), _dyld_get_image_vmaddr_slide(i), "__objc_classlist",
                                   &n, sizeof(Class));
    const char** r = calloc(n + 1, sizeof *r);
    for (size_t j = 0; j < n; j++)
      r[j] = class_getName(classes[j]);
    if (out)
      *out = (unsigned)n;
    return r;
  }
  return NULL;
}

// --- Entry points of NSObject that other root classes use ------------------------------------------------------------
uintptr_t _objc_rootHash(id obj) {
  return (uintptr_t)obj;
}

void* _objc_rootZone(id obj) {
  (void)obj;
  return NULL;
}

void* _objc_autoreleasePoolPush(void) {
  return objc_autoreleasePoolPush();
}

void _objc_autoreleasePoolPop(void* token) {
  objc_autoreleasePoolPop(token);
}

// --- fork ---------------------------------------------------------------------------------------------------------
// Only the calling thread exists in the child, so fork takes every lock, as objc4 does. A thread that holds one of
// them may take a later one, never an earlier one: load_lock is held around +load, the property locks around retain
// methods and C++ copy functions, assoc_lock and weak_lock around retain methods (they send messages, which takes
// runtime_lock). The others are held around no other lock (block_imp_lock, sync_lock, init_lock, rr_lock).
static void fork_prepare(void) {
  lock_recursive(&load_lock);
  for (int i = 0; i < PROP_KINDS * PROP_LOCKS; i++)
    pthread_mutex_lock(&prop_locks[0][i]);
  lock_recursive(&assoc_lock);
  lock_recursive(&weak_lock);
  pthread_mutex_lock(&init_lock);
  pthread_mutex_lock(&sync_lock);
  lock_runtime();
  pthread_mutex_lock(&block_imp_lock);
  pthread_mutex_lock(&rr_lock);
}

static void fork_release(void) {
  pthread_mutex_unlock(&rr_lock);
  pthread_mutex_unlock(&block_imp_lock);
  unlock_runtime();
  pthread_mutex_unlock(&sync_lock);
  pthread_mutex_unlock(&init_lock);
  pthread_mutex_unlock(&weak_lock);
  pthread_mutex_unlock(&assoc_lock);
  for (int i = PROP_KINDS * PROP_LOCKS - 1; i >= 0; i--)
    pthread_mutex_unlock(&prop_locks[0][i]);
  pthread_mutex_unlock(&load_lock);
}

static void fork_child(void) {
  pthread_cond_init(&init_cond, NULL); // its waiters do not exist here
  // A +initialize of another thread never ends here. macOS 26 ends the child when it uses that class.
  for (struct class_info* ci = initializing; ci; ci = ci->next_initializing)
    if (!pthread_equal(ci->initializing_thread, pthread_self()))
      __atomic_fetch_or(&ci->flags, CI_INITIALIZE_LOST, __ATOMIC_RELAXED);
  // As on macOS 26, no other thread holds @synchronized any more.
  for (struct sync_data* d = sync_list; d; d = d->next)
    if (pthread_mutex_trylock(&d->mutex))
      init_sync_mutex(d);
    else
      pthread_mutex_unlock(&d->mutex);
  fork_release();
}

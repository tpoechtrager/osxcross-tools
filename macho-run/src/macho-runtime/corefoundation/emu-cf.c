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

// --- Mach ports for the run loop (emu-cf-mach.h) -----------------------------------------------------------------
// A port is a slot in a table; its name is the slot number plus 0x1000. A receive port holds at most one message
// (the run loop creates its ports with a queue limit of 1 and sends only empty messages to wake a thread). A timer
// port of mk_timer has a deadline in mach_absolute_time units and receives a message when it passes. A port set
// collects ports; mach_msg on a set receives from any member. One mutex and condition variable serve all ports.

enum { PORT_FREE, PORT_RECEIVE, PORT_SET, PORT_TIMER };
enum { NPORTS = 4096, PORT_BASE = 0x1000 };

struct emu_port {
  int kind;
  int pending;            // a message is queued
  mach_msg_id_t id;       // its msgh_id
  mach_port_name_t set;   // the set the port is in, or 0
  uint64_t deadline;      // PORT_TIMER: armed until this time, 0 if not armed
};

// A dispatch timer source of the run loop: its handler runs once its deadline (absolute time) has passed, in the
// thread that waits in mach_msg at that moment.
struct emu_source {
  struct emu_source* next;
  uint64_t deadline;      // 0: not armed
  int resumed, cancelled;
  dispatch_block_t handler, cancel_handler;
#ifdef EMU_CF_DARLING
  int extra_refs;
  void* context;
  dispatch_function_t handler_f, cancel_handler_f;
  int running;        // handler calls in progress, under port_lock
  int cancel_pending; // cancelled while running: finished by the last handler call
#endif
};

static struct emu_port ports[NPORTS];
static struct emu_source* sources;
static pthread_mutex_t port_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t port_cond = PTHREAD_COND_INITIALIZER;

static struct emu_port* port_get(mach_port_name_t name) {
  if (name < PORT_BASE || name >= PORT_BASE + NPORTS || ports[name - PORT_BASE].kind == PORT_FREE)
    return NULL;
  return &ports[name - PORT_BASE];
}

static kern_return_t port_new(int kind, mach_port_name_t* name) {
  pthread_mutex_lock(&port_lock);
  for (int i = 0; i < NPORTS; i++)
    if (ports[i].kind == PORT_FREE) {
      memset(&ports[i], 0, sizeof ports[i]);
      ports[i].kind = kind;
      *name = PORT_BASE + i;
      pthread_mutex_unlock(&port_lock);
      return KERN_SUCCESS;
    }
  pthread_mutex_unlock(&port_lock);
  return KERN_NO_SPACE;
}

static kern_return_t port_free(mach_port_name_t name) {
  pthread_mutex_lock(&port_lock);
  struct emu_port* p = port_get(name);
  if (p) {
    if (p->kind == PORT_SET)
      for (int i = 0; i < NPORTS; i++)
        if (ports[i].set == name)
          ports[i].set = 0;
    p->kind = PORT_FREE;
  }
  pthread_mutex_unlock(&port_lock);
  return p ? KERN_SUCCESS : KERN_INVALID_NAME;
}

kern_return_t emu_cf_mach_port_construct(ipc_space_t task, mach_port_options_ptr_t options, mach_port_context_t context,
                                         mach_port_name_t* name) {
  (void)task;
  (void)options;
  (void)context;
  return port_new(PORT_RECEIVE, name);
}

kern_return_t emu_cf_mach_port_destruct(ipc_space_t task, mach_port_name_t name, mach_port_delta_t srdelta,
                                        mach_port_context_t guard) {
  (void)task;
  (void)srdelta;
  (void)guard;
  return port_free(name);
}

kern_return_t emu_cf_mach_port_allocate(ipc_space_t task, mach_port_right_t right, mach_port_name_t* name) {
  (void)task;
  return port_new(right == MACH_PORT_RIGHT_PORT_SET ? PORT_SET : PORT_RECEIVE, name);
}

kern_return_t emu_cf_mach_port_insert_member(ipc_space_t task, mach_port_name_t name, mach_port_name_t set) {
  (void)task;
  pthread_mutex_lock(&port_lock);
  struct emu_port* p = port_get(name);
  struct emu_port* s = port_get(set);
  kern_return_t r = KERN_INVALID_NAME;
  if (p && s && s->kind == PORT_SET) {
    p->set = set;
    r = KERN_SUCCESS;
    pthread_cond_broadcast(&port_cond);
  }
  pthread_mutex_unlock(&port_lock);
  return r;
}

kern_return_t emu_cf_mach_port_extract_member(ipc_space_t task, mach_port_name_t name, mach_port_name_t set) {
  (void)task;
  pthread_mutex_lock(&port_lock);
  struct emu_port* p = port_get(name);
  kern_return_t r = KERN_INVALID_NAME;
  if (p && p->set == set) {
    p->set = 0;
    r = KERN_SUCCESS;
  }
  pthread_mutex_unlock(&port_lock);
  return r;
}

kern_return_t emu_cf_mach_port_mod_refs(ipc_space_t task, mach_port_name_t name, mach_port_right_t right,
                                        mach_port_delta_t delta) {
  (void)task;
  (void)right;
  return delta < 0 ? port_free(name) : KERN_SUCCESS;
}

kern_return_t emu_cf_mach_port_type(ipc_space_t task, mach_port_name_t name, mach_port_type_t* type) {
  (void)task;
  pthread_mutex_lock(&port_lock);
  struct emu_port* p = port_get(name);
  if (p)
    *type = p->kind == PORT_SET ? MACH_PORT_TYPE_PORT_SET : MACH_PORT_TYPE_RECEIVE | MACH_PORT_TYPE_SEND;
  pthread_mutex_unlock(&port_lock);
  return p ? KERN_SUCCESS : KERN_INVALID_NAME;
}

#ifdef EMU_CF_DARLING
// The other port calls of Darling's CFRunLoop.c. A receive port has its send right and takes one message.
kern_return_t emu_cf_mach_port_insert_right(ipc_space_t task, mach_port_name_t name, mach_port_t poly,
                                            mach_msg_type_name_t type) {
  return port_get(name) ? KERN_SUCCESS : KERN_INVALID_NAME;
}

kern_return_t emu_cf_mach_port_set_attributes(ipc_space_t task, mach_port_name_t name, mach_port_flavor_t flavor,
                                              mach_port_info_t info, mach_msg_type_number_t count) {
  return KERN_SUCCESS;
}

kern_return_t emu_cf_mach_port_destroy(ipc_space_t task, mach_port_name_t name) {
  return port_free(name);
}

kern_return_t emu_cf_mach_port_deallocate(ipc_space_t task, mach_port_name_t name) {
  return KERN_SUCCESS;
}
#endif

mach_port_name_t emu_cf_mk_timer_create(void) {
  mach_port_name_t name = MACH_PORT_NULL;
  port_new(PORT_TIMER, &name);
  return name;
}

kern_return_t emu_cf_mk_timer_destroy(mach_port_name_t name) {
  return port_free(name);
}

kern_return_t emu_cf_mk_timer_arm(mach_port_name_t name, uint64_t when) {
  pthread_mutex_lock(&port_lock);
  struct emu_port* p = port_get(name);
  if (p && p->kind == PORT_TIMER) {
    p->deadline = when ? when : 1;
    p->pending = 0;
    pthread_cond_broadcast(&port_cond);
  }
  pthread_mutex_unlock(&port_lock);
  return p ? KERN_SUCCESS : KERN_INVALID_NAME;
}

kern_return_t emu_cf_mk_timer_cancel(mach_port_name_t name, void* result_time) {
  pthread_mutex_lock(&port_lock);
  struct emu_port* p = port_get(name);
  if (p) {
    if (result_time)
      *(uint64_t*)result_time = p->deadline;
    p->deadline = 0;
    p->pending = 0;
  }
  pthread_mutex_unlock(&port_lock);
  return p ? KERN_SUCCESS : KERN_INVALID_NAME;
}

// The message waiting on the port `name` (a port or a set), or NULL. Fires timers whose deadline has passed.
static struct emu_port* port_ready(mach_port_name_t name, uint64_t now, uint64_t* next) {
  struct emu_port* found = NULL;
  for (int i = 0; i < NPORTS; i++) {
    struct emu_port* p = &ports[i];
    if (p->kind == PORT_FREE || p->kind == PORT_SET || (PORT_BASE + i != name && p->set != name))
      continue;
    if (p->kind == PORT_TIMER && p->deadline) {
      if (p->deadline <= now) {
        p->deadline = 0;
        p->pending = 1;
        p->id = 0;
      } else if (p->deadline < *next) {
        *next = p->deadline;
      }
    }
    if (p->pending && !found)
      found = p;
  }
  return found;
}

static uint64_t abs_to_ns(uint64_t t) {
  static mach_timebase_info_data_t tb;
  if (!tb.denom)
    mach_timebase_info(&tb);
  return t / tb.denom * tb.numer + t % tb.denom * tb.numer / tb.denom;
}

static uint64_t ns_to_abs(uint64_t ns) {
  static mach_timebase_info_data_t tb;
  if (!tb.denom)
    mach_timebase_info(&tb);
  return ns / tb.numer * tb.denom + ns % tb.numer * tb.denom / tb.numer;
}

// Runs the handlers of the dispatch timer sources whose deadline has passed. Called with port_lock held; drops it
// while a handler runs.
#ifdef EMU_CF_DARLING
void emu_cf_dispatch_release(dispatch_object_t object);

// What follows the cancellation of a source. As in libdispatch, only after its handler has returned: the cancel
// handler frees the context that the handler uses.
static void source_finish(struct emu_source* s) {
  if (s->handler)
    Block_release(s->handler);
  if (s->cancel_handler) {
    s->cancel_handler();
    Block_release(s->cancel_handler);
  }
  if (s->cancel_handler_f)
    s->cancel_handler_f(s->context); // may release the source
}
#endif

static void run_sources(uint64_t now, uint64_t* next) {
  for (;;) {
    struct emu_source* s;
    for (s = sources; s; s = s->next) {
      if (!s->resumed || s->cancelled || !s->deadline)
        continue;
      if (s->deadline <= now)
        break;
      if (s->deadline < *next)
        *next = s->deadline;
    }
    if (!s)
      return;
    s->deadline = 0; // the run loop's sources fire once (interval DISPATCH_TIME_FOREVER)
    dispatch_block_t h = s->handler;
#ifdef EMU_CF_DARLING
    // The source can be that of another thread's run loop, which may cancel and release it meanwhile.
    dispatch_function_t f = s->handler_f;
    void* context = s->context;
    s->running++;
    __atomic_fetch_add(&s->extra_refs, 1, __ATOMIC_ACQ_REL);
    pthread_mutex_unlock(&port_lock);
    if (h)
      h();
    if (f)
      f(context);
    pthread_mutex_lock(&port_lock);
    int finish = !--s->running && s->cancel_pending;
    pthread_mutex_unlock(&port_lock);
    if (finish)
      source_finish(s);
    emu_cf_dispatch_release((dispatch_object_t){._ds = (void*)s});
    pthread_mutex_lock(&port_lock);
#else
    pthread_mutex_unlock(&port_lock);
    if (h)
      h();
    pthread_mutex_lock(&port_lock);
#endif
  }
}

mach_msg_return_t emu_cf_mach_msg(mach_msg_header_t* msg, mach_msg_option_t option, mach_msg_size_t send_size,
                                  mach_msg_size_t rcv_size, mach_port_name_t rcv_name, mach_msg_timeout_t timeout,
                                  mach_port_name_t notify) {
  (void)send_size;
  (void)notify;
  if (option & MACH_SEND_MSG) {
    pthread_mutex_lock(&port_lock);
    struct emu_port* p = port_get(msg->msgh_remote_port);
    mach_msg_return_t r = MACH_SEND_INVALID_DEST;
    if (p && p->kind != PORT_SET) {
      // A full queue (limit 1) with a zero send timeout gives MACH_SEND_TIMED_OUT; the run loop ignores it, a
      // wakeup is already queued.
      r = p->pending ? MACH_SEND_TIMED_OUT : MACH_MSG_SUCCESS;
      p->pending = 1;
      p->id = msg->msgh_id;
      pthread_cond_broadcast(&port_cond);
    }
    pthread_mutex_unlock(&port_lock);
    if (r != MACH_MSG_SUCCESS || !(option & MACH_RCV_MSG))
      return r;
  }
  if (!(option & MACH_RCV_MSG))
    return MACH_MSG_SUCCESS;
  if (rcv_size < sizeof(mach_msg_header_t))
    return MACH_RCV_TOO_LARGE;
  uint64_t end = UINT64_MAX;
  if (option & MACH_RCV_TIMEOUT)
    end = mach_absolute_time() + ns_to_abs((uint64_t)timeout * 1000000);
  pthread_mutex_lock(&port_lock);
  for (;;) {
    if (!port_get(rcv_name)) {
      pthread_mutex_unlock(&port_lock);
      return MACH_RCV_INVALID_NAME;
    }
    uint64_t now = mach_absolute_time(), next = end;
    run_sources(now, &next);
    struct emu_port* p = port_ready(rcv_name, now, &next);
    if (p) {
      p->pending = 0;
      memset(msg, 0, sizeof *msg);
      msg->msgh_size = sizeof *msg;
      msg->msgh_local_port = PORT_BASE + (mach_port_name_t)(p - ports);
      msg->msgh_id = p->id;
      pthread_mutex_unlock(&port_lock);
      return MACH_MSG_SUCCESS;
    }
    if (now >= end) {
      pthread_mutex_unlock(&port_lock);
      return MACH_RCV_TIMED_OUT;
    }
    if (next == UINT64_MAX) {
      pthread_cond_wait(&port_cond, &port_lock);
    } else {
      struct timespec ts;
      clock_gettime(CLOCK_REALTIME, &ts);
      uint64_t ns = abs_to_ns(next - now);
      ts.tv_sec += ns / 1000000000;
      ts.tv_nsec += ns % 1000000000;
      if (ts.tv_nsec >= 1000000000) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000;
      }
      pthread_cond_timedwait(&port_cond, &port_lock, &ts);
    }
  }
}

voucher_mach_msg_state_t emu_cf_voucher_mach_msg_adopt(mach_msg_header_t* msg) {
  (void)msg;
  return VOUCHER_MACH_MSG_STATE_UNCHANGED;
}

void emu_cf_voucher_mach_msg_revert(voucher_mach_msg_state_t state) {
  (void)state;
}

// The main queue of the runtime's dispatch does not hand work to a run loop.
mach_port_t emu_cf_dispatch_get_main_queue_port_4CF(void) {
  return MACH_PORT_NULL;
}

void emu_cf_dispatch_main_queue_callback_4CF(void* msg) {
  (void)msg;
}

dispatch_source_t emu_cf_dispatch_source_create(dispatch_source_type_t type, uintptr_t handle, uintptr_t mask,
                                                dispatch_queue_t queue) {
  (void)type;
  (void)handle;
  (void)mask;
  (void)queue;
  struct emu_source* s = calloc(1, sizeof *s);
  pthread_mutex_lock(&port_lock);
  s->next = sources;
  sources = s;
  pthread_mutex_unlock(&port_lock);
  return (dispatch_source_t)(void*)s;
}

void emu_cf_dispatch_source_set_timer(dispatch_source_t source, dispatch_time_t start, uint64_t interval,
                                      uint64_t leeway) {
  (void)interval;
  (void)leeway;
  struct emu_source* s = (struct emu_source*)(void*)source;
  uint64_t when;
  if (start == DISPATCH_TIME_FOREVER) {
    when = 0;
  } else if ((int64_t)start < 0) {
    // dispatch_walltime: -(nanoseconds since 1970)
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    int64_t wall = -(int64_t)start;
    int64_t now = (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
    when = mach_absolute_time() + (wall > now ? ns_to_abs((uint64_t)(wall - now)) : 0);
  } else {
    // dispatch_time(DISPATCH_TIME_NOW or 1, ns): mach_absolute_time units
    when = start ? start : 1;
  }
  pthread_mutex_lock(&port_lock);
  s->deadline = when;
  pthread_cond_broadcast(&port_cond);
  pthread_mutex_unlock(&port_lock);
}

void emu_cf_dispatch_source_set_event_handler(dispatch_source_t source, dispatch_block_t handler) {
  struct emu_source* s = (struct emu_source*)(void*)source;
  s->handler = handler ? Block_copy(handler) : NULL;
}

void emu_cf_dispatch_source_set_cancel_handler(dispatch_source_t source, dispatch_block_t handler) {
  struct emu_source* s = (struct emu_source*)(void*)source;
  s->cancel_handler = handler ? Block_copy(handler) : NULL;
}

void emu_cf_dispatch_resume(dispatch_object_t object) {
  struct emu_source* s = (struct emu_source*)(void*)object._ds;
  pthread_mutex_lock(&port_lock);
  s->resumed = 1;
  pthread_cond_broadcast(&port_cond);
  pthread_mutex_unlock(&port_lock);
}

// The run loop cancels its timeout source when it returns, then releases it. The sources are not objects of
// libdispatch, whose dispatch_release would crash on them.
void emu_cf_dispatch_source_cancel(dispatch_source_t source) {
  struct emu_source* s = (struct emu_source*)(void*)source;
  pthread_mutex_lock(&port_lock);
  s->cancelled = 1;
  for (struct emu_source** pp = &sources; *pp; pp = &(*pp)->next)
    if (*pp == s) {
      *pp = s->next;
      break;
    }
#ifdef EMU_CF_DARLING
  int running = s->running;
  s->cancel_pending = running != 0;
  pthread_mutex_unlock(&port_lock);
  if (!running)
    source_finish(s);
#else
  pthread_mutex_unlock(&port_lock);
  if (s->cancel_handler) {
    s->cancel_handler();
    Block_release(s->cancel_handler);
  }
  if (s->handler)
    Block_release(s->handler);
#endif
}

void emu_cf_dispatch_release(dispatch_object_t object) {
#ifdef EMU_CF_DARLING
  struct emu_source* s = (struct emu_source*)(void*)object._ds;
  if (__atomic_fetch_sub(&s->extra_refs, 1, __ATOMIC_ACQ_REL) > 0)
    return;
#endif
  free(object._ds);
}

#ifdef EMU_CF_DARLING
// The other calls of Darling's CFRunLoop.c on its timeout source.
void emu_cf_dispatch_retain(dispatch_object_t object) {
  __atomic_fetch_add(&((struct emu_source*)(void*)object._ds)->extra_refs, 1, __ATOMIC_ACQ_REL);
}

void emu_cf_dispatch_set_context(dispatch_object_t object, void* context) {
  ((struct emu_source*)(void*)object._ds)->context = context;
}

void emu_cf_dispatch_source_set_event_handler_f(dispatch_source_t source, dispatch_function_t handler) {
  ((struct emu_source*)(void*)source)->handler_f = handler;
}

void emu_cf_dispatch_source_set_cancel_handler_f(dispatch_source_t source, dispatch_function_t handler) {
  ((struct emu_source*)(void*)source)->cancel_handler_f = handler;
}
#endif

// --- CFMachPort ------------------------------------------------------------------------------------------------------
// CFMachPort.c is not part of swift-corelibs-foundation. The runtime table names its class; there are no instances.
#ifndef EMU_CF_DARLING
static CFStringRef emu_machport_copy_description(CFTypeRef cf) {
  (void)cf;
  return NULL;
}

const CFRuntimeClass __CFMachPortClass = {
    0, "CFMachPort", NULL, NULL, NULL, NULL, NULL, NULL, emu_machport_copy_description,
};
#endif

EXPORT void __CFMachMessageCheckForAndDestroyUnsentMessage(kern_return_t kr, mach_msg_header_t* msg) {
  (void)kr;
  (void)msg;
}

// --- Functions of the Swift build that CoreFoundation for Darwin uses -------------------------------------------
#ifndef EMU_CF_DARLING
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
typedef struct mach_header_64 emu_mh;
typedef struct segment_command_64 emu_seg;
typedef struct section_64 emu_sect;
#define EMU_LC_SEG LC_SEGMENT_64
#else
typedef struct mach_header emu_mh;
typedef struct segment_command emu_seg;
typedef struct section emu_sect;
#define EMU_LC_SEG LC_SEGMENT
#endif

static const emu_seg* find_seg(const emu_mh* mh, const char* segname) {
  const struct load_command* lc = (const struct load_command*)(mh + 1);
  for (uint32_t i = 0; i < mh->ncmds; i++, lc = (const struct load_command*)((const char*)lc + lc->cmdsize))
    if (lc->cmd == EMU_LC_SEG && !strncmp(((const emu_seg*)lc)->segname, segname, 16))
      return (const emu_seg*)lc;
  return NULL;
}

#ifdef __LP64__
const struct section_64* getsectbynamefromheader_64(const struct mach_header_64* mh, const char* segname,
                                                    const char* sectname) {
#else
const struct section* getsectbynamefromheader(const struct mach_header* mh, const char* segname, const char* sectname) {
#endif
  const emu_seg* seg = find_seg(mh, segname);
  if (!seg)
    return NULL;
  const emu_sect* s = (const emu_sect*)(seg + 1);
  for (uint32_t i = 0; i < seg->nsects; i++)
    if (!strncmp(s[i].sectname, sectname, 16))
      return &s[i];
  return NULL;
}

const emu_seg* getsegbyname(const char* segname) {
  return find_seg((const emu_mh*)_dyld_get_image_header(0), segname);
}

const struct mach_header* _NSGetMachExecuteHeader(void) {
  return _dyld_get_image_header(0);
}

// The runtime keeps no argc and argv for libraries; CoreFoundation then has no arguments of the process.
static int emu_argc;
static char* emu_argv[1];
static char** emu_argvp = emu_argv;

int* _NSGetArgc(void) {
  return &emu_argc;
}

char*** _NSGetArgv(void) {
  return &emu_argvp;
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

int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void)) {
  (void)prepare;
  (void)parent;
  (void)child;
  return 0;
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
static pthread_t emu_main_thread;

pthread_t pthread_main_thread_np(void) {
  if (!emu_main_thread && pthread_main_np())
    emu_main_thread = pthread_self();
  return emu_main_thread;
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

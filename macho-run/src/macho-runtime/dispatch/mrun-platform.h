/* Included first (-include) into every file of libdispatch. The C library of macho-run has Darwin's headers but not
   Darwin's kernel: no pthread workqueues, no private SPI, and Mach ports only inside the library
   (libc/mach/mach-ipc.c), which the kqueue of kevent-local.c knows. libdispatch is therefore built as for a generic
   Unix, without HAVE_MACH: the system headers are included here with __APPLE__, then __APPLE__ and TARGET_OS_MAC are
   taken away, so that libdispatch takes its portable code paths (an internal thread pool, kevent, futexes). */
#include <TargetConditionals.h>
#include <Availability.h>
#include <sys/types.h>
#include <sys/cdefs.h>
#include <sys/param.h>
#include <sys/event.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/sysctl.h>
#include <sys/queue.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <inttypes.h>
#include <assert.h>
#include <search.h>
#include <time.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <mach/port.h>
#include <Block.h>
#include "darwin-compat.h"
#ifndef __cplusplus
/* The key of libdispatch comes from the fixed slots, not from the keys of the program (pthread-stubs.c). */
extern int mrun_private_key_create(pthread_key_t*, void (*)(void*));
#define pthread_key_create mrun_private_key_create
/* A worker thread is announced to the hook of pthread_introspection_hook_install in its own way (pthread-stubs.c). */
extern int mrun_worker_create(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
#define pthread_create mrun_worker_create
#endif
#include "../include/mrun-objc.h"
#if __has_include(<sys/kdebug.h>)
#include <sys/kdebug.h>
#endif
#undef DBG_BSD_MEMSTAT

/* Filters and flags of Darwin's kevent that need the kernel's workloops and knotes. */
#undef EV_UDATA_SPECIFIC
#undef EV_SET_QOS
#undef NOTE_LEEWAY
#undef NOTE_CRITICAL
#undef NOTE_BACKGROUND

/* Older SDKs (iPhoneOS 4.2 and 11.4) lack these. */
#if !__has_include(<mach/mach_voucher_types.h>)
typedef mach_port_t mach_voucher_t;
#endif
#ifndef OS_NONNULL1
#define OS_NONNULL1 __attribute__((__nonnull__(1)))
#define OS_NONNULL2 __attribute__((__nonnull__(2)))
#define OS_NONNULL3 __attribute__((__nonnull__(3)))
#define OS_NONNULL4 __attribute__((__nonnull__(4)))
#define OS_NONNULL5 __attribute__((__nonnull__(5)))
#define OS_NONNULL6 __attribute__((__nonnull__(6)))
#define OS_NONNULL7 __attribute__((__nonnull__(7)))
#define OS_NONNULL8 __attribute__((__nonnull__(8)))
#define OS_NONNULL9 __attribute__((__nonnull__(9)))
#define OS_NONNULL10 __attribute__((__nonnull__(10)))
#define OS_NONNULL11 __attribute__((__nonnull__(11)))
#define OS_NONNULL12 __attribute__((__nonnull__(12)))
#define OS_NONNULL13 __attribute__((__nonnull__(13)))
#define OS_NONNULL14 __attribute__((__nonnull__(14)))
#define OS_NONNULL15 __attribute__((__nonnull__(15)))
#define OS_NONNULL_ALL __attribute__((__nonnull__))
#endif

#undef __APPLE__
#undef TARGET_OS_MAC
#define TARGET_OS_MAC 0
#define DISPATCH_MRUN 1
#define __unix__ 1
#include <sys/futex.h>

/* Until the C library has kqueue: the one of kevent-local.c. */
int _dispatch_mrun_kqueue(void);
int _dispatch_mrun_kevent(int kq, const struct kevent* changes, int n_changes, struct kevent* out, int n_out,
                          const struct timespec* timeout);
#define DISPATCH_MACH_RECV_MESSAGE 0x2 /* the data of a DISPATCH_SOURCE_TYPE_MACH_RECV event */
/* Whether KE is a source of a Mach port that is gone. */
bool _dispatch_mrun_mach_gone(const struct kevent* ke);
#define kqueue() _dispatch_mrun_kqueue()
#define kevent(kq, ch, nch, ev, nev, to) _dispatch_mrun_kevent(kq, ch, nch, ev, nev, to)

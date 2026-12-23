// What CoreFoundation of Darling needs from libdispatch's private header, which the SDKs lack. libdispatch of
// the runtime has the public interface only: foundation/compat.c has the functions.
#ifndef EMU_DISPATCH_PRIVATE_H
#define EMU_DISPATCH_PRIVATE_H
#include <dispatch/dispatch.h>
#include <mach/mach.h>
__BEGIN_DECLS
mach_port_t _dispatch_get_main_queue_port_4CF(void);
void _dispatch_main_queue_callback_4CF(void* msg);
dispatch_queue_t _dispatch_runloop_root_queue_create_4CF(const char* label, unsigned long flags);
mach_port_t _dispatch_runloop_root_queue_get_port_4CF(dispatch_queue_t queue);
Boolean _dispatch_runloop_root_queue_perform_4CF(dispatch_queue_t queue);
void _dispatch_source_set_runloop_timer_4CF(dispatch_source_t source, dispatch_time_t start, uint64_t interval,
                                            uint64_t leeway);
__END_DECLS
#endif

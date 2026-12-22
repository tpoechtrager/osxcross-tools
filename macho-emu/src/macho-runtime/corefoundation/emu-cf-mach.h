// Included before CFRunLoop.c (-include). The run loop of CoreFoundation on Darwin sleeps in mach_msg on a port set,
// is woken by a message to a port, and gets its timers from mk_timer ports and dispatch timer sources. These names
// go to the small implementation in emu-cf.c, which knows only what the run loop does with them: empty messages,
// port sets, timers. Nothing outside CoreFoundation sees it.
#include <mach/mach.h>
#include <dispatch/dispatch.h>

kern_return_t emu_cf_mach_port_construct(ipc_space_t, mach_port_options_ptr_t, mach_port_context_t, mach_port_name_t*);
kern_return_t emu_cf_mach_port_destruct(ipc_space_t, mach_port_name_t, mach_port_delta_t, mach_port_context_t);
kern_return_t emu_cf_mach_port_allocate(ipc_space_t, mach_port_right_t, mach_port_name_t*);
kern_return_t emu_cf_mach_port_insert_member(ipc_space_t, mach_port_name_t, mach_port_name_t);
kern_return_t emu_cf_mach_port_extract_member(ipc_space_t, mach_port_name_t, mach_port_name_t);
kern_return_t emu_cf_mach_port_mod_refs(ipc_space_t, mach_port_name_t, mach_port_right_t, mach_port_delta_t);
kern_return_t emu_cf_mach_port_type(ipc_space_t, mach_port_name_t, mach_port_type_t*);
mach_msg_return_t emu_cf_mach_msg(mach_msg_header_t*, mach_msg_option_t, mach_msg_size_t, mach_msg_size_t, mach_port_name_t,
                                  mach_msg_timeout_t, mach_port_name_t);
mach_port_name_t emu_cf_mk_timer_create(void);
kern_return_t emu_cf_mk_timer_destroy(mach_port_name_t);
kern_return_t emu_cf_mk_timer_arm(mach_port_name_t, uint64_t);
voucher_mach_msg_state_t emu_cf_voucher_mach_msg_adopt(mach_msg_header_t*);
void emu_cf_voucher_mach_msg_revert(voucher_mach_msg_state_t);
mach_port_t emu_cf_dispatch_get_main_queue_port_4CF(void);
void emu_cf_dispatch_main_queue_callback_4CF(void*);
dispatch_source_t emu_cf_dispatch_source_create(dispatch_source_type_t, uintptr_t, uintptr_t, dispatch_queue_t);
void emu_cf_dispatch_source_set_timer(dispatch_source_t, dispatch_time_t, uint64_t, uint64_t);
void emu_cf_dispatch_source_set_event_handler(dispatch_source_t, dispatch_block_t);
void emu_cf_dispatch_source_set_cancel_handler(dispatch_source_t, dispatch_block_t);
void emu_cf_dispatch_source_cancel(dispatch_source_t);
void emu_cf_dispatch_resume(dispatch_object_t);
void emu_cf_dispatch_release(dispatch_object_t);

#define mach_port_construct emu_cf_mach_port_construct
#define mach_port_destruct emu_cf_mach_port_destruct
#define mach_port_allocate emu_cf_mach_port_allocate
#define mach_port_insert_member emu_cf_mach_port_insert_member
#define mach_port_extract_member emu_cf_mach_port_extract_member
#define mach_port_mod_refs emu_cf_mach_port_mod_refs
#define mach_port_type emu_cf_mach_port_type
#define mach_msg emu_cf_mach_msg
#ifdef EMU_CF_DARLING
kern_return_t emu_cf_mach_port_insert_right(ipc_space_t, mach_port_name_t, mach_port_t, mach_msg_type_name_t);
kern_return_t emu_cf_mach_port_set_attributes(ipc_space_t, mach_port_name_t, mach_port_flavor_t, mach_port_info_t,
                                              mach_msg_type_number_t);
kern_return_t emu_cf_mach_port_destroy(ipc_space_t, mach_port_name_t);
kern_return_t emu_cf_mach_port_deallocate(ipc_space_t, mach_port_name_t);
void emu_cf_dispatch_retain(dispatch_object_t);
void emu_cf_dispatch_set_context(dispatch_object_t, void*);
void emu_cf_dispatch_source_set_event_handler_f(dispatch_source_t, dispatch_function_t);
void emu_cf_dispatch_source_set_cancel_handler_f(dispatch_source_t, dispatch_function_t);
#define dispatch_retain emu_cf_dispatch_retain
#define dispatch_set_context emu_cf_dispatch_set_context
#define dispatch_source_set_event_handler_f emu_cf_dispatch_source_set_event_handler_f
#define dispatch_source_set_cancel_handler_f emu_cf_dispatch_source_set_cancel_handler_f
#define mach_port_insert_right emu_cf_mach_port_insert_right
#define mach_port_set_attributes emu_cf_mach_port_set_attributes
#define mach_port_destroy emu_cf_mach_port_destroy
#define mach_port_deallocate emu_cf_mach_port_deallocate
#endif

// Darling's CFRunLoop.c declares the mk_timer functions itself, with another type for the time: its build
// (optlibs/foundation/) has functions of these names that call the ones above.
#ifndef EMU_CF_DARLING
#define mk_timer_create emu_cf_mk_timer_create
#define mk_timer_destroy emu_cf_mk_timer_destroy
#define mk_timer_arm emu_cf_mk_timer_arm
#define mk_timer_cancel emu_cf_mk_timer_cancel
#endif
#define voucher_mach_msg_adopt emu_cf_voucher_mach_msg_adopt
#define voucher_mach_msg_revert emu_cf_voucher_mach_msg_revert
#define _dispatch_get_main_queue_port_4CF emu_cf_dispatch_get_main_queue_port_4CF
#define _dispatch_main_queue_callback_4CF emu_cf_dispatch_main_queue_callback_4CF
#define dispatch_source_create emu_cf_dispatch_source_create
#define dispatch_source_set_timer emu_cf_dispatch_source_set_timer
#define dispatch_source_set_event_handler emu_cf_dispatch_source_set_event_handler
#define dispatch_source_set_cancel_handler emu_cf_dispatch_source_set_cancel_handler
#define dispatch_source_cancel emu_cf_dispatch_source_cancel
#define dispatch_resume emu_cf_dispatch_resume
#define dispatch_release emu_cf_dispatch_release
#undef DISPATCH_SOURCE_TYPE_TIMER
#define DISPATCH_SOURCE_TYPE_TIMER NULL

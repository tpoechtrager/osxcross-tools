/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Included before CFRunLoop.c (-include). The run loop of CoreFoundation on Darwin sleeps in mach_msg on a port set,
// is woken by a message to a port, and gets its timers from mk_timer ports. libSystem of the runtime has all of that
// (libc/mach/mach-ipc.c), and the port of the main dispatch queue. Only the functions for vouchers are here
// (mrun-cf.c).
#include <mach/mach.h>
#include <dispatch/dispatch.h>

voucher_mach_msg_state_t mrun_cf_voucher_mach_msg_adopt(mach_msg_header_t*);
void mrun_cf_voucher_mach_msg_revert(voucher_mach_msg_state_t);
#define voucher_mach_msg_adopt mrun_cf_voucher_mach_msg_adopt
#define voucher_mach_msg_revert mrun_cf_voucher_mach_msg_revert

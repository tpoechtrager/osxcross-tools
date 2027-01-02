/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The XPC calls that a program can wait for. There are no connections to services, so both answer as macOS 27.3 does
   for a service that does not exist: asynchronously, once. */
#include <dispatch/dispatch.h>

#include <mrun-objc.h>

extern struct mrun_os_object xpc_error_connection_invalid __asm__("__xpc_error_connection_invalid");

/* macOS runs the barrier on the target queue of the connection, which is not kept here. */
void xpc_connection_send_barrier(void* c, void (^barrier)(void)) {
  (void)c;
  dispatch_async(dispatch_get_global_queue(0, 0), barrier);
}

void xpc_connection_send_message_with_reply(void* c, void* m, dispatch_queue_t q, void (^handler)(void*)) {
  (void)c;
  (void)m;
  /* dispatch_async copies the block, and with it the handler. */
  dispatch_async(q ? q : dispatch_get_global_queue(0, 0), ^{
    handler(&xpc_error_connection_invalid);
  });
}

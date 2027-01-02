/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* mach_msg_server and mach_msg_server_once: the loop of a MIG server around its demux function, which fills the
   reply. */
#include <TargetConditionals.h>
#include <mach/ndr.h>

/* What MIG servers put into their replies: the data representation of the sender (little endian, ASCII, IEEE). */
NDR_record_t NDR_record = {0, 0, NDR_PROTOCOL_2_0, 0, NDR_INT_LITTLE_ENDIAN, NDR_CHAR_ASCII, NDR_FLOAT_IEEE, 0};

#if !TARGET_OS_TV && !TARGET_OS_WATCH /* prohibited there by <mach/mach.h> */
#include <mach/mach.h>
#include <mach/mig_errors.h>
#include <stdlib.h>
#include <string.h>

typedef boolean_t (*demux_t)(mach_msg_header_t* request, mach_msg_header_t* reply);

/* Sends the reply that DEMUX built for REQUEST, or destroys what is not sent. */
static mach_msg_return_t answer(mach_msg_header_t* request, mach_msg_header_t* reply) {
  mig_reply_error_t* error = (mig_reply_error_t*)reply;
  mach_msg_return_t r;
  int once;

  if (!(reply->msgh_bits & MACH_MSGH_BITS_COMPLEX)) {
    if (error->RetCode == MIG_NO_REPLY)
      reply->msgh_remote_port = MACH_PORT_NULL;
    else if (error->RetCode != KERN_SUCCESS && (request->msgh_bits & MACH_MSGH_BITS_COMPLEX)) {
      /* the server did not take the rights of the request; the reply port is still needed */
      request->msgh_remote_port = MACH_PORT_NULL;
      mach_msg_destroy(request);
    }
  }

  if (reply->msgh_remote_port == MACH_PORT_NULL) {
    if (reply->msgh_bits & MACH_MSGH_BITS_COMPLEX)
      mach_msg_destroy(reply);
    return MACH_MSG_SUCCESS;
  }

  /* A send to a send-once right cannot block; another one must not block the server. */
  once = MACH_MSGH_BITS_REMOTE(reply->msgh_bits) == MACH_MSG_TYPE_MOVE_SEND_ONCE;
  r = mach_msg(reply, MACH_SEND_MSG | (once ? 0 : MACH_SEND_TIMEOUT), reply->msgh_size, 0, MACH_PORT_NULL, 0,
               MACH_PORT_NULL);
  if (r == MACH_SEND_INVALID_DEST || r == MACH_SEND_TIMED_OUT) {
    mach_msg_destroy(reply);
    return MACH_MSG_SUCCESS;
  }
  return r;
}

static mach_msg_return_t serve(demux_t demux, mach_msg_size_t max_size, mach_port_t port, mach_msg_options_t options,
                               int once) {
  mach_msg_size_t request_size = max_size + MAX_TRAILER_SIZE;
  mach_msg_header_t* request = malloc(request_size);
  mach_msg_header_t* reply = malloc(max_size + MAX_TRAILER_SIZE);
  mach_msg_return_t r = KERN_RESOURCE_SHORTAGE;

  if (request && reply) {
    do {
      r = mach_msg(request, options | MACH_RCV_MSG, 0, request_size, port, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);
      if (r != MACH_MSG_SUCCESS)
        break;
      memset(reply, 0, sizeof(mig_reply_error_t));
      demux(request, reply);
      r = answer(request, reply);
    } while (!once && r == MACH_MSG_SUCCESS);
  }

  free(request);
  free(reply);
  return r;
}

mach_msg_return_t mach_msg_server_once(demux_t demux, mach_msg_size_t max_size, mach_port_t port,
                                       mach_msg_options_t options) {
  return serve(demux, max_size, port, options, 1);
}

mach_msg_return_t mach_msg_server(demux_t demux, mach_msg_size_t max_size, mach_port_t port,
                                  mach_msg_options_t options) {
  return serve(demux, max_size, port, options, 0);
}
#endif

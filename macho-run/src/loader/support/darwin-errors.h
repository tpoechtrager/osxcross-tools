/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_DARWIN_ERRORS_H
#define OSXCROSS_MACHO_RUN_SUPPORT_DARWIN_ERRORS_H

// What the loader reports to a program as Darwin numbers it: errno values and
// the results of Mach kernel calls.
namespace darwin {
// sys/errno.h. 35 and up differ from Linux, and so does EDEADLK (11).
enum Error {
  NOT_PERMITTED = 1,                  // EPERM
  NO_ENTRY = 2,                       // ENOENT
  NO_PROCESS = 3,                     // ESRCH
  INTERRUPTED = 4,                    // EINTR
  ARGUMENT_LIST_TOO_LONG = 7,         // E2BIG
  BAD_DESCRIPTOR = 9,                 // EBADF
  DEADLOCK = 11,                      // EDEADLK
  NO_MEMORY = 12,                     // ENOMEM
  PERMISSION_DENIED = 13,             // EACCES
  BAD_ADDRESS = 14,                   // EFAULT
  FILE_EXISTS = 17,                   // EEXIST
  NO_DEVICE = 19,                     // ENODEV
  INVALID_ARGUMENT = 22,              // EINVAL
  TOO_MANY_OPEN_FILES = 24,           // EMFILE
  NOT_TERMINAL = 25,                  // ENOTTY
  OUT_OF_RANGE = 34,                  // ERANGE
  WOULD_BLOCK = 35,                   // EAGAIN
  IN_PROGRESS = 36,                   // EINPROGRESS
  ALREADY_IN_PROGRESS = 37,           // EALREADY
  NOT_SOCKET = 38,                    // ENOTSOCK
  NO_DESTINATION_ADDRESS = 39,        // EDESTADDRREQ
  MESSAGE_TOO_LONG = 40,              // EMSGSIZE
  WRONG_PROTOCOL_TYPE = 41,           // EPROTOTYPE
  NO_PROTOCOL_OPTION = 42,            // ENOPROTOOPT
  PROTOCOL_NOT_SUPPORTED = 43,        // EPROTONOSUPPORT
  SOCKET_TYPE_NOT_SUPPORTED = 44,     // ESOCKTNOSUPPORT
  NOT_SUPPORTED = 45,                 // ENOTSUP
  PROTOCOL_FAMILY_NOT_SUPPORTED = 46, // EPFNOSUPPORT
  ADDRESS_FAMILY_NOT_SUPPORTED = 47,  // EAFNOSUPPORT
  ADDRESS_IN_USE = 48,                // EADDRINUSE
  ADDRESS_NOT_AVAILABLE = 49,         // EADDRNOTAVAIL
  NETWORK_DOWN = 50,                  // ENETDOWN
  NETWORK_UNREACHABLE = 51,           // ENETUNREACH
  NETWORK_RESET = 52,                 // ENETRESET
  CONNECTION_ABORTED = 53,            // ECONNABORTED
  CONNECTION_RESET = 54,              // ECONNRESET
  NO_BUFFER_SPACE = 55,               // ENOBUFS
  ALREADY_CONNECTED = 56,             // EISCONN
  NOT_CONNECTED = 57,                 // ENOTCONN
  SOCKET_SHUT_DOWN = 58,              // ESHUTDOWN
  TOO_MANY_REFERENCES = 59,           // ETOOMANYREFS
  TIMED_OUT = 60,                     // ETIMEDOUT
  CONNECTION_REFUSED = 61,            // ECONNREFUSED
  TOO_MANY_SYMBOLIC_LINKS = 62,       // ELOOP
  NAME_TOO_LONG = 63,                 // ENAMETOOLONG
  HOST_DOWN = 64,                     // EHOSTDOWN
  HOST_UNREACHABLE = 65,              // EHOSTUNREACH
  NOT_EMPTY = 66,                     // ENOTEMPTY
  TOO_MANY_USERS = 68,                // EUSERS
  QUOTA_EXCEEDED = 69,                // EDQUOT
  STALE_HANDLE = 70,                  // ESTALE
  TOO_MANY_REMOTE_LEVELS = 71,        // EREMOTE
  NO_LOCKS = 77,                      // ENOLCK
  NOT_IMPLEMENTED = 78,               // ENOSYS
  VALUE_TOO_LARGE = 84,               // EOVERFLOW
  CANCELED = 89,                      // ECANCELED
  IDENTIFIER_REMOVED = 90,            // EIDRM
  NO_MESSAGE = 91,                    // ENOMSG
  ILLEGAL_SEQUENCE = 92,              // EILSEQ
  NO_ATTRIBUTE = 93,                  // ENOATTR
  BAD_MESSAGE = 94,                   // EBADMSG
  MULTIHOP = 95,                      // EMULTIHOP
  NO_DATA_AVAILABLE = 96,             // ENODATA
  NO_LINK = 97,                       // ENOLINK
  NO_STREAM_RESOURCES = 98,           // ENOSR
  NOT_STREAM = 99,                    // ENOSTR
  PROTOCOL_ERROR = 100,               // EPROTO
  STREAM_TIMEOUT = 101,               // ETIME
  NOT_SUPPORTED_ON_SOCKET = 102,      // EOPNOTSUPP
  NOT_RECOVERABLE = 104,              // ENOTRECOVERABLE
  OWNER_DIED = 105,                   // EOWNERDEAD
};

// mach/kern_return.h. The names are not those of the header, which are macros
// on a Darwin host.
enum KernelResult {
  MACH_SUCCESS = 0,
  MACH_NO_SPACE = 3,
  MACH_INVALID_ARGUMENT = 4,
  MACH_FAILURE = 5,
  MACH_TERMINATED = 37
};
} // namespace darwin

#endif // OSXCROSS_MACHO_RUN_SUPPORT_DARWIN_ERRORS_H

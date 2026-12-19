/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/platform/windows-error.h"

#include <cerrno>

namespace platform {
namespace windows {

namespace {

struct ErrorCode {
  unsigned long windows;
  int value;
};

// The names are the ones of winerror.h and winsock2.h.
const ErrorCode ErrorCodes[] = {
    {1, EINVAL},     // ERROR_INVALID_FUNCTION
    {2, ENOENT},     // ERROR_FILE_NOT_FOUND
    {3, ENOENT},     // ERROR_PATH_NOT_FOUND
    {4, EMFILE},     // ERROR_TOO_MANY_OPEN_FILES
    {5, EACCES},     // ERROR_ACCESS_DENIED
    {6, EBADF},      // ERROR_INVALID_HANDLE
    {8, ENOMEM},     // ERROR_NOT_ENOUGH_MEMORY
    {14, ENOMEM},    // ERROR_OUTOFMEMORY
    {15, ENOENT},    // ERROR_INVALID_DRIVE
    {17, EXDEV},     // ERROR_NOT_SAME_DEVICE
    {18, ENOENT},    // ERROR_NO_MORE_FILES
    {19, EROFS},     // ERROR_WRITE_PROTECT
    {32, EACCES},    // ERROR_SHARING_VIOLATION
    {33, EACCES},    // ERROR_LOCK_VIOLATION
    {39, ENOSPC},    // ERROR_HANDLE_DISK_FULL
    {50, ENOSYS},    // ERROR_NOT_SUPPORTED
    {53, ENOENT},    // ERROR_BAD_NETPATH
    {65, EACCES},    // ERROR_NETWORK_ACCESS_DENIED
    {67, ENOENT},    // ERROR_BAD_NET_NAME
    {80, EEXIST},    // ERROR_FILE_EXISTS
    {82, EACCES},    // ERROR_CANNOT_MAKE
    {87, EINVAL},    // ERROR_INVALID_PARAMETER
    {109, EPIPE},    // ERROR_BROKEN_PIPE
    {112, ENOSPC},   // ERROR_DISK_FULL
    {123, ENOENT},   // ERROR_INVALID_NAME
    {145, ENOTEMPTY}, // ERROR_DIR_NOT_EMPTY
    {183, EEXIST},   // ERROR_ALREADY_EXISTS
    {206, ENAMETOOLONG}, // ERROR_FILENAME_EXCED_RANGE
    {232, EPIPE},    // ERROR_NO_DATA
    {267, ENOTDIR},  // ERROR_DIRECTORY
    {1314, EPERM},   // ERROR_PRIVILEGE_NOT_HELD
    {1920, EACCES},  // ERROR_CANT_ACCESS_FILE
    {4390, EINVAL},  // ERROR_NOT_A_REPARSE_POINT
    {10004, EINTR},  // WSAEINTR
    {10013, EACCES}, // WSAEACCES
    {10022, EINVAL}, // WSAEINVAL
    {10035, EAGAIN}, // WSAEWOULDBLOCK
    {10036, EINPROGRESS}, // WSAEINPROGRESS
    {10048, EADDRINUSE}, // WSAEADDRINUSE
    {10051, ENETUNREACH}, // WSAENETUNREACH
    {10053, ECONNABORTED}, // WSAECONNABORTED
    {10054, ECONNRESET}, // WSAECONNRESET
    {10057, ENOTCONN}, // WSAENOTCONN
    {10060, ETIMEDOUT}, // WSAETIMEDOUT
    {10061, ECONNREFUSED}, // WSAECONNREFUSED
    {10064, EHOSTUNREACH}, // WSAEHOSTDOWN
    {10065, EHOSTUNREACH}, // WSAEHOSTUNREACH
};

struct ErrorText {
  int value;
  const char *text;
};

const ErrorText ErrorTexts[] = {
    {EPERM, "Operation not permitted"},
    {ENOENT, "No such file or directory"},
    {EINTR, "Interrupted system call"},
    {EIO, "Input/output error"},
    {EBADF, "Bad file descriptor"},
    {EAGAIN, "Resource temporarily unavailable"},
    {ENOMEM, "Cannot allocate memory"},
    {EACCES, "Permission denied"},
    {EEXIST, "File exists"},
    {EXDEV, "Invalid cross-device link"},
    {ENOTDIR, "Not a directory"},
    {EISDIR, "Is a directory"},
    {EINVAL, "Invalid argument"},
    {EMFILE, "Too many open files"},
    {ENOSPC, "No space left on device"},
    {EROFS, "Read-only file system"},
    {EPIPE, "Broken pipe"},
    {ENAMETOOLONG, "File name too long"},
    {ENOSYS, "Function not implemented"},
    {ENOTEMPTY, "Directory not empty"},
    {EADDRINUSE, "Address already in use"},
    {ENETUNREACH, "Network is unreachable"},
    {ECONNABORTED, "Software caused connection abort"},
    {ECONNRESET, "Connection reset by peer"},
    {ENOTCONN, "Transport endpoint is not connected"},
    {ETIMEDOUT, "Connection timed out"},
    {ECONNREFUSED, "Connection refused"},
    {EHOSTUNREACH, "No route to host"},
    {EINPROGRESS, "Operation now in progress"},
};

} // unnamed namespace

int getErrno(unsigned long error) {
  for (const ErrorCode &item : ErrorCodes) {
    if (item.windows == error)
      return item.value;
  }

  return EIO;
}

std::string getErrorText(int error) {
  for (const ErrorText &item : ErrorTexts) {
    if (item.value == error)
      return item.text;
  }

  return std::string();
}

} // namespace windows
} // namespace platform

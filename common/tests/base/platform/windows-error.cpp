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

// The errno values and texts for errors of Windows
// (base/platform/windows-error.h).

#include <cerrno>
#include <string>

#include "common/base/platform/windows-error.h"
#include "test-framework/test.h"

TEST("errors of Windows become errno values") {
  using platform::windows::getErrno;
  CHECK_EQ(getErrno(2), ENOENT);
  CHECK_EQ(getErrno(3), ENOENT);
  CHECK_EQ(getErrno(5), EACCES);
  CHECK_EQ(getErrno(32), EACCES);
  CHECK_EQ(getErrno(80), EEXIST);
  CHECK_EQ(getErrno(183), EEXIST);
  CHECK_EQ(getErrno(145), ENOTEMPTY);
  CHECK_EQ(getErrno(267), ENOTDIR);
  CHECK_EQ(getErrno(1314), EPERM);
  CHECK_EQ(getErrno(10054), ECONNRESET);
  CHECK_EQ(getErrno(10060), ETIMEDOUT);
  CHECK_EQ(getErrno(123456), EIO);
}

TEST("the texts of errno values are those of glibc") {
  using platform::windows::getErrorText;
  CHECK_EQ(getErrorText(ENOENT), "No such file or directory");
  CHECK_EQ(getErrorText(EACCES), "Permission denied");
  CHECK_EQ(getErrorText(EEXIST), "File exists");
  CHECK_EQ(getErrorText(ENOTEMPTY), "Directory not empty");
  CHECK_EQ(getErrorText(ENOSYS), "Function not implemented");
  CHECK_EQ(getErrorText(ECONNREFUSED), "Connection refused");
  CHECK_EQ(getErrorText(123456), "");
}

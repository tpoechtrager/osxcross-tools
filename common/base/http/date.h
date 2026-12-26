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

#ifndef OSXCROSS_COMMON_BASE_HTTP_DATE_H
#define OSXCROSS_COMMON_BASE_HTTP_DATE_H

#include <cstdint>
#include <string>

namespace http {

// Reads the value of a header such as Date, "Sun, 06 Nov 1994 08:49:37 GMT",
// as seconds since 1970. Only the form that servers must send (IMF-fixdate of
// RFC 9110, 5.6.7), not the two obsolete ones. The day of the week is not
// compared with the date.
bool parseDate(const std::string &text, int64_t &seconds);

} // namespace http

#endif // OSXCROSS_COMMON_BASE_HTTP_DATE_H

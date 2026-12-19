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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "io/output.h"

#include <cstdarg>
#include <cstdio>

namespace io {

namespace {

bool printTo(compress::Sink &sink, const char *format, va_list arguments) {
  va_list copy;
  va_copy(copy, arguments);
  const int size = vsnprintf(nullptr, 0, format, copy);
  va_end(copy);

  if (size < 0)
    return false;

  std::vector<char> text(static_cast<size_t>(size) + 1);
  vsnprintf(text.data(), text.size(), format, arguments);
  return sink.write(reinterpret_cast<const uint8_t *>(text.data()),
                    static_cast<size_t>(size));
}

} // unnamed namespace

bool StdioSink::write(const uint8_t *data, size_t size) {
  return fwrite(data, 1, size, stream) == size;
}

bool Output::print(const char *format, ...) {
  va_list arguments;
  va_start(arguments, format);
  const bool ok = printTo(out, format, arguments);
  va_end(arguments);
  return ok;
}

bool Output::printError(const char *format, ...) {
  va_list arguments;
  va_start(arguments, format);
  const bool ok = printTo(err, format, arguments);
  va_end(arguments);
  return ok;
}

} // namespace io

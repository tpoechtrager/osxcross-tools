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

#ifndef XC_UNPACK_IO_OUTPUT_H
#define XC_UNPACK_IO_OUTPUT_H

// Where the program writes: the data and listings (out) and the messages
// (err). The tool uses the standard streams, the tests memory.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "common/formats/compress/sink.h"

namespace io {

// A sink on a C stream. It reports a failed write (a closed pipe, a full
// disk) by returning false.
class StdioSink : public compress::Sink {
public:
  explicit StdioSink(FILE *stream) : stream(stream) {}

  bool write(const uint8_t *data, size_t size) override;

private:
  FILE *stream;
};

// The argument for %llu: the printf of MinGW does not know %zu, so counts
// are printed as unsigned long long.
inline unsigned long long number(uint64_t value) {
  return static_cast<unsigned long long>(value);
}

class Output {
public:
  Output(compress::Sink &out, compress::Sink &err)
      : out(out), err(err), errIsTerminal(false) {}

  // Formatted text to the output or the error stream. False if the sink
  // failed.
  bool print(const char *format, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  bool printError(const char *format, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;

  bool write(const uint8_t *data, size_t size) { return out.write(data, size); }

  // What a command verified and what it did not, for "info" and -v.
  // A text that is already in the list is not added again.
  void checked(const std::string &text) { add(checkedItems, text); }
  void notChecked(const std::string &text) { add(notCheckedItems, text); }
  const std::vector<std::string> &checkedList() const { return checkedItems; }
  const std::vector<std::string> &notCheckedList() const {
    return notCheckedItems;
  }

  compress::Sink &out;
  compress::Sink &err;
  // The error stream is a terminal that understands ANSI escape sequences,
  // so a progress line can be rewritten in place.
  bool errIsTerminal;

private:
  static void add(std::vector<std::string> &items, const std::string &text) {
    if (std::find(items.begin(), items.end(), text) == items.end())
      items.push_back(text);
  }

  std::vector<std::string> checkedItems;
  std::vector<std::string> notCheckedItems;
};

} // namespace io

#endif // XC_UNPACK_IO_OUTPUT_H

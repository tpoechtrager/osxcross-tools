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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_ENTRY_READER_H
#define XC_SDK_GEN_EXTRACT_ENTRY_READER_H

// The entries of the archive of an Xcode as the events of a cpio handler,
// whether they come from the cpio archive of an .xip or from the Apple
// Archive of an .aea. The index and the router (which write the tarballs) are
// handlers of cpio entries; the Apple Archive reader reaches them through an
// adapter that makes a CpioEntry of each record:
//
//  - the name is the path (an Apple Archive has no "./" in front);
//  - the mode has the type bits (set from the type if the record has none);
//  - nlink is 1, because every hard link has its data;
//  - a symbolic link has its target as data, as in a cpio archive;
//  - the time is 'time' if the record has none (Xcode's has none).

#include <cstdint>
#include <memory>
#include <string>

#include "common/formats/archive/cpio.h"

namespace extract {

// Reads a stream in pieces and tells its entries to a handler.
class EntryReader {
public:
  virtual ~EntryReader() {}

  // The next byte that is fed is at 'offset' of the stream, the first byte of
  // an entry.
  virtual void start(uint64_t offset) = 0;
  virtual bool feed(const uint8_t *data, size_t size, std::string &error) = 0;

  // True if the stream ended where it should (the trailer of a cpio archive,
  // an entry boundary of an Apple Archive) or if the handler asked to stop.
  virtual bool complete(std::string &error) = 0;
};

// Changes the entries of a stream before the handler sees them: the Command
// Line Tools have their SDKs in Library/Developer/CommandLineTools/SDKs, and
// the mapper gives them the names that the rest of the tool knows.
class EntryMapper {
public:
  virtual ~EntryMapper() {}

  // Changes 'entry' (the name, for example) and returns true, or returns
  // false to leave the entry out. It can be called by several threads at
  // once.
  virtual bool map(archive::CpioEntry &entry) const = 0;
};

std::unique_ptr<EntryReader> makeCpioEntryReader(
    archive::CpioHandler &handler, const EntryMapper *mapper = nullptr);
std::unique_ptr<EntryReader> makeAarEntryReader(archive::CpioHandler &handler,
                                                int64_t time);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_ENTRY_READER_H

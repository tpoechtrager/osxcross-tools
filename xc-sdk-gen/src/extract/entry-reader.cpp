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

#include "extract/entry-reader.h"

#include "common/formats/archive/aar.h"

namespace extract {

namespace {

// Passes the entries on after the mapper changed them, or leaves them out.
class MappingHandler : public archive::CpioHandler {
public:
  MappingHandler(archive::CpioHandler &handler, const EntryMapper &mapper)
      : handler(handler), mapper(mapper), passing(false) {}

  Action entry(const archive::CpioEntry &e) override {
    current = e;
    passing = mapper.map(current);
    return passing ? handler.entry(current) : SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    return !passing || handler.data(current, bytes, size);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    return !passing || handler.entryEnd(current);
  }

private:
  archive::CpioHandler &handler;
  const EntryMapper &mapper;
  archive::CpioEntry current;
  bool passing;
};

class CpioEntryReader : public EntryReader {
public:
  CpioEntryReader(archive::CpioHandler &handler, const EntryMapper *mapper)
      : mapping(mapper != nullptr ? new MappingHandler(handler, *mapper)
                                  : nullptr),
        reader(mapping ? static_cast<archive::CpioHandler &>(*mapping)
                       : handler) {}

  void start(uint64_t offset) override { reader.start(offset); }

  bool feed(const uint8_t *data, size_t size, std::string &error) override {
    return reader.feed(data, size, error);
  }

  bool complete(std::string &error) override {
    if (reader.finished() || reader.stopped())
      return true;

    error = "the cpio archive in the Content has no end";
    return false;
  }

private:
  std::unique_ptr<MappingHandler> mapping;
  archive::CpioReader reader;
};

class AarAdapter : public archive::AarHandler {
public:
  AarAdapter(archive::CpioHandler &handler, int64_t time)
      : handler(handler), time(time), failed(false), reading(false) {}

  // The reason if a record was refused.
  const std::string &getError() const { return error; }

  Action entry(const archive::AarEntry &e) override {
    // The type of a record and the type bits of its mode, if it has any.
    const uint32_t bits = e.mode & 0170000;
    const uint32_t wanted = e.isDirectory() ? 0040000
                            : e.isSymlink() ? 0120000
                            : e.isRegular() ? 0100000
                                            : 0;

    if (bits != 0 &&
        (wanted != 0 ? bits != wanted
                     : bits == 0040000 || bits == 0120000 || bits == 0100000)) {
      error = "the type of " + e.path + " does not match its mode";
      return STOP;
    }

    current = archive::CpioEntry();
    current.name = e.path;
    current.mode = e.mode;
    current.uid = e.uid;
    current.gid = e.gid;
    current.nlink = 1;
    current.mtime = static_cast<uint64_t>(e.hasMtime ? e.mtimeSeconds : time);
    current.size = e.isSymlink() ? e.link.size() : e.size;
    current.headerOffset = e.headerOffset;
    current.dataOffset = e.dataOffset;
    current.linkWithoutData =
        e.isRegular() && e.hasHardLinkCluster && !e.hasData;

    if ((current.mode & 0170000) == 0) {
      current.mode |= e.isDirectory() ? 0040000
                                      : e.isSymlink() ? 0120000
                                                      : e.isRegular() ? 0100000
                                                                      : 0010000;
    }

    failed = false;
    reading = false;
    const archive::CpioHandler::Action action = handler.entry(current);

    if (action == archive::CpioHandler::STOP)
      return STOP;

    reading = action == archive::CpioHandler::READ_DATA;

    // The target of a link is in the record, not in data after it.
    if (e.isSymlink() && reading && !e.link.empty() &&
        !handler.data(current,
                      reinterpret_cast<const uint8_t *>(e.link.data()),
                      e.link.size()))
      failed = true;

    return reading && !e.isSymlink() ? READ_DATA : SKIP_DATA;
  }

  bool data(const archive::AarEntry &, const uint8_t *bytes,
            size_t size) override {
    return handler.data(current, bytes, size);
  }

  bool entryEnd(const archive::AarEntry &) override {
    return !failed && handler.entryEnd(current);
  }

private:
  archive::CpioHandler &handler;
  int64_t time;
  archive::CpioEntry current;
  std::string error;
  bool failed;
  bool reading;
};

class AarEntryReader : public EntryReader {
public:
  AarEntryReader(archive::CpioHandler &handler, int64_t time)
      : adapter(handler, time), reader(adapter) {}

  void start(uint64_t offset) override { reader.start(offset); }

  bool feed(const uint8_t *data, size_t size, std::string &error) override {
    return reader.feed(data, size, error) && accepted(error);
  }

  bool complete(std::string &error) override {
    return accepted(error) && reader.finish(error);
  }

private:
  bool accepted(std::string &error) const {
    if (adapter.getError().empty())
      return true;

    error = adapter.getError();
    return false;
  }

  AarAdapter adapter;
  archive::AarReader reader;
};

} // unnamed namespace

std::unique_ptr<EntryReader> makeCpioEntryReader(
    archive::CpioHandler &handler, const EntryMapper *mapper) {
  return std::unique_ptr<EntryReader>(new CpioEntryReader(handler, mapper));
}

std::unique_ptr<EntryReader> makeAarEntryReader(archive::CpioHandler &handler,
                                                int64_t time) {
  return std::unique_ptr<EntryReader>(new AarEntryReader(handler, time));
}

} // namespace extract

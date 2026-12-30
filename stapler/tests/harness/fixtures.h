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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#ifndef STAPLER_TESTS_HARNESS_FIXTURES_H
#define STAPLER_TESTS_HARNESS_FIXTURES_H

// Running stapler in the test process, and items with tickets for it.

#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/tests/harness/tickets.h"
#include "item/item.h"

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

// The answer of the ticket service with a ticket for the record.
std::string makeAnswer(const std::string &recordName,
                       const util::Bytes &ticket);

// The files of a test PKI, a ticket authority and the trust in both. No
// request leaves the process: trust.send fails until a test answers it.
struct Setup {
  Setup();

  // A ticket of the authority with these entries, made at 'time'.
  util::Bytes makeTicket(const std::vector<TicketEntry> &entries) const;
  Result run(const std::vector<std::string> &args) const;
  // Answers every request with this status and body and counts them.
  void answer(int status, const std::string &body);
  // Writes the ticket and staples it to 'path'.
  Result staple(const std::string &path, const util::Bytes &ticket) const;

  TicketAuthority authority;
  item::Trust trust;
  // What was sent through trust.send, after answer().
  std::vector<http::Request> requests;
};

std::string readText(const std::string &path);
util::Bytes readBytes(const std::string &path);
void writeBytes(const std::string &path, const util::Bytes &data,
                unsigned mode = 0644);

// Runs the codesign of this repository and expects it to succeed.
void runCodesign(const std::vector<std::string> &args);

// An app bundle tmpDir()/<name>.app with a copy of the Mach-O fixture
// 'machO' as its executable, signed ad hoc with these digests ("sha1,
// sha256"; empty: codesign's default).
std::string makeApp(const std::string &name, const std::string &machO,
                    const std::string &digests = "sha1,sha256");

// A signed disk image of 'size' bytes of data.
std::string makeImage(const std::string &name, bool sign = true,
                      size_t size = 70000);

// The entries that name the CodeDirectories of every architecture.
std::vector<TicketEntry> entriesOfApp(const std::string &app);
std::vector<TicketEntry> entriesOfImage(const std::string &path);

// The name of the record of the ticket service for the first entry of
// this type.
std::string recordOf(const std::vector<TicketEntry> &entries, uint8_t type);

// The entry of the digest of a package's table of contents.
std::vector<TicketEntry> entriesOfPackage(const std::string &path);

} // namespace harness

#endif // STAPLER_TESTS_HARNESS_FIXTURES_H

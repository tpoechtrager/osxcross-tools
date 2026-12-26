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

#ifndef XC_SDK_GEN_EXTRACT_VERIFY_H
#define XC_SDK_GEN_EXTRACT_VERIFY_H

// Checks the SHA-1 of a range of a source on a thread of its own, while the
// other threads decode it. The xz chunks of an .xip have no check of their
// own, so this is what finds a download that is damaged.

#include <atomic>
#include <cstdint>
#include <string>

#include "common/base/platform/platform.h"
#include "common/formats/archive/source.h"

namespace extract {

class Sha1Verifier {
public:
  Sha1Verifier()
      : cancelled(false), finished(false), done(0), total(0), ok(false),
        started(false) {}
  ~Sha1Verifier() { cancel(); }

  Sha1Verifier(const Sha1Verifier &) = delete;
  Sha1Verifier &operator=(const Sha1Verifier &) = delete;

  // Starts reading the whole 'source' (which must stay valid until finish()
  // or the destructor); 'expected' is the digest as hexadecimal text.
  bool start(const archive::Source &source, const std::string &expected,
             std::string &error);

  // Stops early; the result is then not known.
  void cancel();

  // Waits for the end. False, with a message, if the digest differs or
  // reading failed.
  bool finish(std::string &error);

  // True while the thread has not ended its work (it is started and not yet
  // done), so that the caller can tell how much is left.
  bool running() const { return started && !finished; }

  // The bytes that were read so far, and all of them.
  uint64_t bytesDone() const { return done; }
  uint64_t bytesTotal() const { return total; }

private:
  void work(const archive::Source &source);
  void compute(const archive::Source &source);

  platform::Thread thread;
  std::string expected;
  std::string message;
  std::atomic<bool> cancelled;
  std::atomic<bool> finished;
  std::atomic<uint64_t> done;
  std::atomic<uint64_t> total;
  bool ok;
  bool started;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_VERIFY_H

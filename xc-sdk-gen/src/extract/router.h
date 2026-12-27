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

#ifndef XC_SDK_GEN_EXTRACT_ROUTER_H
#define XC_SDK_GEN_EXTRACT_ROUTER_H

// Which tarball an entry of the Xcode goes to, and with what name, mode and
// time. The entries come as the events of a cpio reader, whether they are
// read from the cpio archive of an .xip or made up from the files of a disk
// image.

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "common/formats/archive/cpio.h"
#include "common/formats/archive/tar.h"
#include "extract/extractor.h"
#include "extract/index.h"
#include "extract/output.h"
#include "extract/plan.h"
#include "sdk/additions.h"

namespace extract {

// The largest hard-linked file that is kept in memory for a second path in
// the same tarball (the largest one in Xcode 27.3 has 15 MB).
const uint64_t MaxHeldFileSize = 128u << 20;

// One tarball and what is needed to decide what goes into it.
struct Target {
  Target() : directory(0), rootTime(0) {}

  const OutputPlan *plan;
  size_t directory;
  std::unique_ptr<OutputFile> file;
  // The entries of the toolchain that 'additions' points to.
  std::shared_ptr<const std::vector<sdk::ToolchainEntry> > source;
  sdk::Additions additions;
  // The paths that the toolchain provides: an entry of the SDK with one of
  // these paths is left out.
  std::set<std::string> replaced;
  // The directories that must exist. Those that the SDK has were seen.
  std::set<std::string> wanted;
  std::set<std::string> seen;
  int64_t rootTime;
};

// A tarball that an entry is written to, and the entry.
struct Destination {
  Target *target;
  std::string rest;
};

class Router : public archive::CpioHandler {
public:
  Router(std::vector<std::unique_ptr<Target> > &targets, const Index &index,
         const std::string &app, const ExtractOptions &options)
      : targets(targets), index(index), app(app), options(options),
        open(false), symlink(false), failed(false),
        byDirectory(index.directories.size(), nullptr) {
    for (size_t i = 0; i < targets.size(); i++) {
      const OutputPlan &plan = *targets[i]->plan;
      routes[plan.platform + '\0' + index.directories[plan.directory].name] =
          i;
      byDirectory[plan.directory] = targets[i].get();
    }
  }

  Action entry(const archive::CpioEntry &e) override;
  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override;
  bool entryEnd(const archive::CpioEntry &e) override;

  // True if no entry whose data is wanted is half read.
  bool idle() const { return !open && !symlink; }

  bool hasFailed() const { return failed; }
  const std::string &message() const { return error; }

  // The additions of the toolchain and the directories that are missing.
  bool finishTarget(Target &target);

private:
  struct Active {
    Target *target;
    archive::TarEntry entry;
    // A tarball has one open entry at a time, so the second path of a file
    // in one tarball is written after the data is complete, from a copy.
    bool deferred;
  };

  archive::TarEntry tarEntry(const Target &target, const std::string &rest,
                             const archive::CpioEntry &e) const;
  void normalize(archive::TarEntry &entry, int64_t mtime) const;
  bool fail(const std::string &text);

  std::vector<std::unique_ptr<Target> > &targets;
  const Index &index;
  std::string app;
  const ExtractOptions &options;
  std::map<std::string, size_t> routes;
  bool open;    // tar entries with data are open
  bool symlink; // the target of a symbolic link is being read
  std::vector<Active> active;
  std::string linkText;
  bool failed;
  std::string error;
  std::vector<Target *> byDirectory;
  std::vector<uint8_t> held;
};

// The tarballs of a plan, with what the toolchain adds to each.
std::vector<std::unique_ptr<Target> > makeTargets(const Index &index,
                                                  const Plan &plan);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_ROUTER_H

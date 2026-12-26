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

#ifndef OSXCROSS_COMMON_CODESIGN_BUNDLE_VERIFY_H
#define OSXCROSS_COMMON_CODESIGN_BUNDLE_VERIFY_H

// Checking bundles and the code nested in them.

#include <string>
#include <vector>

#include "common/codesign/verify/signature.h"

namespace bundle {

struct VerifyResult {
  VerifyResult() : nestedCodeModified(false), invalidSymlink(false) {}

  bool isValid() const {
    return code.status == verify::VALID && problems.empty();
  }

  verify::Result code;               // the main code, or nested code
  std::vector<std::string> problems; // of the sealed resources
  // The problems of the resources of this bundle, also if 'code' and
  // 'problems' are those of nested code that failed.
  std::vector<std::string> ownProblems;
  // The first problem is nested code that does not match its seal.
  bool nestedCodeModified;
  // The first problem is a symbolic link that --strict=symlinks rejects.
  bool invalidSymlink;
  std::string subcomponent;          // nested code that failed
  // "--prepared:<path>" and "--validated:<path>" for each nested code
  // that was checked, as Apple's codesign prints them from -vvv on.
  std::vector<std::string> progress;
};

// Checks a bundle: its main executable with Info.plist and CodeResources
// (or the files of detached.h), the files that CodeResources seals and
// the signatures of the nested code; with 'deep', the nested code
// completely, with the code nested in it. Paths in the result are
// absolute and keep Versions/Current, as with Apple's codesign. Apple's
// codesign checks nested code concurrently, so the order of its progress
// lines and which of several failures it reports changes from run to run;
// here they follow the order of the files.
bool verifyBundle(const std::string &path, bool deep,
                  const std::string &bundleVersion,
                  const verify::Options &codeOptions, VerifyResult &result,
                  std::string &error);

} // namespace bundle

#endif // OSXCROSS_COMMON_CODESIGN_BUNDLE_VERIFY_H

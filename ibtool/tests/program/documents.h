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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_PROGRAM_DOCUMENTS_H
#define OSXCROSS_IBTOOL_TESTS_PROGRAM_DOCUMENTS_H

// The documents in tests/data/, for the tests that take each of them.

#include <vector>

struct TestDocument {
  const char *path;
  // The name of Apple's output beside it, before "@<target>.txt".
  const char *reference;
  bool storyboard, ios;
};

extern const std::vector<TestDocument> TestDocuments;

// A document of iOS with this is refused before iOS 15.0, and the tests take
// it from there on.
const char *const OnlyFromIos15 = "buttonConfiguration";

#endif // OSXCROSS_IBTOOL_TESTS_PROGRAM_DOCUMENTS_H

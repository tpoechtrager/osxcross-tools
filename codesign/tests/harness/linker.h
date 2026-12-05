/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_LINKER_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_LINKER_H

// Mach-O files linked by a real Clang with ld64.lld, without an SDK: the
// programs have no libraries and start at main. CODESIGN_TEST_CLANG names
// the bin directory; the tests are skipped without it.

#include <string>
#include <vector>

namespace harness {

// Compiles and links 'source' (C) into ut::tmpDir()/output with the given
// Clang arguments, such as {"-target", "arm64-apple-macos11"}. Returns the
// path of the output.
std::string linkMachO(const std::string &output,
                      const std::vector<std::string> &args,
                      const std::string &source =
                          "int main(void) { return 0; }\n");

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_LINKER_H

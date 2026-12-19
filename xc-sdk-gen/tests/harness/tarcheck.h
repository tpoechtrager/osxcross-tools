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

#ifndef XC_SDK_GEN_TESTS_HARNESS_TARCHECK_H
#define XC_SDK_GEN_TESTS_HARNESS_TARCHECK_H

// Checks a tarball with tests/scripts/check-tar.py, which reads it with
// Python's tarfile.

#include <string>
#include <vector>

namespace harness {

// True if the tarball has exactly what the expectation file lists. 'problems'
// receives the output of the script. 'attributes' is the optional third
// argument of the script (a file).
bool checkTar(const std::string &tarball, const std::string &expectation,
              std::string &problems,
              const std::string &attributes = std::string());

// True if the tarball has the entries of the directory 'source' below 'name'
// (tests/scripts/compare-tree-tar.py, which reads the tarball with Python's
// tarfile and the directory with os.walk). 'options' are further arguments of
// the script: "--add <directory>:<path>" and "--reproducible".
bool compareTreeTar(const std::string &tarball, const std::string &name,
                    const std::string &source,
                    const std::vector<std::string> &options,
                    std::string &problems);

} // namespace harness

#endif // XC_SDK_GEN_TESTS_HARNESS_TARCHECK_H

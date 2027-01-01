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

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_COMPARE_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_COMPARE_H

// Whether two products of ibtool are the same, apart from what differs
// between runs of Apple's tool and the tolerances of harness/frames.h,
// harness/outlet-order.h and harness/storages.h.

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace harness {

struct Comparison {
  std::vector<std::string> differences; // the first ones of each file
  // How often each tolerance was needed, by its name.
  std::map<std::string, size_t> tolerated;

  bool same() const { return differences.empty(); }
};

// Compares the files or folders at 'reference' and 'ours'. 'document' names
// the XIB that both were made from, or is empty; only with it the frames of
// harness/frames.h are tolerated.
void compareProducts(const std::string &reference, const std::string &ours,
                     Comparison &comparison,
                     const std::string &document = std::string());

// The files at 'path' as text, for the expected outputs in tests/data/. What
// differs between runs of Apple's tool is normalized as compareProducts()
// tolerates it. False if a file cannot be read or a NIB cannot be rebuilt.
// 'reference' says that Apple's tool wrote the files, whose color profiles are
// left out; in our own, a color profile makes it false.
bool writeProductsText(const std::string &path, std::string &text,
                       bool reference);

// The rows of a list of pairs: "<reference> TAB <ours>". False for a file that
// cannot be read, has no rows or a row of another form.
bool readList(const std::string &path,
              std::vector<std::pair<std::string, std::string>> &rows,
              std::string &error);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_COMPARE_H

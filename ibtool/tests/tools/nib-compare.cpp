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

// Compares two products of ibtool, such as Apple's and ours.
//
// usage: nib-compare [--document <file>] <reference> <ours>
//                    (the frame tolerance needs the XIB, see harness/frames.h)
//        nib-compare --list <file>   each line: <reference> TAB <ours>
//
// Prints the differences and how often each tolerance was needed, in --list
// mode a line "same <n>" or "different <n>" for each pair first. Exits with 1
// if something is different, with 2 for a list that cannot be used.

#include <cstdio>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "harness/compare.h"

namespace {

int compare(const std::string &reference, const std::string &ours,
            harness::Comparison &total, size_t line,
            const std::string &document = std::string()) {
  harness::Comparison comparison;
  harness::compareProducts(reference, ours, comparison, document);
  if (line)
    std::cout << (comparison.same() ? "same " : "different ") << line << "\n";
  for (const std::string &difference : comparison.differences)
    std::cout << "  " << difference << "\n";
  for (const auto &entry : comparison.tolerated)
    total.tolerated[entry.first] += entry.second;
  return comparison.same() ? 0 : 1;
}

} // unnamed namespace

int main(int argc, char **argv) {
  harness::Comparison total;
  int status = 0;
  if (argc == 3 && std::string(argv[1]) == "--list") {
    std::vector<std::pair<std::string, std::string>> rows;
    std::string error;
    if (!harness::readList(argv[2], rows, error)) {
      std::cerr << "nib-compare: " << error << "\n";
      return 2;
    }
    for (size_t i = 0; i < rows.size(); ++i)
      status |= compare(rows[i].first, rows[i].second, total, i + 1);
  } else if (argc == 3) {
    status = compare(argv[1], argv[2], total, 0);
  } else if (argc == 5 && std::string(argv[1]) == "--document") {
    status = compare(argv[3], argv[4], total, 0, argv[2]);
  } else {
    std::cerr << "usage: nib-compare [--document <file>] <reference> <ours>\n";
    return 2;
  }
  for (const auto &entry : total.tolerated)
    std::cout << "tolerance " << entry.first << ": " << entry.second << "\n";
  return status;
}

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

#ifndef OSXCROSS_IBTOOL_DOCUMENT_PROBLEMS_H
#define OSXCROSS_IBTOOL_DOCUMENT_PROBLEMS_H

// Why a document cannot be compiled.

#include <string>
#include <vector>

namespace document {

class Node;

struct Problem {
  std::string id; // of the object that the problem is about; may be empty
  std::string message;
};

class Problems {
public:
  // About the object that 'node' is or is in.
  void add(const Node &node, const std::string &message);
  void add(const std::string &message);

  bool empty() const { return problems.empty(); }
  // Each problem once, in the order of add().
  const std::vector<Problem> &get() const { return problems; }

private:
  void add(Problem problem);

  std::vector<Problem> problems;
};

} // namespace document

#endif // OSXCROSS_IBTOOL_DOCUMENT_PROBLEMS_H

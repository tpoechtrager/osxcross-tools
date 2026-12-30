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

#include "document/problems.h"

#include "document/document.h"

namespace document {

namespace {
// Enough to show what a document needs; a file of unknown elements would give
// one problem for each of them.
const size_t MaxProblems = 100;
} // unnamed namespace

void Problems::add(Problem problem) {
  if (problems.size() >= MaxProblems)
    return;
  for (const Problem &other : problems)
    if (other.id == problem.id && other.message == problem.message)
      return;
  problems.push_back(problem);
}

void Problems::add(const Node &node, const std::string &message) {
  const Node *object = &node;
  while (object && object->getID().empty())
    object = object->getParent();
  add(Problem{object ? object->getID() : std::string(), message});
}

void Problems::add(const std::string &message) {
  add(Problem{std::string(), message});
}

} // namespace document

/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_UIKIT_VARIATIONS_H
#define OSXCROSS_IBTOOL_UIKIT_VARIATIONS_H

// The <variation> elements of a document and their keys and masks.

#include <tuple>
#include <vector>

#include "document/reader.h"

namespace uikit {

// The traits of one key, 0 for one that it does not name.
struct Traits {
  int idiom = 0, horizontal = 0, vertical = 0;

  bool isDefault() const { return !idiom && !horizontal && !vertical; }

  // The records of a property are in the descending order of this, those of a
  // mask in the ascending one: first how many traits, then which, vertical
  // above idiom and horizontal above vertical, then their values.
  std::tuple<int, int, int, int> getRank() const {
    return std::make_tuple(
        (idiom != 0) + (horizontal != 0) + (vertical != 0),
        (horizontal ? 4 : 0) + (vertical ? 2 : 0) + (idiom ? 1 : 0),
        vertical, horizontal);
  }
};

// One <variation> of an element.
struct Variation {
  const document::Node *node;
  Traits traits;
};

// What one <mask> includes and excludes.
struct Mask {
  std::vector<const document::Node *> included, excluded;
};

// The children of 'node' with this name.
std::vector<const document::Node *> findChildren(const document::Node &node,
                                                 const char *name);

// The <mask> of this key in a variation, or null.
const document::Node *findMask(const document::Node &variation,
                               const char *key);

// The elements that a mask of 'node' can name: those in its list 'list'.
std::vector<const document::Node *> getCandidates(const document::Node &node,
                                                  const char *list);

// The objects of 'mask', each one of 'candidates' and named once.
Mask readMask(const document::Node &mask,
              const std::vector<const document::Node *> &candidates,
              document::Problems &problems);

// The variations of 'node', without those with a key that is not supported or
// repeated, which are problems.
std::vector<Variation> readVariations(const document::Node &node,
                                      document::Problems &problems);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_VARIATIONS_H

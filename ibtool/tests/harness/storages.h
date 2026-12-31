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

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_STORAGES_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_STORAGES_H

// The tolerance of repeated trait storages.
//
// Apple's ibtool lists the same storage in UITraitStorages several times, one
// to six times for one property of one object, and applying it again changes
// nothing in UIKit (measured in the simulator). The number is not derived from
// the document: a stack view with a spacing variation in a scroll view gets
// three copies when a constraint goes from the root view to the content of
// the scroll view, and one without that constraint.

#include "harness/nib-model.h"

namespace harness {

// For each UITraitStorages array: if ours has every storage of the reference,
// in the order of their first occurrences, none more often and some less often,
// the repetitions go from both, with the objects that only they used. A storage
// is a repetition if object, key path and all records equal those of an earlier
// one; a property that has storages with different records anywhere in the
// archive keeps them all. An archive gets no tolerance at all if lists share
// an array, if a storage has a cycle or is too deep, or if an unused object
// refers to what would go. Returns how many copies the reference had more than
// ours.
size_t removeStorageCopies(Tree &reference, Tree &ours);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_STORAGES_H

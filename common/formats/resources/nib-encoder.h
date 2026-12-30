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

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_NIB_ENCODER_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_NIB_ENCODER_H

// Turns an object graph into a NIB archive (nib-archive.h).

#include <string>

#include "common/base/util/bytes.h"
#include "common/formats/resources/object-graph.h"

namespace resources {

// The form of sets, and the trailer "LNE\0" of UIKit.
enum NibVariant { NIB_APPKIT, NIB_UIKIT };

// Numbers the objects from 'root' on, depth first along the keys in the order
// of the class rules, and writes them. Objects of shared classes with equal
// values are written once. A conditional reference to an object that nothing
// else reaches becomes nil. The tables of the classes and keys are in the
// order of first use. Fails if the graph has an error.
bool encodeNib(const Graph &graph, const Object &root, NibVariant variant,
               util::Bytes &data, std::string &error);

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_NIB_ENCODER_H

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

#ifndef OSXCROSS_IBTOOL_APPKIT_INSPECTOR_CONNECTORS_H
#define OSXCROSS_IBTOOL_APPKIT_INSPECTOR_CONNECTORS_H

// What the identity inspector of the editor gives an object: the runtime
// attributes and the texts for accessibility.

#include <vector>

#include "nib/builder.h"

namespace appkit {

// Adds the connector that sets the key paths of 'object', the one of 'node',
// to the values, both NSArrays, to those of 'builder'.
void addRuntimeAttributeConnector(const document::Node &node,
                                  resources::Object &object,
                                  resources::Object &values,
                                  resources::Object &paths,
                                  nib::Builder &builder);

// Adds the connectors of the <userDefinedRuntimeAttributes> to those of
// 'builder'.
void readRuntimeAttributes(nib::Builder &builder);

// The connectors of the <accessibility> elements, in the order of the archive.
std::vector<resources::Object *>
makeAccessibilityConnectors(nib::Builder &builder);

// Refuses both elements in a NIB of a prototype view, where they were not
// measured.
void refuseInspectorElements(nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_INSPECTOR_CONNECTORS_H

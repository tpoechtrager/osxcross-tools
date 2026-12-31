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

#ifndef OSXCROSS_IBTOOL_UIKIT_PROXIES_H
#define OSXCROSS_IBTOOL_UIKIT_PROXIES_H

// The objects that a XIB only stands in for: the File's Owner and the First
// Responder.

#include "nib/builder.h"

namespace uikit {

resources::Object *makeProxy(resources::Graph &graph, const std::string &name);

// The create and the fill function of <placeholder>.
resources::Object *makeProxyObject(document::Reader &reader,
                                   const nib::Element &element,
                                   nib::Builder &builder);
void fillProxyObject(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_PROXIES_H

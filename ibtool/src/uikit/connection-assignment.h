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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONNECTION_ASSIGNMENT_H
#define OSXCROSS_IBTOOL_UIKIT_CONNECTION_ASSIGNMENT_H

// Which NIBs of a storyboard get each connection.

#include <vector>

#include "document/document.h"
#include "document/problems.h"
#include "uikit/storyboard.h"

namespace uikit {

// The node and everything below it, in the order of the document, but as
// Apple's ibtool has the segues of prototypes: those of a cell before those of
// its views, and a header before a footer.
void collectNodes(const document::Node &node,
                  std::vector<const document::Node *> &nodes);

// Adds the connections of a storyboard to its archives, with the objects of
// other NIBs that they name. One that no NIB can hold as Apple's ibtool does is
// a problem.
void assignConnections(const std::vector<Connection> &connections,
                       document::Problems &problems, Storyboard &storyboard);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTION_ASSIGNMENT_H

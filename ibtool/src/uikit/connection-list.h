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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONNECTION_LIST_H
#define OSXCROSS_IBTOOL_UIKIT_CONNECTION_LIST_H

// The entries of the <connections> of the document, as a list that is made
// before any NIB. It counts nothing as read.

#include <string>
#include <vector>

#include "document/document.h"
#include "document/problems.h"

namespace uikit {

// An entry of <connections> that a NIB records.
struct Connection {
  enum Kind { OUTLET, COLLECTION, ACTION, SEGUE, EMBED, TEMPLATE };
  // SEGUE is the action that triggers a segue. EMBED is the outlet
  // "containerView" of the template of an embed segue, whose source and
  // destination are both the <containerView>. TEMPLATE is the outlet of a
  // prototype cell to the template of its segue.
  Kind kind;
  const document::Node *node; // the <outlet>, <action> or <segue> itself
  const document::Node *source;
  // Null if the document has no such object. For SEGUE and TEMPLATE, the
  // <segue> itself, which stands for its template.
  const document::Node *destination;
};

// The name of the outlet of a cell to the template of its segue.
const char *getTemplateOutlet(const document::Node &segue);

// Appends the outlets, outlet collections and actions of 'list', the
// <connections> of 'source', and refuses the ones that cannot stand together.
void readConnectionList(const document::Node &source,
                        const document::Node &list,
                        const document::Document &document,
                        document::Problems &problems,
                        std::vector<Connection> &connections);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONNECTION_LIST_H

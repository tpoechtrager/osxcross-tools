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

#ifndef OSXCROSS_IBTOOL_UIKIT_SEGUES_H
#define OSXCROSS_IBTOOL_UIKIT_SEGUES_H

// The segues of a storyboard. Each is a template in the NIB of the controller
// whose scene has it, and one that a button or a recognizer triggers has the
// action "perform:" to it.

#include <cstdint>
#include <string>

#include "nib/builder.h"
#include "uikit/storyboard.h"

namespace uikit {

// The class of the template of a <segue>, or null for a kind that is not
// supported.
const char *getSegueClass(const document::Node &segue);

// The events of the action that a segue adds to the element that has it.
int64_t getTriggerEvents(const document::Node &source);

// The name that the builder of a NIB knows if a segue with a
// destinationCreationSelector leads to the controller.
std::string getCreatedName(const document::Node &controller);

// The name by which the builder of a NIB knows the list of the templates of a
// controller.
std::string getSegueTemplatesName(const document::Node &controller);

// Refuses the segues whose output was not measured.
void checkSegues(const Storyboard &storyboard,
                 const document::Document &document,
                 document::Problems &problems);

// The template of 'segue'. 'destination' is the NSString with the name of the
// NIB of its destination, or null for an unwind segue.
resources::Object *makeSegueTemplate(const document::Node &segue,
                                     resources::Object *destination,
                                     nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_SEGUES_H

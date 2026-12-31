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

#ifndef OSXCROSS_IBTOOL_APPKIT_BUTTON_CELLS_H
#define OSXCROSS_IBTOOL_APPKIT_BUTTON_CELLS_H

// What NSButtonCell and NSPopUpButtonCell share.

#include <string>

#include "appkit/controls.h"

namespace appkit {

struct ButtonLook {
  uint32_t flags, flags2; // of NSButtonFlags and NSButtonFlags2
  int bezelStyle;         // NSBezelStyle
  int type;               // NSAuxButtonType
  bool box;               // whether it is a check box or radio button
  bool bezel;             // of "borderStyle", a bit of NSCellFlags
};

// Reads the behavior, the bezel style and what else decides the look of a
// button, and sets the priorities of the control in 'look'. 'type' is that of
// the cell.
ButtonLook readButtonLook(document::Reader &cell, const std::string &type,
                          CellLook &look, nib::Builder &builder);

// Whether "type" is one that Interface Builder writes.
void checkButtonType(document::Reader &cell, const std::string &type);

// The keys that every button cell has, those of a search field too. Of 'look',
// only the flags, the bezel style and the type.
void setButtonKeys(resources::Object &object, const ButtonLook &look,
                   const std::string &keyEquivalent, nib::Builder &builder);

// The keys from NSButtonFlags to NSAuxButtonType. 'box' is the image of a
// check box or radio button, else null. Apple's ibtool translates the
// alternate title of a button, but not that of a pop-up button.
void fillButtonKeys(document::Reader &cell, resources::Object &object,
                    const ButtonLook &look, resources::Object *box,
                    bool translate, nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_BUTTON_CELLS_H

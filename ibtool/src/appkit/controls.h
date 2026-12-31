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

#ifndef OSXCROSS_IBTOOL_APPKIT_CONTROLS_H
#define OSXCROSS_IBTOOL_APPKIT_CONTROLS_H

// What all controls and their cells share.

#include "appkit/flags.h"
#include "appkit/views.h"
#include "nib/builder.h"

namespace appkit {

// The bits of NSCellFlags that several cells have.
const uint32_t CellStateOn = 0x80000000;
const uint32_t CellBezel = 0x400000; // of a button
const uint32_t CellDisabled = 0x20000000;
const uint32_t CellAlways = 0x4000000;
const uint32_t CellContinuous = 0x80000;

// The attributes of a cell that the control has too.
struct CellValues {
  int64_t alignment;        // NSControlTextAlignment
  int64_t lineBreakMode;    // NSControlLineBreakMode
  int64_t size;             // NSControlSize
  bool continuous, enabled, refusesFirstResponder, singleLine;
  bool large; // NSControlSize stays 0 for it
};

// What a control needs to know of its cell.
struct CellLook : nib::Note {
  CellValues values;
  int hugging = 750; // the vertical priority of the control
  int horizontalHugging = 250;
  uint32_t viewFlags = 0; // bits of NSvFlags of the control
  // NSControlSendActionMask of a continuous control
  int64_t actionMask = 65540;
  int64_t idleMask = 4; // and of another one
  int64_t writingDirection = -1;
  bool emptySubviews = false; // of a control that has a list without views
};

// Reads the common values of a cell and keeps them for its control. The
// large size is refused unless the caller has measured its cell.
CellLook &readCell(document::Reader &cell, nib::Builder &builder,
                   bool largeSize = false);

// The keys that the large size adds to a cell and its control.
void setLargeSize(resources::Object &object, const CellValues &values);

// Their bits in NSCellFlags and NSCellFlags2.
void setCellBits(const CellValues &values, Flags &flags, Flags &flags2);

// The attributes of a cell that only go into its flags. 'withState' is false
// for a cell whose state the caller reads.
void readCellFlags(document::Reader &cell, Flags &flags, Flags &flags2,
                   bool withState = true);

// Compiles the cell of a control, whose element name is 'element', and
// returns what its control needs; null, with a problem, without it.
const CellLook *compileCell(document::Reader &reader,
                            resources::Object &object, const char *element,
                            nib::Builder &builder);

// The identifier of a control, which its cell has too.
void fillIdentifier(document::Reader &reader, resources::Object &object,
                    const char *element, nib::Builder &builder);

// The keys of a control and of its view.
void fillControlKeys(document::Reader &reader, resources::Object &object,
                     const CellLook &cell, const ViewClass &view,
                     nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONTROLS_H

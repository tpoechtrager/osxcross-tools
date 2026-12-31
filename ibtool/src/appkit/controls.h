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

#include <functional>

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
  bool dataSource = false;    // of a combo box that gets its items from one
};

// The common attributes that not every kind of cell has.
enum CellAttributes {
  LargeSize = 1, // "controlSize" can be "large"
  LineBreakMode = 2,
  SingleLineMode = 4,
};

// Reads the common values of a cell and keeps them for its control.
// 'attributes' are the CellAttributes that were measured for such a cell: the
// large size is refused without its bit, and the others stay unread.
CellLook &readCell(document::Reader &cell, nib::Builder &builder,
                   int attributes);

// The keys that the large size adds to a cell and its control.
void setLargeSize(resources::Object &object, const CellValues &values);

// Their bits in NSCellFlags and NSCellFlags2.
void setCellBits(const CellValues &values, Flags &flags, Flags &flags2);

// The attributes of a cell that only go into its flags. 'withState' is false
// for a cell whose state the caller reads.
void readCellFlags(document::Reader &cell, Flags &flags, Flags &flags2,
                   bool withState = true);

// A control with its compiled cell.
struct Control {
  const CellLook *look;    // null, with a problem, without a filled cell
  resources::Object *cell; // null without 'look'
};

// Compiles the cell of a control, whose element name is 'element', and writes
// the keys of the control and of its view, which 'view' gives from the look.
Control fillControl(document::Reader &reader, resources::Object &object,
                    const char *element,
                    const std::function<ViewClass(const CellLook &)> &view,
                    nib::Builder &builder);

// The identifier of a control, which its cell has too.
void fillIdentifier(document::Reader &reader, resources::Object &object,
                    const Control &control, nib::Builder &builder);

// The keys of a control and of its view, for one whose cell is not compiled.
void fillControlKeys(document::Reader &reader, resources::Object &object,
                     const CellLook &cell, const ViewClass &view,
                     nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONTROLS_H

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
const uint32_t CellDisabled = 0x20000000;
const uint32_t CellAlways = 0x4000000;
const uint32_t CellContinuous = 0x80000;

// The attributes of a cell that the control has too.
struct CellValues {
  int64_t alignment;        // NSControlTextAlignment
  int64_t lineBreakMode;    // NSControlLineBreakMode
  int64_t size;             // NSControlSize
  bool continuous, enabled, refusesFirstResponder, singleLine;
};

CellValues readCellValues(document::Reader &cell);

// Their bits in NSCellFlags and NSCellFlags2.
void setCellBits(const CellValues &values, Flags &flags, Flags &flags2);

// The attributes of a cell that only go into its flags.
void readCellFlags(document::Reader &cell, Flags &flags, Flags &flags2);

// Compiles the cell of the control and sets the keys of a control. 'element'
// is the element name of the cell.
void fillControlKeys(document::Reader &reader, resources::Object &object,
                     const char *element, const ViewClass &view,
                     nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_CONTROLS_H

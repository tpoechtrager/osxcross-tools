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

// NSProgressIndicator. Measured with Apple's ibtool 27.3. doubleValue and
// minValue are left unread: Apple's ibtool writes a value for either, and below
// some macOS a runtime attribute with it.

#include "appkit/elements.h"
#include "appkit/views.h"

namespace appkit {

namespace {

// Bits of NSpiFlags.
const int Always = 0x4004, Bezeled = 0x1, Indeterminate = 0x2, Small = 0x100,
          Mini = 0x200, Spinning = 0x1000, HiddenWhenStopped = 0x2000;

} // unnamed namespace

void fillProgressIndicator(document::Reader &reader, resources::Object &object,
                           nib::Builder &builder) {
  const ViewClass view = {0, 250, 750, false};
  fillViewKeys(reader, object, view, builder);

  int flags = Always;
  const document::Choice styles[] = {
      {"bar", 0}, {"spinning", Spinning}, {nullptr, 0}};
  const document::Choice sizes[] = {
      {"regular", 0}, {"small", Small}, {"mini", Mini}, {nullptr, 0}};
  if (!reader.has("style") || !reader.has("maxValue"))
    reader.refuseElement("without style or maxValue is not supported");
  const int style = reader.choice("style", styles, 0);
  const bool indeterminate = reader.flag("indeterminate", false);
  flags |= style | static_cast<int>(reader.choice("controlSize", sizes, 0));
  if (reader.flag("bezeled", true))
    flags |= Bezeled;
  if (indeterminate)
    flags |= Indeterminate;
  if (!reader.flag("displayedWhenStopped", true))
    flags |= HiddenWhenStopped;
  object.setInteger("NSpiFlags", flags);
  // Written as it is, also below the minimum of 0; what was not measured is
  // refused.
  const double maximum = reader.number("maxValue", 0);
  if (maximum < -100 || maximum > 100000)
    reader.refuse("maxValue");
  if (maximum)
    object.setNumber("NSMaxValue", maximum);
  else
    reader.refuseElement("with maxValue of 0 is not supported");
  // It has a layer with and without "wantsLayer", except that a spinning one
  // of unknown length without it sometimes has none; on what that depends was
  // not found.
  if (!reader.flag("wantsLayer", false)) {
    if (style == Spinning && indeterminate)
      reader.refuseElement("that spins without wantsLayer is not supported");
    object.setBoolean("NSViewIsLayerTreeHost", true);
  }
}

} // namespace appkit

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

// NSProgressIndicator. Measured with Apple's ibtool 27.3.

#include <algorithm>

#include "appkit/elements.h"
#include "appkit/inspector-connectors.h"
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
  // The value stays between the two limits, and above a minimum that is
  // larger than the maximum (measured 2027-01-01). A 0 is left out.
  const double minimum = reader.number("minValue", 0);
  if (minimum < -100 || minimum > 100000)
    reader.refuse("minValue");
  if (minimum)
    object.setNumber("NSMinValue", minimum);
  const double value = reader.number("doubleValue", 0);
  if (value < -100 || value > 100000)
    reader.refuse("doubleValue");
  double bounded = std::max(minimum, std::min(value, maximum));
  // In a storyboard a 0 that is left out comes back as a negative minimum
  // (measured at 10.13, 14.0 and 15.0).
  if (builder.getPass().head.storyboard && !bounded && minimum < 0)
    bounded = minimum;
  if (bounded) {
    object.setNumber("NSProgressIndicatorDoubleValue", bounded);
    // Below macOS 10.15 it is also set when the NIB is loaded.
    if (builder.getPass().target.deployment < target::Version(10, 15)) {
      resources::Graph &graph = builder.getGraph();
      resources::Object *values = graph.list("NSArray");
      values->append(graph.real(bounded));
      resources::Object *paths = graph.list("NSArray");
      paths->append(graph.text("NSString", "doubleValue"));
      addRuntimeAttributeConnector(reader.getNode(), object, *values, *paths,
                                   builder);
    }
  }
  // It has a layer with and without "wantsLayer", except that a spinning one
  // of unknown length without it sometimes has none. Small and mini ones had
  // one in every measured document (2027-01-01); for regular ones it depends
  // on the values in a way that is not known.
  if (!reader.flag("wantsLayer", false)) {
    if (style == Spinning && indeterminate && !(flags & (Small | Mini)))
      reader.refuseElement("of the regular size that spins without wantsLayer "
                           "is not supported");
    object.setBoolean("NSViewIsLayerTreeHost", true);
  }
}

} // namespace appkit

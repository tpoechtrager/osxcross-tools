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

// NSSlider, NSStepper and their cells.

#include "appkit/elements.h"

#include <algorithm>
#include <cmath>

#include "appkit/controls.h"
#include "appkit/fonts.h"

namespace appkit {

namespace {

// Bits of NSCellFlags.
const uint32_t ContinuousSlider = 0x40100;
const uint32_t RepeatingStepper = 0x40020;
// Of NSCellFlags2.
const uint32_t SendsOnEndEditing = 0x400000;
// Of NSvFlags: below macOS 15.0 a stepper without a focus ring says so.
const uint32_t NoFocusRing = 0x1000;
const target::Version NoFocusFlag(15, 0);
const int64_t SliderActionMask = 70;
const int64_t StepperActionMask = 65538;
// The most tick marks that were measured.
const int64_t MostTickMarks = 1000;

struct Range {
  double minimum, maximum, value; // the value lies between the two
};

Range readRange(document::Reader &cell) {
  Range range;
  range.minimum = cell.number("minValue", 0);
  range.maximum = cell.number("maxValue", 0);
  if (range.minimum > range.maximum)
    cell.refuse("minValue");
  range.value = std::max(range.minimum,
                         std::min(cell.number("doubleValue", 0),
                                  range.maximum));
  return range;
}

// Whether sums and products of such numbers are exact in a double, so that
// every way to compute the place of a tick gives the same one.
bool isExact(double value) {
  return std::fabs(value) <= 1e9 && value * 1024 == std::floor(value * 1024);
}

// Apple's ibtool moves the value of a slider that only allows the values of
// its 'ticks' to the nearest one; with one tick, that is in the middle of the
// range. False where the result is not certain: a value halfway between two
// ticks, or ticks at places that are not exact.
bool moveToTick(Range &range, int64_t ticks) {
  // The value at an end stays, also where the other ticks are not exact. At
  // the upper one only if adding the distances up gives it again.
  const double count = static_cast<double>(ticks - 1);
  const double length = range.maximum - range.minimum;
  if (ticks > 1) {
    // Apple's ibtool rounds min + count * step once, as fma() does.
    if (range.value == range.minimum ||
        (range.value == range.maximum &&
         range.minimum + length == range.maximum &&
         std::fma(count, length / count, range.minimum) == range.maximum))
      return true;
  }
  if (!isExact(range.minimum) || !isExact(range.maximum))
    return false;
  if (ticks == 1) {
    range.value = range.minimum + length / 2;
    return true;
  }
  const double step = length / count;
  if (!isExact(step) || step * count != length)
    return false;
  if (step == 0)
    return true;
  const double place = (range.value - range.minimum) / step;
  if (std::fabs(place - std::floor(place) - 0.5) < 1e-6)
    return false;
  range.value = range.minimum + std::floor(place + 0.5) * step;
  return true;
}

// The values that a stepper only writes if they are not 0.
void setNonZero(resources::Object &object, const char *key, double value) {
  if (value != 0)
    object.setNumber(key, value);
}

} // unnamed namespace

void fillSlider(document::Reader &reader, resources::Object &object,
                nib::Builder &builder) {
  const nib::Rect *frame = builder.findFrame(reader.getNode());
  const bool vertical = frame && frame->height > frame->width;
  const Control control = fillControl(
      reader, object, "sliderCell",
      [vertical](const CellLook &) {
        return ViewClass{0, vertical ? 750 : 250, vertical ? 250 : 750, false};
      },
      builder);
  if (!control.look)
    return;
  fillIdentifier(reader, control, builder);
  control.cell->setBoolean("NSVertical", vertical);
}

void fillSliderCell(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  Flags flags, flags2;
  CellLook &look = readCell(reader, builder, LargeSize);
  CellValues &values = look.values;
  look.actionMask = SliderActionMask;
  // The bit of a continuous slider is another one than that of other cells.
  CellValues bits = values;
  bits.continuous = false;
  setCellBits(bits, flags, flags2);
  flags.set(ContinuousSlider, values.continuous);
  readCellFlags(reader, flags, flags2);
  // Circular sliders are not supported.
  if (reader.has("sliderType"))
    reader.expect("sliderType", "linear");

  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  setLargeSize(object, values);
  object.setObject("NSControlView", builder.getParent(reader.getNode()));
  Range range = readRange(reader);
  const int64_t ticks = reader.integer("numberOfTickMarks", 0);
  if (ticks < 0 || ticks > MostTickMarks)
    reader.refuse("numberOfTickMarks");
  const bool ticksOnly = reader.flag("allowsTickMarkValuesOnly", false);
  if (ticksOnly && ticks > 0 && ticks <= MostTickMarks &&
      !moveToTick(range, ticks))
    reader.refuseElement("with this value between its tick marks is not "
                         "supported");
  object.setNumber("NSMaxValue", range.maximum);
  object.setNumber("NSMinValue", range.minimum);
  object.setNumber("NSValue", range.value);
  object.setNumber("NSAltIncValue", 0);
  object.setInteger("NSNumberOfTickMarks", ticks);
  // "left" and "right" are those of a vertical slider.
  const document::Choice positions[] = {
      {"below", 0}, {"above", 1}, {"right", 0}, {"left", 1}, {nullptr, 0}};
  object.setInteger("NSTickMarkPosition",
                    reader.choice("tickMarkPosition", positions, 0));
  object.setBoolean("NSAllowsTickMarkValuesOnly", ticksOnly);
}

void fillStepper(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  const Control control = fillControl(
      reader, object, "stepperCell",
      [&pass](const CellLook &cell) {
        // Below macOS 15.0 and without Auto Layout, only a stepper without a
        // focus ring has the list of its subviews.
        // A storyboard from 15.0 on as well.
        const bool asOld = pass.head.storyboard &&
                           pass.target.deployment >= NoFocusFlag;
        const bool subviews =
            cell.viewFlags ||
            (!asOld && (pass.head.autolayout ||
                        pass.target.deployment >= NoFocusFlag));
        return ViewClass{cell.viewFlags, 750, 750, subviews};
      },
      builder);
  if (!control.look)
    return;
  fillIdentifier(reader, control, builder);
  // Apple's ibtool always writes these.
  object.setNumber("NSStepperMinValue", 0);
  object.setNumber("NSStepperMaxValue", 0);
  object.setNumber("NSStepperIncrement", 0);
  object.setBoolean("NSStepperWraps", false);
  object.setBoolean("NSStepperAutorepeat", false);
}

void fillStepperCell(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  Flags flags, flags2;
  CellLook &look = readCell(reader, builder, LargeSize);
  CellValues &values = look.values;
  look.actionMask = StepperActionMask;
  // A stepper is continuous if it repeats; "continuous" says nothing.
  const bool repeats = reader.flag("autorepeat", true);
  values.continuous = repeats;
  setCellBits(values, flags, flags2);
  flags.set(RepeatingStepper, repeats);
  readCellFlags(reader, flags, flags2);
  flags2.set(SendsOnEndEditing,
             reader.flag("sendsActionOnEndEditing", false));
  const document::Choice rings[] = {{"none", 1}, {nullptr, 0}};
  if (reader.choice("focusRingType", rings, 0) &&
      builder.getViewTarget() < NoFocusFlag)
    look.viewFlags = NoFocusRing;
  resources::Object *font = nullptr;
  if (reader.child("font", "font")) {
    font = readFont(reader, ButtonFontFlags, builder);
    flags.set(CellAlways);
  }

  object.setInteger("NSCellFlags", flags.value());
  object.setInteger("NSCellFlags2", flags2.value());
  if (font)
    object.setObject("NSSupport", font);
  setLargeSize(object, values);
  object.setObject("NSControlView", builder.getParent(reader.getNode()));
  if (const int64_t tag = reader.integer("tag", 0))
    object.setInteger("NSTag", tag);
  const Range range = readRange(reader);
  setNonZero(object, "NSValue", range.value);
  setNonZero(object, "NSMinValue", range.minimum);
  setNonZero(object, "NSMaxValue", range.maximum);
  const double increment = reader.number("increment", 1);
  if (!(increment > 0))
    reader.refuse("increment");
  object.setNumber("NSIncrement", increment);
  if (reader.flag("valueWraps", false))
    object.setBoolean("NSValueWraps", true);
  if (repeats)
    object.setBoolean("NSAutorepeat", true);
}

} // namespace appkit

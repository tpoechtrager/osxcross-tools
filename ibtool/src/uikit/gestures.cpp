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

#include "uikit/gestures.h"

#include <algorithm>
#include <limits>

#include "uikit/elements.h"

namespace uikit {

namespace {

const document::Choice Directions[] = {
    {"right", 1}, {"left", 2}, {"up", 4}, {"down", 8}, {nullptr, 0}};

// What every recognizer has. Only what differs from the usual value is in the
// NIB.
void setRecognizer(document::Reader &reader, resources::Object &object,
                   int64_t touchTypes) {
  if (!reader.flag("enabled", true))
    object.setBoolean("UIGestureRecognizer.disabled", true);
  if (!reader.flag("cancelsTouchesInView", true))
    object.setBoolean("UIGestureRecognizer.cancelsTouchesInView", false);
  if (reader.flag("delaysTouchesBegan", false))
    object.setBoolean("UIGestureRecognizer.delaysTouchesBegan", true);
  if (!reader.flag("delaysTouchesEnded", true))
    object.setBoolean("UIGestureRecognizer.delaysTouchesEnded", false);
  object.setInteger("UIGestureRecognizer.allowedTouchTypes", touchTypes);
  object.setBoolean("UIGestureRecognizer.requiresExclusiveTouchType", true);
}

// Direct, indirect, pencil and pointer touches.
const int64_t AllTouches = 15;

// A number of at least 'lowest'; 'usual' without the attribute.
int64_t readCount(document::Reader &reader, const char *attribute,
                  int64_t usual, int64_t lowest) {
  const int64_t number = reader.integer(attribute, usual);
  if (number >= lowest)
    return number;
  reader.refuse(attribute);
  return usual;
}

// The keys of pan recognizers, which those of screen edges have, too.
void setPanKeys(document::Reader &reader, resources::Object &object) {
  const int64_t minimum = readCount(reader, "minimumNumberOfTouches", 1, 0);
  if (minimum != 1)
    object.setInteger("UIPanGestureRecognizer.minimumNumberOfTouches",
                      minimum);
  // Without the attribute there is no maximum, which the largest number of
  // 32 bits says, too.
  const int64_t none = 0xffffffff;
  const int64_t maximum = readCount(reader, "maximumNumberOfTouches", none, 1);
  if (maximum != none)
    object.setInteger("UIPanGestureRecognizer.maximumNumberOfTouches", maximum);
  object.setInteger("UIPanGestureRecognizer.allowedScrollTypesMask", 0);
}

} // unnamed namespace

const char *getRecognizerClass(const std::string &element) {
  const nib::Element *found =
      nib::findElement(Elements, ElementCount, element);
  return found && (found->roles & nib::IsRecognizer) ? found->className
                                                     : nullptr;
}

std::vector<const document::Node *>
sortRecognizers(std::vector<const document::Node *> others) {
  std::reverse(others.begin(), others.end());
  std::stable_sort(
      others.begin(), others.end(),
      [](const document::Node *first, const document::Node *second) {
        const char *firstClass = getRecognizerClass(first->getName());
        const char *secondClass = getRecognizerClass(second->getName());
        return std::string(firstClass ? firstClass : "") <
               std::string(secondClass ? secondClass : "");
      });
  return others;
}

void fillTapRecognizer(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  setRecognizer(reader, object, AllTouches);

  resources::Object *tap = graph.make("UITapRecognizer", "UITapRecognizer");
  const struct {
    const char *attribute, *key;
  } counts[] = {
      {"numberOfTapsRequired", "UITapRecognizer.numberOfTapsRequired"},
      {"numberOfTouchesRequired", "UITapRecognizer.numberOfTouchesRequired"}};
  for (const auto &count : counts) {
    const int64_t number = readCount(reader, count.attribute, 1, 1);
    if (number > 1)
      tap->setInteger(count.key, number);
  }
  object.setObject("UITapGestureRecognizer._imp", tap);
}

void fillLongPressRecognizer(document::Reader &reader,
                             resources::Object &object,
                             nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  setRecognizer(reader, object, AllTouches);

  // The taps before the press: none without the attribute, while one is what
  // a tap recognizer has and is not written.
  resources::Object *tap = graph.make("UITapRecognizer", "UITapRecognizer");
  const int64_t taps = readCount(reader, "numberOfTapsRequired", 0, 0);
  if (taps != 1)
    tap->setInteger("UITapRecognizer.numberOfTapsRequired", taps);
  const int64_t touches = readCount(reader, "numberOfTouchesRequired", 1, 1);
  if (touches > 1) {
    tap->setInteger("UITapRecognizer.numberOfTouchesRequired", touches);
    object.setInteger("UILongPressGestureRecognizer.numberOfTouchesRequired",
                      touches);
  }
  object.setObject("UILongPressGestureRecognizer._imp", tap);

  const struct {
    const char *attribute, *key;
    double usual;
  } numbers[] = {
      {"minimumPressDuration",
       "UILongPressGestureRecognizer.minimumPressDuration", 0.5},
      {"allowableMovement", "UILongPressGestureRecognizer.allowableMovement",
       10}};
  for (const auto &number : numbers) {
    const double value = reader.number(number.attribute, number.usual);
    if (!(value >= 0 && value <= std::numeric_limits<float>::max()))
      reader.refuse(number.attribute);
    else if (value != number.usual)
      object.setNumber(number.key, static_cast<float>(value));
  }
}

void fillPanRecognizer(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  (void)builder;
  setRecognizer(reader, object, AllTouches);
  setPanKeys(reader, object);
}

void fillScreenEdgeRecognizer(document::Reader &reader,
                              resources::Object &object,
                              nib::Builder &builder) {
  // No touches of pointers.
  setRecognizer(reader, object, 11);
  setPanKeys(reader, object);

  int64_t edges = 0;
  if (const document::Node *node = reader.child("rectEdge", "edges")) {
    document::Reader flags(*node, builder.getPass().problems);
    const struct {
      const char *attribute;
      int64_t bit;
    } sides[] = {{"top", 1}, {"left", 2}, {"bottom", 4}, {"right", 8}};
    for (const auto &side : sides)
      if (flags.yes(side.attribute))
        edges |= side.bit;
  }
  object.setInteger("UIScreenEdgePanGestureRecognizer.edges", edges);
}

void fillSwipeRecognizer(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  (void)builder;
  setRecognizer(reader, object, AllTouches);
  const int64_t touches = readCount(reader, "numberOfTouchesRequired", 1, 1);
  if (touches > 1)
    object.setInteger("UISwipeGestureRecognizer.numberOfTouchesRequired",
                      touches);
  const int64_t direction = reader.choice("direction", Directions, 1);
  if (direction != 1)
    object.setInteger("UISwipeGestureRecognizer.direction", direction);
}

// A recognizer of pinches or rotations, which has no keys of its own.
void fillPlainRecognizer(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  (void)builder;
  setRecognizer(reader, object, AllTouches);
}

} // namespace uikit

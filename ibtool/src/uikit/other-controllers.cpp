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

#include "uikit/other-controllers.h"

#include <cmath>

#include "uikit/controllers.h"

namespace uikit {

namespace {

const document::Choice Transitions[] = {
    {"pageCurl", 0}, {"scroll", 1}, {nullptr, 0}};

const document::Choice Orientations[] = {
    {"horizontal", 0}, {"vertical", 1}, {nullptr, 0}};

// The mid location needs double-sided pages, which were not measured.
const document::Choice SpineLocations[] = {
    {"none", 0}, {"min", 1}, {"max", 3}, {nullptr, 0}};

const document::Choice Gravities[] = {
    {"AVLayerVideoGravityResizeAspect", 0},
    {"AVLayerVideoGravityResizeAspectFill", 1},
    {"AVLayerVideoGravityResize", 2},
    {nullptr, 0}};

} // unnamed namespace

bool isOtherController(const std::string &element) {
  return element == "hostingController" || element == "pageViewController" ||
         element == "avPlayerViewController";
}

void fillPlayerController(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  object.setBoolean("AVShowsPlaybackControls",
                    reader.flag("showsPlaybackControls", true));
  const int64_t gravity = reader.choice("videoGravity", Gravities, 0);
  object.setObject("AVVideoLayerGravity",
                   graph.text("NSString", Gravities[gravity].name));
  fillController(reader, object, builder);
}

void fillPageController(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder) {
  if (!reader.flag("autoresizesArchivedViewToFullSize", true))
    object.setBoolean("UIAutoresizesArchivedViewToFullSize", false);
  object.setInteger("UITransitionStyle",
                    reader.choice("transitionStyle", Transitions, 0));
  object.setInteger("UINavigationOrientation",
                    reader.choice("navigationOrientation", Orientations, 0));
  // Without one, Apple's ibtool takes the mid location and fails.
  if (!reader.has("spineLocation"))
    reader.refuseElement("without a spine location is not supported");
  object.setInteger("UISpineLocation",
                    reader.choice("spineLocation", SpineLocations, 0));
  const double spacing = reader.number("pageSpacing", 0);
  // How Apple's ibtool rounds a part of a point was not measured.
  if (spacing < 0 || spacing > 127 || spacing != std::floor(spacing))
    reader.refuse("pageSpacing");
  else
    object.setInteger("UIPageSpacing", static_cast<int64_t>(spacing));
  fillController(reader, object, builder);
}

} // namespace uikit

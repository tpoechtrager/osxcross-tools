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

#include "harness/frames.h"

#include <algorithm>
#include <cstdlib>

#include "common/base/util/file.h"
#include "document/document.h"

using resources::NibArchive;

namespace harness {

namespace {

std::string getAttribute(const document::Node &node, const char *name) {
  for (const auto &attribute : node.getAttributes())
    if (attribute.first == name)
      return attribute.second;
  return std::string();
}

bool parseNumber(const std::string &text, double &number) {
  char *end = nullptr;
  number = std::strtod(text.c_str(), &end);
  return !text.empty() && !*end;
}

bool collect(const document::Node &node, std::vector<Frame> &frames,
             bool &constrained) {
  if (node.getName() == "constraint" &&
      getAttribute(node, "placeholder") != "YES")
    constrained = true;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "rect" && child->getKey() == "frame") {
      Frame frame;
      if (!parseNumber(getAttribute(*child, "x"), frame.x) ||
          !parseNumber(getAttribute(*child, "y"), frame.y) ||
          !parseNumber(getAttribute(*child, "width"), frame.width) ||
          !parseNumber(getAttribute(*child, "height"), frame.height))
        return false;
      frames.push_back(frame);
    }
  for (const document::Node *child : node.getChildren())
    if (!collect(*child, frames, constrained))
      return false;
  return true;
}

// The value of 'key' in 'object', or null.
const NibArchive::Value *find(const NibArchive &archive, size_t object,
                              const std::string &key) {
  for (const NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return &value;
  return nullptr;
}

// The objects of NSObjectsKeys that are views.
std::vector<size_t> findViews(const NibArchive &archive) {
  std::vector<size_t> views;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const NibArchive::Value *list = find(archive, i, "NSObjectsKeys");
    if (!list || list->type != NibArchive::OBJECT)
      continue;
    for (const NibArchive::Value &value : archive.objects[list->integer].values)
      if (value.type == NibArchive::OBJECT &&
          find(archive, value.integer, "NSvFlags"))
        views.push_back(value.integer);
    break;
  }
  return views;
}

// The numbers of "{{x, y}, {width, height}}" or "{width, height}".
std::vector<double> parseNumbers(const util::Bytes &data) {
  std::string text = util::toString(data);
  for (char &c : text)
    if (c == '{' || c == '}' || c == ',')
      c = ' ';
  std::vector<double> numbers;
  const char *at = text.c_str();
  for (char *end = nullptr;; at = end) {
    const double number = std::strtod(at, &end);
    if (end == at)
      return numbers;
    numbers.push_back(number);
  }
}

// The frame value of a view: NSFrame, or NSFrameSize for an origin of 0.
struct Value {
  size_t at = 0;     // in the values of the view
  size_t string = 0; // the object of its text
  bool size = false; // NSFrameSize
  std::vector<double> numbers;
};

bool getFrame(const NibArchive &archive, size_t view, Value &frame) {
  const std::vector<NibArchive::Value> &values = archive.objects[view].values;
  for (size_t i = 0; i < values.size(); ++i) {
    const std::string &key = archive.keys[values[i].key];
    if ((key != "NSFrame" && key != "NSFrameSize") ||
        values[i].type != NibArchive::OBJECT)
      continue;
    const NibArchive::Value *bytes =
        find(archive, values[i].integer, "NS.bytes");
    if (!bytes)
      return false;
    frame.at = i;
    frame.string = values[i].integer;
    frame.size = key == "NSFrameSize";
    frame.numbers = parseNumbers(bytes->data);
    if (frame.numbers.size() != (frame.size ? 2u : 4u))
      return false;
    // The key has to fit the origin.
    return frame.size || frame.numbers[0] != 0 || frame.numbers[1] != 0;
  }
  return false;
}

size_t countReferences(const NibArchive &archive, size_t object) {
  size_t count = 0;
  for (const NibArchive::Object &entry : archive.objects)
    for (const NibArchive::Value &value : entry.values)
      if (value.type == NibArchive::OBJECT &&
          value.integer == static_cast<int64_t>(object))
        ++count;
  return count;
}

uint32_t addKey(NibArchive &archive, const std::string &key) {
  const auto found =
      std::find(archive.keys.begin(), archive.keys.end(), key);
  if (found != archive.keys.end())
    return found - archive.keys.begin();
  archive.keys.push_back(key);
  return archive.keys.size() - 1;
}

// Removes the keys that no value has.
void removeUnusedKeys(NibArchive &archive) {
  std::vector<bool> used(archive.keys.size());
  for (const NibArchive::Object &object : archive.objects)
    for (const NibArchive::Value &value : object.values)
      used[value.key] = true;
  std::vector<uint32_t> places(archive.keys.size());
  std::vector<std::string> keys;
  for (size_t i = 0; i < archive.keys.size(); ++i)
    if (used[i]) {
      places[i] = keys.size();
      keys.push_back(archive.keys[i]);
    }
  archive.keys = keys;
  for (NibArchive::Object &object : archive.objects)
    for (NibArchive::Value &value : object.values)
      value.key = places[value.key];
}

} // unnamed namespace

bool readFrames(const std::string &path, std::vector<Frame> &frames) {
  util::Bytes data;
  document::Document document;
  document::Problems problems;
  bool constrained = false;
  frames.clear();
  return util::readFile(path, data) && document.parse(data, problems) &&
         collect(document.getRoot(), frames, constrained) && constrained;
}

size_t tolerateFrames(const std::vector<Frame> &frames, Tree &reference,
                      const Tree &ours) {
  NibArchive &a = reference.archive;
  const NibArchive &b = ours.archive;
  const std::vector<size_t> views = findViews(b);
  if (views.size() != frames.size() || views != findViews(a))
    return 0;
  size_t count = 0;
  bool renamed = false;
  for (size_t i = 0; i < views.size(); ++i) {
    Value theirs, own;
    if (!getFrame(a, views[i], theirs) || !getFrame(b, views[i], own) ||
        theirs.at != own.at)
      continue;
    const Frame &frame = frames[i];
    const std::vector<double> expected =
        own.size ? std::vector<double>{frame.width, frame.height}
                 : std::vector<double>{frame.x, frame.y, frame.width,
                                       frame.height};
    // Ours is the frame of the document, in the key that its origin asks for.
    if (own.numbers != expected || own.size != (!frame.x && !frame.y))
      continue;
    if (theirs.size == own.size && theirs.numbers == own.numbers)
      continue;
    // A text that something else has too is not changed.
    if (countReferences(a, theirs.string) != 1)
      continue;
    NibArchive::Value &value = a.objects[views[i]].values[theirs.at];
    renamed = renamed || theirs.size != own.size;
    value.key = addKey(a, own.size ? "NSFrameSize" : "NSFrame");
    for (NibArchive::Value &bytes : a.objects[theirs.string].values)
      if (a.keys[bytes.key] == "NS.bytes")
        bytes.data = find(b, own.string, "NS.bytes")->data;
    ++count;
  }
  if (renamed)
    removeUnusedKeys(a);
  return count;
}

} // namespace harness

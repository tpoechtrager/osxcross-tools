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
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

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

// The frames below 'node': the views of 'views', which the nearest element
// around them with a frame has.
bool collect(const document::Node &node, std::vector<View> &views,
             bool &constrained) {
  if (node.getName() == "constraint" &&
      getAttribute(node, "placeholder") != "YES")
    constrained = true;
  View view;
  size_t frames = 0;
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "rect" && child->getKey() == "frame") {
      Frame &frame = view.frame;
      if (++frames > 1 ||
          !parseNumber(getAttribute(*child, "x"), frame.x) ||
          !parseNumber(getAttribute(*child, "y"), frame.y) ||
          !parseNumber(getAttribute(*child, "width"), frame.width) ||
          !parseNumber(getAttribute(*child, "height"), frame.height))
        return false;
    }
  for (const document::Node *child : node.getChildren())
    if (!collect(*child, frames ? view.views : views, constrained))
      return false;
  if (frames) {
    view.name = node.getName();
    view.key = node.getKey();
    views.push_back(std::move(view));
  }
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

// The object that the reference 'key' of 'object' leads to, or -1.
int64_t follow(const NibArchive &archive, size_t object,
               const std::string &key) {
  const NibArchive::Value *value = find(archive, object, key);
  return value && value->type == NibArchive::OBJECT ? value->integer : -1;
}

// The objects of a list.
std::vector<size_t> getEntries(const NibArchive &archive, int64_t list) {
  std::vector<size_t> entries;
  if (list >= 0)
    for (const NibArchive::Value &value : archive.objects[list].values)
      if (value.type == NibArchive::OBJECT)
        entries.push_back(value.integer);
  return entries;
}

// The class of an object, the original one of a swapped object.
std::string getClassName(const NibArchive &archive, size_t object) {
  std::string name = archive.classes[archive.objects[object].classIndex].name;
  if (!name.empty() && !name.back())
    name.pop_back();
  if (name != "NSClassSwapper")
    return name;
  const int64_t original = follow(archive, object, "NSOriginalClassName");
  const NibArchive::Value *bytes =
      original < 0 ? nullptr : find(archive, original, "NS.bytes");
  return bytes ? util::toString(bytes->data) : std::string();
}

bool isObjectOf(const NibArchive &archive, size_t object,
                const std::string &element) {
  const std::string name = getClassName(archive, object);
  if (element == "view" || element == "customView")
    return name == "NSView" || name == "NSCustomView";
  if (element.empty())
    return false;
  std::string expected = "NS" + element;
  expected[2] = static_cast<char>(std::toupper(expected[2]));
  return name == expected;
}

typedef std::map<size_t, Frame> Mapping; // by the object

bool mapViews(const NibArchive &archive, const std::vector<View> &views,
              const std::vector<size_t> &objects, Mapping &mapping);

// The object of 'view' and those of the views in it.
bool mapView(const NibArchive &archive, const View &view, size_t object,
             Mapping &mapping) {
  if (!isObjectOf(archive, object, view.name) ||
      !mapping.emplace(object, view.frame).second)
    return false;
  std::vector<View> subviews;
  std::vector<size_t> parts; // the objects of the views with a key
  for (const View &child : view.views) {
    if (child.key.empty()) {
      subviews.push_back(child);
      continue;
    }
    const char *key = child.key == "contentView"          ? "NSContentView"
                      : child.key == "horizontalScroller" ? "NSHScroller"
                      : child.key == "verticalScroller"   ? "NSVScroller"
                                                          : nullptr;
    const int64_t at = key ? follow(archive, object, key) : -1;
    if (at < 0 || !mapView(archive, child, at, mapping))
      return false;
    parts.push_back(at);
  }
  // Also a view without views in the document must have none.
  std::vector<size_t> objects =
      getEntries(archive, follow(archive, object, "NSSubviews"));
  objects.erase(std::remove_if(objects.begin(), objects.end(),
                               [&parts](size_t at) {
                                 return std::count(parts.begin(), parts.end(),
                                                   at) != 0;
                               }),
                objects.end());
  // An NSCustomView has them from the last to the first.
  if (getClassName(archive, object) == "NSCustomView")
    std::reverse(objects.begin(), objects.end());
  return mapViews(archive, subviews, objects, mapping);
}

bool mapViews(const NibArchive &archive, const std::vector<View> &views,
              const std::vector<size_t> &objects, Mapping &mapping) {
  if (views.size() != objects.size())
    return false;
  for (size_t i = 0; i < views.size(); ++i)
    if (!mapView(archive, views[i], objects[i], mapping))
      return false;
  return true;
}

// The objects of the views of 'archive'. Those in no other view are the ones
// of NSObjectsKeys with a frame and without a superview, in that order.
bool mapDocument(const NibArchive &archive, const std::vector<View> &views,
                 Mapping &mapping) {
  std::vector<size_t> roots;
  for (size_t i = 0; i < archive.objects.size(); ++i) {
    const int64_t list = follow(archive, i, "NSObjectsKeys");
    if (list < 0)
      continue;
    for (size_t object : getEntries(archive, list))
      if ((find(archive, object, "NSFrame") ||
           find(archive, object, "NSFrameSize")) &&
          !find(archive, object, "NSSuperview"))
        roots.push_back(object);
    break;
  }
  return mapViews(archive, views, roots, mapping);
}

bool readLiteral(const char *&at, const char *literal) {
  const size_t length = std::strlen(literal);
  if (std::strncmp(at, literal, length) != 0)
    return false;
  at += length;
  return true;
}

// Whether the text is the one that ibtool writes for the number.
bool isWritten(const std::string &text, double number) {
  char written[32];
  std::snprintf(written, sizeof(written), "%.17g",
                number == 0 ? 0.0 : number);
  return std::isfinite(number) && text == written;
}

// "{a, b}" at 'at'.
bool readPair(const char *&at, std::vector<double> &numbers) {
  if (!readLiteral(at, "{"))
    return false;
  for (const char *separator : {", ", "}"}) {
    char *end = nullptr;
    const double number = std::strtod(at, &end);
    if (end == at || !isWritten(std::string(at, end - at), number))
      return false;
    numbers.push_back(number);
    at = end;
    if (!readLiteral(at, separator))
      return false;
  }
  return true;
}

// The numbers of "{{x, y}, {width, height}}" or "{width, height}"; none for
// another text.
std::vector<double> parseNumbers(const util::Bytes &data) {
  const std::string text = util::toString(data);
  const char *at = text.c_str();
  std::vector<double> numbers;
  bool parsed;
  if (text.compare(0, 2, "{{") == 0)
    parsed = readLiteral(at, "{") && readPair(at, numbers) &&
             readLiteral(at, ", ") && readPair(at, numbers) &&
             readLiteral(at, "}");
  else
    parsed = readPair(at, numbers);
  if (!parsed || at != text.c_str() + text.size())
    numbers.clear();
  return numbers;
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

bool readFrames(const std::string &path, std::vector<View> &views) {
  util::Bytes data;
  document::Document document;
  document::Problems problems;
  bool constrained = false;
  views.clear();
  return util::readFile(path, data) && document.parse(data, problems) &&
         collect(document.getRoot(), views, constrained) && constrained;
}

size_t tolerateFrames(const std::vector<View> &views, Tree &reference,
                      const Tree &ours) {
  NibArchive &a = reference.archive;
  const NibArchive &b = ours.archive;
  Mapping mapping, theirMapping;
  if (!mapDocument(b, views, mapping) ||
      !mapDocument(a, views, theirMapping) ||
      mapping.size() != theirMapping.size() ||
      !std::equal(mapping.begin(), mapping.end(), theirMapping.begin(),
                  [](const Mapping::value_type &x,
                     const Mapping::value_type &y) {
                    return x.first == y.first;
                  }))
    return 0;
  size_t count = 0;
  bool renamed = false;
  for (const auto &entry : mapping) {
    const size_t view = entry.first;
    Value theirs, own;
    if (!getFrame(a, view, theirs) || !getFrame(b, view, own) ||
        theirs.at != own.at)
      continue;
    const Frame &frame = entry.second;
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
    NibArchive::Value &value = a.objects[view].values[theirs.at];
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

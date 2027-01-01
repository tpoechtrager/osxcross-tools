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

#ifndef OSXCROSS_IBTOOL_NIB_BUILDER_H
#define OSXCROSS_IBTOOL_NIB_BUILDER_H

// One NIB in the making: which elements belong to it and their objects.

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/resources/nib-encoder.h"
#include "common/formats/resources/object-graph.h"
#include "document/document.h"
#include "document/head.h"
#include "document/problems.h"
#include "document/reader.h"
#include "nib/frames.h"
#include "target/target.h"

namespace nib {

// The elements that go into one NIB: 'roots' and everything below them,
// except 'excluded' and everything below those, which belong to other NIBs.
struct Part {
  std::vector<const document::Node *> roots;
  std::vector<const document::Node *> excluded;
};

struct Element;

// What the function that fills an element has read and the one of the element
// around it needs too, so that each value is read in one place.
struct Note {
  virtual ~Note() {}
};

// What an element can be and where it may stand.
enum Role {
  AsObject = 1,  // an object of the document, in <objects>
  AsSubview = 2, // in the lists of subviews of any element that has them
  IsView = 4,    // it has a frame
  SendsActions = 8,
  HasAccessControl = 16, // "propertyAccessControl" changes nothing
  Anywhere = 32,         // the compiler of the platform checks the place
  HasToolTip = 64,
  OwnsConstraints = 128, // it can have a <constraints> list
  OwnSubviews = 256,     // its fill() adds its subviews
  MayBeEmpty = 512,      // its frame can have no width or height
  MayLackID = 1024,      // its fill() decides whether it needs an id
  IsRecognizer = 2048,   // a gesture recognizer
};

// What all NIBs of one pass share.
struct Pass {
  const document::Document &document;
  const document::Head &head;
  const target::Target &target;
  const resources::ClassRules &rules; // of the platform
  resources::NibVariant variant;
  const Element *elements;
  size_t elementCount;
  document::Problems &problems;
  const Frames &frames;
};

class Builder;

// How an element becomes an object.
struct Element {
  const char *name;      // "menuItem"
  const char *className; // "NSMenuItem"
  // Makes the object. Reads only what decides its class.
  resources::Object *(*create)(document::Reader &reader,
                               const Element &element, Builder &builder);
  // Null if create() does everything.
  void (*fill)(document::Reader &reader, resources::Object &object,
               Builder &builder);
  unsigned roles;
  // The places of an element that is a part of another one, separated by
  // spaces: "button/cell" is the child of a <button> with the key "cell",
  // "menu/items" one in the <items> of a <menu>, and "clipView/subviews" one
  // in the subviews of a <clipView>.
  const char *parts;
  // The lists of the element whose elements are its subviews, separated by
  // spaces; null without any.
  const char *subviewLists;
};

// The element of this name in the table, or null.
const Element *findElement(const Element *elements, size_t count,
                           const std::string &name);

// Whether the elements of the list 'name' of an element are its subviews.
bool hasSubviewList(const Element &element, const std::string &name);

// An object of 'className'; a custom class is a problem.
resources::Object *makePlain(document::Reader &reader, const Element &element,
                             Builder &builder);

// A connector that no connection of the document stands for.
struct Generated {
  const document::Node *source;
  int priority; // of early decoding, for the connectors of that kind
  resources::Object *connector;
};

class Builder {
public:
  // 'prototype': the NIB of a prototype view, inside of another one.
  Builder(const Pass &pass, const Part &part, bool prototype = false);

  const Pass &getPass() const { return pass; }
  resources::Graph &getGraph() { return graph; }
  bool contains(const document::Node &node) const;
  bool isPrototype() const { return prototype; }
  // The NIB of a prototype view or of a storyboard. Apple's ibtool writes some
  // keys in them that a XIB does not get, and images in them animate.
  bool isEmbedded() const { return prototype || pass.head.storyboard; }
  // A storyboard below macOS 15.0, where Apple's ibtool writes some keys of
  // views, menus and windows otherwise than in XIBs or from 15.0 on.
  bool isOldStoryboard() const {
    return pass.head.storyboard && !pass.head.ios &&
           pass.target.deployment < target::Version(15, 0);
  }
  // The deployment target that decides how a view is written. Apple's ibtool
  // writes the views of a storyboard of macOS as below 15.0 for every target.
  target::Version getViewTarget() const {
    const target::Version capped(14, 0);
    const target::Version &given = pass.target.deployment;
    return pass.head.storyboard && !pass.head.ios && capped < given ? capped
                                                                    : given;
  }
  // The object of a node of this NIB, null for others. Calls 'create' on
  // first use, so the order of uses does not matter.
  resources::Object *getObject(const document::Node &node);
  // The object that the node already has, or null. Makes none.
  resources::Object *findObject(const document::Node &node) const;
  // An object that stands at a node which is no element of this NIB, such as
  // a controller outside of it. Its <connections> are read if 'connected'.
  void setStandIn(const document::Node &node, resources::Object *object,
                  bool connected) {
    entries[node.getIndex()] =
        Entry{connected ? &node : nullptr, nullptr, object, true};
  }
  // The object of a node that is compiled as part of another one. It is not
  // an object of the document.
  void setPart(const document::Node &node, resources::Object *object) {
    parts[node.getIndex()] = object;
  }
  resources::Object *findPart(const document::Node &node) const {
    const auto at = parts.find(node.getIndex());
    return at == parts.end() ? nullptr : at->second;
  }
  // Calls 'fill' the first time. An element without a function is a
  // problem. Every object is filled by the function that
  // puts it into the archive.
  resources::Object *compile(const document::Node &node);
  // The nodes that have an object, in the order of the document.
  std::vector<const document::Node *> getNodes() const;
  // An object of this NIB that no element stands for, by name; null at
  // first.
  resources::Object *&getNamed(const std::string &name) { return named[name]; }
  // The parent of the object of a node in NSObjectsValues, null for the
  // File's Owner. Set by whoever compiles the node.
  void setParent(const document::Node &node, resources::Object *parent) {
    parents[node.getIndex()] = parent;
  }
  resources::Object *getParent(const document::Node &node) const;
  // The superview of the view of a node, null for one without. Set by the
  // element that the view is in.
  void setSuperview(const document::Node &node, resources::Object *view) {
    superviews[node.getIndex()] = view;
  }
  resources::Object *getSuperview(const document::Node &node) const;
  void setNote(const document::Node &node, std::unique_ptr<Note> note) {
    notes[node.getIndex()] = std::move(note);
  }
  // The note of an element that was filled, null for one without.
  const Note *findNote(const document::Node &node) const;
  // Registered by the function that compiles the source. The first are
  // attributes of an object, the second have to be decoded before all others.
  std::vector<Generated> &getAttributeConnectors() {
    return attributeConnectors;
  }
  std::vector<Generated> &getEarlyConnectors() { return earlyConnectors; }
  // The windows that are shown when the NIB is loaded.
  std::vector<resources::Object *> &getVisibleWindows() {
    return visibleWindows;
  }
  // The constraints that belong to a view of this NIB.
  std::vector<resources::Object *> &getConstraints(const document::Node &view) {
    return constraints[view.getIndex()];
  }
  // An element that stands for an object which the NIB does not have. A
  // reference to it finds none.
  void leaveOut(const document::Node &node) {
    entries[node.getIndex()] = Entry{&node, nullptr, nullptr, true};
  }
  // The views that a constraint is about.
  void setConstrained(const document::Node &view) {
    constrained.insert(view.getIndex());
  }
  bool isConstrained(const document::Node &view) const {
    return constrained.count(view.getIndex()) != 0;
  }
  // The frame that a view gets instead of that of the document.
  void setFrame(const document::Node &view, const Rect &frame) {
    placed[view.getIndex()] = frame;
  }
  const Rect *findFrame(const document::Node &view) const;
  // The views that a constraint which is no placeholder is about.
  void setBound(const document::Node &view) { bound.insert(view.getIndex()); }
  bool isBound(const document::Node &view) const {
    return bound.count(view.getIndex()) != 0;
  }
  // The views that do not resize with what holds them.
  void setFixedSize(const document::Node &view) {
    fixedSize.insert(view.getIndex());
  }
  bool isFixedSize(const document::Node &view) const {
    return fixedSize.count(view.getIndex()) != 0;
  }
  // The attributes of a view that equalities which are no placeholders give,
  // as bits by their number.
  void addGiven(const document::Node &view, unsigned attributes) {
    given[view.getIndex()] |= attributes;
  }
  unsigned getGiven(const document::Node &view) const {
    const auto at = given.find(view.getIndex());
    return at == given.end() ? 0 : at->second;
  }
  // The views with constraints of their own that are no placeholders.
  void setLaidOut(const document::Node &view) {
    laidOut.insert(view.getIndex());
  }
  bool isLaidOut(const document::Node &view) const {
    return laidOut.count(view.getIndex()) != 0;
  }
  // The views whose baseline a constraint is about.
  void setAligned(const document::Node &view) {
    aligned.insert(view.getIndex());
  }
  bool isAligned(const document::Node &view) const {
    return aligned.count(view.getIndex()) != 0;
  }
  // Reports objects that were used and never filled and elements of the NIB
  // that never became objects, then writes the archive. False if there are
  // problems.
  bool finish(const resources::Object &root, util::Bytes &data);

private:
  struct Entry {
    const document::Node *node;
    const Element *element;
    resources::Object *object;
    bool filled;
  };

  Entry *getEntry(const document::Node &node);
  bool fits(const document::Node &node, const Element &element) const;
  void findLeftOut(const document::Node &node) const;

  const Pass &pass;
  const Part &part;
  // Those of 'part', to look up a node.
  const std::set<const document::Node *> roots, excluded;
  const bool prototype;
  resources::Graph graph;
  std::map<size_t, Entry> entries; // by the position in the document
  std::map<std::string, resources::Object *> named;
  std::map<size_t, resources::Object *> parents;
  std::map<size_t, resources::Object *> superviews;
  std::map<size_t, std::unique_ptr<Note>> notes;
  std::map<size_t, Rect> placed;
  std::map<size_t, resources::Object *> parts;
  std::vector<resources::Object *> visibleWindows;
  std::vector<Generated> attributeConnectors, earlyConnectors;
  std::map<size_t, std::vector<resources::Object *>> constraints;
  std::set<size_t> constrained, aligned, bound, laidOut, fixedSize;
  std::map<size_t, unsigned> given;
};

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_BUILDER_H

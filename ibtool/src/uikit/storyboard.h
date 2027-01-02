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

#ifndef OSXCROSS_IBTOOL_UIKIT_STORYBOARD_H
#define OSXCROSS_IBTOOL_UIKIT_STORYBOARD_H

// A storyboard of iOS as Apple's ibtool sees it: its scenes, which controllers
// get a NIB, and which objects and connections each NIB has. The model is read
// once before any NIB is made. It has no resource objects, and it does not
// count anything as read: what a compiler does not support stays unread.

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/plist/plist.h"
#include "document/document.h"
#include "document/problems.h"
#include "nib/builder.h"
#include "uikit/connection-list.h"
#include "uikit/prototypes.h"

namespace uikit {

const size_t NoController = static_cast<size_t>(-1);
const size_t NoArchive = static_cast<size_t>(-1);

struct Scene {
  const document::Node *node;
  size_t controller; // NoController if it has none
  const document::Node *firstResponder; // or null
  std::vector<const document::Node *> exits;
  // The other objects beside the controller, in the order of the document.
  std::vector<const document::Node *> others;
  std::vector<size_t> segues; // in the order of Storyboard::segues
};

struct Controller {
  const document::Node *node;
  size_t scene;
  const document::Node *view; // the child with the key "view", or null
  const document::Node *refreshControl; // or null
  // The name of its NIB, also of a controller that has none.
  std::string name;
  bool reachable; // from the initial one or one with a storyboard identifier
  bool ownNib;    // reachable and has a NIB of its own
  bool inlined;   // written in the NIB of a parent
  bool external;  // a reference to another storyboard, reachable
  std::vector<size_t> children; // by relationship segues, in their order
  std::vector<const document::Node *> relationships; // those segues
  std::vector<size_t> incoming; // the Storyboard::segues that lead to it
  size_t archives[2];           // by Archive::Kind, NoArchive for none
};

// A <segue> with a destination. Relationship segues make children and no
// template.
struct Segue {
  const document::Node *node;
  const document::Node *source; // the element with the <connections>
  size_t scene;
  const document::Node *destination; // a controller or an exit
  bool relationship;
};

struct TopObject {
  enum Kind {
    CHILD_PLACEHOLDER, // a proxy for the storyboard of a child
    FILES_OWNER,
    FIRST_RESPONDER,
    STORYBOARD,
    OBJECT
  };
  Kind kind;
  // Of an OBJECT, the child of a CHILD_PLACEHOLDER and the <placeholder> of the
  // scene for a FIRST_RESPONDER, which can be null.
  const document::Node *node;
};

// A controller of a controller NIB: the principal one, or a child of it or of
// one of its children.
struct Member {
  const document::Node *node;
  size_t controller;
  size_t parent; // in Archive::members; 0 for the principal one
  const document::Node *relationship; // its segue, null for the principal one
  // The <segue>s that have a template, each with the name of the NIB of its
  // destination, which is null for an unwind segue. The name is that of the
  // Controller, which a storyboard can make long and many segues can lead to.
  std::vector<std::pair<const document::Node *, const std::string *>> segues;
  // Whether a segue with a destinationCreationSelector leads to the controller.
  bool created;
};

// One NIB of the compiled storyboard.
struct Archive {
  // A CELL is the NIB of a prototype inside of that of a view.
  enum Kind { CONTROLLER, VIEW, CELL };
  Kind kind;
  std::string name; // without ".nib"
  size_t controller;
  const document::Node *controllerNode = nullptr; // that one
  nib::Part part; // its roots and what below them belongs to other NIBs
  const document::Node *principal;
  std::vector<TopObject> topLevel;
  std::vector<Connection> connections;
  // Objects of other NIBs that the connections name. numberOutside() has the
  // order of the proxies for them.
  std::vector<const document::Node *> outside;
  // Of a controller NIB, depth first.
  std::vector<Member> members;
  // Of a view NIB, those of its prototypes: by host as the levels of the views
  // go, cells in the order of the document, then the header and the footer.
  std::vector<std::shared_ptr<Archive>> cells;
  // Of a CELL, what it is and the table or collection view that it is of.
  Prototype prototype{};
  const document::Node *host = nullptr;
};

struct Storyboard {
  std::vector<Scene> scenes;
  std::vector<Controller> controllers;
  // By scene; in one, those of the controller's own <connections> come first,
  // then the ones of the elements in it, which is the order of the templates.
  std::vector<Segue> segues;
  std::vector<Archive> archives;
  size_t initial = NoController;

  // The archive of this kind of the controller, or null.
  const Archive *findArchive(Archive::Kind kind, size_t controller) const;
  plist::Value makeInfo() const; // Info.plist
};

// False without <scenes>; anything else that is wrong is only a problem.
bool readStoryboard(const document::Document &document,
                    document::Problems &problems, Storyboard &storyboard);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_STORYBOARD_H

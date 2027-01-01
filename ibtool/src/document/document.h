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

#ifndef OSXCROSS_IBTOOL_DOCUMENT_DOCUMENT_H
#define OSXCROSS_IBTOOL_DOCUMENT_DOCUMENT_H

// The XML of an interface document as nodes with ids and parents. Which
// elements and attributes were read is recorded, so that the ones that nobody
// read are reported (see reader.h).

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "document/problems.h"

namespace document {

class Document;

class Node {
public:
  const std::string &getName() const { return name; }
  const std::string &getID() const { return id; }
  const std::string &getKey() const { return key; }
  const Node *getParent() const { return parent; }
  const std::vector<std::pair<std::string, std::string>> &
  getAttributes() const {
    return attributes;
  }
  // In the order of the document.
  const std::vector<const Node *> &getChildren() const { return children; }
  // The position of the node in the document.
  size_t getIndex() const { return index; }

private:
  friend class Document;
  friend class Reader;

  Node()
      : parent(nullptr), owner(nullptr), index(0), read(false),
        readText(false) {}

  std::string name, id, key, text;
  std::vector<std::pair<std::string, std::string>> attributes;
  const Node *parent;
  const Document *owner;
  std::vector<const Node *> children;
  size_t index;
  // What was read since beginPass().
  mutable bool read;
  mutable std::vector<bool> readAttributes;
  mutable bool readText;
};

class Document {
public:
  static const size_t MaxSize = 64 * 1024 * 1024;

  bool parse(const util::Bytes &data, Problems &problems);
  const Node &getRoot() const { return *nodes.front(); }
  const Node *find(const std::string &id) const;
  // The children of 'list' with this element name and "name", in their order.
  // The index of a list is made at its first use.
  const std::vector<const Node *> &findNamed(const Node &list,
                                             const std::string &element,
                                             const std::string &name) const;
  // Two FNV-1a hashes of the text of the document.
  const std::array<uint64_t, 2> &getHash() const { return hash; }
  // Forgets what was read.
  void beginPass();
  // Reports every element, attribute and text that was not read since
  // beginPass(), except the design-time names.
  void reportUnread(Problems &problems) const;

private:
  std::vector<std::unique_ptr<Node>> nodes; // in the order of the document
  std::map<std::string, const Node *> ids;
  std::array<uint64_t, 2> hash{};
  mutable std::map<const Node *,
                   std::map<std::pair<std::string, std::string>,
                            std::vector<const Node *>>>
      named;
};

} // namespace document

#endif // OSXCROSS_IBTOOL_DOCUMENT_DOCUMENT_H

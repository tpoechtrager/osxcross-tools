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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_DISTRIBUTION_EDIT_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_DISTRIBUTION_EDIT_H

// A Distribution that was written elsewhere. Its text stays as it is, with
// comments, CDATA sections and spacing: only the places that a product needs
// are changed or added. It may be UTF-8 or Latin-1 and may declare internal
// text entities; external declarations are refused.

#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/base/xml/scanner.h"
#include "common/formats/package/distribution.h"

namespace package {

class SuppliedDistribution {
public:
  SuppliedDistribution() : latin1(false) {}

  bool read(const std::string &text, std::string &error);

  // The identifiers of the pkg-refs of the choices that the choices-outline
  // of 'ui' (empty: the one without ui) names, each once, in order.
  std::vector<std::string> getPackageIds(const std::string &ui) const;

  // The URL of the package 'id': the text of the last pkg-ref with that id
  // that has text. False if there is none.
  bool getUrl(const std::string &id, std::string &url) const;

  // The files that welcome, license, readme, conclusion and background name,
  // in the order of the document.
  std::vector<std::string> getResourceFiles() const;

  // Names another file in the 'index'th of these places.
  void setResourceFile(size_t index, const std::string &file);

  // Writes what a product says of the package 'package', whose identifier
  // may differ from 'id': the reference to the member, the version, sizes and
  // bundles. getUrl() must have succeeded for 'id', and it is called once for
  // each. A packageIdentifier that names another package is an error.
  bool setPackage(const std::string &id, const DistributionPackage &package,
                  std::string &error);

  // Appends a <product>.
  void addProduct(const std::string &id, const std::string &version);

  // The changed document. It is read again to check it.
  bool write(std::string &text, std::string &error) const;

private:
  struct Node {
    Node() : start(), endTag(), empty(false), hasText(false) {}

    std::string name;
    // Values as UTF-8, and where each stands as written.
    std::vector<std::pair<std::string, std::string> > attributes;
    std::vector<xml::Span> values;
    xml::Span start;  // the start tag
    xml::Span endTag; // unless 'empty'
    bool empty;
    bool hasText; // with text that is not white space
    std::string content; // the text, without white space around it
    std::vector<Node> children;

    const std::string *find(const std::string &attribute) const;
  };

  struct Edit {
    size_t begin;
    size_t end;
    std::string text;
  };

  bool readEntities(const std::string &declaration,
                    std::map<std::string, std::string> &entities,
                    std::string &error) const;
  bool readTree(const xml::Settings &settings, std::string &error);

  // UTF-8 as the document writes it, escaped for text or for a value in
  // 'quote' quotes.
  std::string encode(const std::string &text, char quote) const;
  std::string fromDocument(const std::string &text) const;

  std::vector<const Node *> getChoices(const std::string &id) const;
  // The pkg-refs with this id, outside of choices or anywhere, in order.
  std::vector<const Node *> getReferences(const std::string &id,
                                          bool inChoices) const;

  // Sets an attribute in the start tag of 'node'.
  void setAttribute(const Node &node, const std::string &name,
                    const std::string &value);
  // Adds 'element' as the last child of 'parent'.
  void appendChild(const Node &parent, const xml::Element &element);
  void replace(size_t begin, size_t end, const std::string &text);
  // The white space at the start of the line of 'offset'.
  std::string indentOf(size_t offset) const;
  std::string serialize(const xml::Element &element,
                        const std::string &indent) const;

  std::string document;
  bool latin1;
  Node root;
  std::vector<Edit> edits;
};

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_DISTRIBUTION_EDIT_H

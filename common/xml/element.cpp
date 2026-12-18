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


#include "common/xml/element.h"

#include "common/util/text.h"

namespace xml {

namespace {

bool isSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// Reads the tokens into the tree.
class Builder {
public:
  Builder(const Settings &settings, Element &root, Error &error)
      : settings(settings), root(root), error(error), elements(0),
        haveRoot(false), haveDoctype(false) {}

  bool read(Scanner &scanner);

private:
  bool fail(Error::Code code, size_t offset);
  bool outside(const Token &token);
  bool readStart(Token &token);
  bool readEnd(const Token &token);
  bool readDoctype(const Token &token);

  const Settings &settings;
  Element &root;
  Error &error;
  // The open elements, the innermost last. A pointer stays valid while the
  // element is open: its parent gets no new child before that.
  std::vector<Element *> open;
  size_t elements;
  bool haveRoot;
  bool haveDoctype;
};

bool Builder::fail(Error::Code code, size_t offset) {
  error.code = code;
  error.offset = offset;
  error.start = offset;
  return false;
}

// A token that is not white space where no element is open: where the root
// element should start, or after it.
bool Builder::outside(const Token &token) {
  size_t offset = token.offset;

  if (token.kind == Token::TEXT) {
    size_t i = 0;

    while (i < token.size && isSpace(token.data[i]))
      i++;

    offset += i;
  }

  if (haveRoot)
    return fail(Error::DATA_AFTER_ROOT, offset);

  // A '<' that does not start an element is a name error, other text is not
  // an element.
  if (token.kind == Token::TEXT)
    return fail(Error::EXPECTED_ELEMENT, offset);

  return fail(Error::NAME_EXPECTED, offset + 1);
}

bool Builder::readStart(Token &token) {
  if (open.empty() && haveRoot)
    return fail(Error::DATA_AFTER_ROOT, token.offset);

  if (open.size() + 1 > settings.maxDepth)
    return fail(Error::TOO_DEEP, token.offset);

  if (++elements > settings.maxElements && settings.maxElements != 0)
    return fail(Error::TOO_MANY_ELEMENTS, token.offset);

  Element *element = &root;

  if (!open.empty()) {
    open.back()->children.push_back(Element());
    element = &open.back()->children.back();
  }

  element->name.assign(token.data, token.size);
  element->attributes.swap(token.attributes);

  if (!token.empty)
    open.push_back(element);
  else if (open.empty())
    haveRoot = true;

  return true;
}

bool Builder::readEnd(const Token &token) {
  if (open.empty())
    return outside(token);

  Element *element = open.back();

  if (element->name.compare(0, std::string::npos, token.data, token.size) !=
      0) {
    error.element = element->name;
    error.detail.assign(token.data, token.size);
    return fail(Error::MISMATCHED_END_TAG, token.offset + 2 + token.size);
  }

  open.pop_back();

  if (open.empty())
    haveRoot = true;

  return true;
}

bool Builder::readDoctype(const Token &token) {
  bool allowed = settings.doctype == Settings::ANYWHERE ||
                 (open.empty() && !haveRoot && !haveDoctype);

  if (allowed) {
    haveDoctype = true;
    return true;
  }

  return outside(token);
}

bool Builder::read(Scanner &scanner) {
  Token token;

  for (;;) {
    if (!scanner.next(token)) {
      error = scanner.error();
      return false;
    }

    switch (token.kind) {
    case Token::START_TAG:
      if (!readStart(token))
        return false;

      break;
    case Token::END_TAG:
      if (!readEnd(token))
        return false;

      break;
    case Token::TEXT:
      if (!open.empty()) {
        open.back()->text.append(token.data, token.size);
        break;
      }

      // Only white space may stand between the elements and around them.
      for (size_t i = 0; i < token.size; i++) {
        if (!isSpace(token.data[i]))
          return outside(token);
      }

      break;
    case Token::REFERENCE:
      // The scanner reads references only inside an element.
      open.back()->text += token.decoded;
      break;
    case Token::CDATA:
      if (open.empty())
        return outside(token);

      open.back()->text.append(token.data, token.size);
      break;
    case Token::DOCTYPE:
      if (!readDoctype(token))
        return false;

      break;
    case Token::COMMENT:
    case Token::PI:
      break;
    case Token::END:
      if (!open.empty()) {
        error.element = open.back()->name;
        return fail(Error::UNTERMINATED_ELEMENT, token.offset);
      }

      if (!haveRoot)
        return fail(Error::NO_ROOT_ELEMENT, token.offset);

      return true;
    }
  }
}

} // unnamed namespace

const Element *Element::findChild(const std::string &childName) const {
  for (const Element &child : children) {
    if (child.name == childName)
      return &child;
  }

  return nullptr;
}

std::vector<const Element *>
Element::findChildren(const std::string &childName) const {
  std::vector<const Element *> found;

  for (const Element &child : children) {
    if (child.name == childName)
      found.push_back(&child);
  }

  return found;
}

bool Element::attribute(const std::string &attributeName,
                        std::string &value) const {
  for (const auto &entry : attributes) {
    if (entry.first == attributeName) {
      value = entry.second;
      return true;
    }
  }

  return false;
}

std::string Element::trimmedText() const { return util::trimSpace(text); }

bool parse(const char *data, size_t size, const Settings &settings,
           Element &root, Error &error) {
  root = Element();
  error = Error();
  Scanner scanner(data, size, settings);
  Builder builder(settings, root, error);

  if (builder.read(scanner))
    return true;

  root = Element();
  return false;
}

} // namespace xml

/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "xml/xml.h"

#include <string>
#include <utility>

#include "common/util/text.h"

namespace xml {
namespace {

constexpr int MaxDepth = 256;

bool isSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isNameStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         c == ':' || static_cast<unsigned char>(c) >= 0x80;
}

bool isNameCharacter(char c) {
  return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

struct Parser {
  explicit Parser(const std::string &input) : text(input), pos(0) {}

  const std::string &text;
  size_t pos;
  std::string error;

  bool atEnd() const { return pos >= text.size(); }

  bool startsWith(const char *prefix) const {
    return text.compare(pos, std::char_traits<char>::length(prefix),
                        prefix) == 0;
  }

  bool fail(const std::string &message) {
    if (error.empty()) {
      size_t line = 1;

      for (size_t i = 0; i < pos && i < text.size(); ++i) {
        if (text[i] == '\n')
          ++line;
      }

      error = "line " + std::to_string(line) + ": " + message;
    }

    return false;
  }

  void skipSpace() {
    while (!atEnd() && isSpace(text[pos]))
      ++pos;
  }

  // Skips an item that starts with opener up to and including the
  // terminator, which is searched after the opener.
  bool skipPast(const char *opener, const char *terminator, const char *what) {
    const size_t end =
        text.find(terminator, pos + std::char_traits<char>::length(opener));

    if (end == std::string::npos)
      return fail(std::string("unterminated ") + what);

    pos = end + std::char_traits<char>::length(terminator);
    return true;
  }

  // <!DOCTYPE name ...>. The '>' inside a quoted string does not end it.
  // An internal subset in brackets is refused.
  bool skipDoctype() {
    size_t i = pos + 9;

    while (i < text.size()) {
      const char c = text[i++];

      if (c == '"' || c == '\'') {
        const size_t end = text.find(c, i);

        if (end == std::string::npos)
          break;

        i = end + 1;
      } else if (c == '[') {
        return fail("a DOCTYPE with an internal subset is not supported");
      } else if (c == '>') {
        pos = i;
        return true;
      }
    }

    return fail("unterminated DOCTYPE");
  }

  // Comments, processing instructions and DOCTYPE declarations between
  // elements.
  bool skipMisc(bool &skipped) {
    skipped = true;

    if (startsWith("<!--"))
      return skipPast("<!--", "-->", "comment");

    if (startsWith("<?"))
      return skipPast("<?", "?>", "processing instruction");

    if (startsWith("<!DOCTYPE"))
      return skipDoctype();

    skipped = false;
    return true;
  }

  bool parseName(std::string &name) {
    const size_t start = pos;

    if (atEnd() || !isNameStart(text[pos]))
      return fail("expected a name");

    while (!atEnd() && isNameCharacter(text[pos]))
      ++pos;

    name = text.substr(start, pos - start);
    return true;
  }

  // &amp; &lt; &gt; &quot; &apos; &#10; &#x0A;; pos is at the '&'.
  bool parseReference(std::string &out) {
    const size_t end = text.find(';', pos);

    // At most 12 characters between the '&' and the ';'.
    if (end == std::string::npos || end - pos > 13)
      return fail("invalid reference");

    const std::string name = text.substr(pos + 1, end - pos - 1);
    pos = end + 1;

    if (name == "amp")
      out += '&';
    else if (name == "lt")
      out += '<';
    else if (name == "gt")
      out += '>';
    else if (name == "quot")
      out += '"';
    else if (name == "apos")
      out += '\'';
    else if (name.size() > 1 && name[0] == '#') {
      const bool hex = name[1] == 'x';
      const std::string digits = name.substr(hex ? 2 : 1);
      unsigned long code = 0;
      bool valid = !digits.empty();

      // Only digits (hexadecimal ones after "&#x"), no sign, white space or
      // "0x" prefix, as in XML 1.0.
      for (size_t i = 0; valid && i < digits.size(); ++i) {
        const char c = digits[i];
        int digit = -1;

        if (c >= '0' && c <= '9')
          digit = c - '0';
        else if (hex && c >= 'a' && c <= 'f')
          digit = c - 'a' + 10;
        else if (hex && c >= 'A' && c <= 'F')
          digit = c - 'A' + 10;

        if (digit < 0) {
          valid = false;
        } else {
          code = code * (hex ? 16 : 10) + static_cast<unsigned>(digit);
          valid = code <= 0x10FFFF;
        }
      }

      // NUL, the surrogates and the two non-characters at the end of the
      // basic plane are not characters of XML.
      if (!valid || code == 0 || (code >= 0xD800 && code < 0xE000) ||
          code == 0xFFFE || code == 0xFFFF)
        return fail("invalid character reference &" + name + ";");

      util::appendUTF8(out, static_cast<unsigned>(code));
    } else {
      return fail("unknown entity &" + name + ";");
    }

    return true;
  }

  bool parseAttributeValue(std::string &value) {
    const char quote = atEnd() ? '\0' : text[pos];

    if (quote != '"' && quote != '\'')
      return fail("expected a quoted attribute value");

    ++pos;

    for (;;) {
      if (atEnd())
        return fail("unterminated attribute value");

      const char c = text[pos];

      if (c == quote) {
        ++pos;
        return true;
      }

      if (c == '<')
        return fail("'<' in an attribute value");

      if (c == '&') {
        if (!parseReference(value))
          return false;
        continue;
      }

      // Line breaks and tabs in attribute values are normalized to spaces.
      value += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
      ++pos;
    }
  }

  bool parseElement(Element &element, int depth) {
    if (depth >= MaxDepth)
      return fail("elements are nested too deeply");

    ++pos; // '<'

    if (!parseName(element.name))
      return false;

    for (;;) {
      const size_t before = pos;
      skipSpace();

      if (startsWith("/>")) {
        pos += 2;
        return true;
      }

      if (startsWith(">")) {
        ++pos;
        break;
      }

      if (pos == before)
        return fail("expected '>' or an attribute");

      std::string name;
      std::string value;

      if (!parseName(name))
        return false;

      skipSpace();

      if (atEnd() || text[pos] != '=')
        return fail("expected '=' after the attribute " + name);

      ++pos;
      skipSpace();

      if (!parseAttributeValue(value))
        return false;

      if (element.hasAttribute(name))
        return fail("the attribute " + name + " is given twice");

      element.attributes.push_back(std::make_pair(name, value));
    }

    return parseContent(element, depth);
  }

  bool parseContent(Element &element, int depth) {
    for (;;) {
      if (atEnd())
        return fail("unterminated element " + element.name);

      if (startsWith("</")) {
        pos += 2;
        std::string name;

        if (!parseName(name))
          return false;

        if (name != element.name)
          return fail("</" + name + "> closes <" + element.name + ">");

        skipSpace();

        if (atEnd() || text[pos] != '>')
          return fail("expected '>'");

        ++pos;
        return true;
      }

      if (startsWith("<![CDATA[")) {
        const size_t start = pos + 9;
        const size_t end = text.find("]]>", start);

        if (end == std::string::npos)
          return fail("unterminated CDATA section");

        element.text += text.substr(start, end - start);
        pos = end + 3;
        continue;
      }

      bool skipped;

      if (!skipMisc(skipped))
        return false;

      if (skipped)
        continue;

      if (text[pos] == '<') {
        element.children.push_back(Element());

        if (!parseElement(element.children.back(), depth + 1))
          return false;

        continue;
      }

      if (text[pos] == '&') {
        if (!parseReference(element.text))
          return false;
        continue;
      }

      element.text += text[pos++];
    }
  }
};

} // unnamed namespace

std::string Element::getAttribute(const std::string &attributeName) const {
  for (const auto &attribute : attributes) {
    if (attribute.first == attributeName)
      return attribute.second;
  }

  return std::string();
}

bool Element::hasAttribute(const std::string &attributeName) const {
  for (const auto &attribute : attributes) {
    if (attribute.first == attributeName)
      return true;
  }

  return false;
}

const Element *Element::getChild(const std::string &childName) const {
  for (const Element &child : children) {
    if (child.name == childName)
      return &child;
  }

  return nullptr;
}

std::vector<const Element *>
Element::getChildren(const std::string &childName) const {
  std::vector<const Element *> list;

  for (const Element &child : children) {
    if (child.name == childName)
      list.push_back(&child);
  }

  return list;
}

bool parse(const std::string &text, Element &root, std::string &error) {
  Parser parser(text);
  root = Element();
  error.clear();

  if (parser.startsWith("\xEF\xBB\xBF"))
    parser.pos = 3;

  bool haveRoot = false;

  for (;;) {
    parser.skipSpace();

    if (parser.atEnd())
      break;

    bool skipped;

    if (!parser.skipMisc(skipped))
      break;

    if (skipped)
      continue;

    if (haveRoot || text[parser.pos] != '<') {
      parser.fail(haveRoot ? "text after the root element"
                           : "expected an element");
      break;
    }

    if (!parser.parseElement(root, 0))
      break;

    haveRoot = true;
  }

  if (parser.error.empty() && !haveRoot)
    parser.fail("no root element");

  if (!parser.error.empty()) {
    error = parser.error;
    root = Element();
    return false;
  }

  return true;
}

} // namespace xml

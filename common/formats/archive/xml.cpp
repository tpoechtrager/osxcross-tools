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

#include "common/formats/archive/xml.h"

#include <cstring>

namespace archive {

namespace {

const unsigned MaxDepth = 64;

bool isSpace(uint8_t c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isNameStart(uint8_t c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
         c == ':' || c >= 0x80;
}

bool isNameChar(uint8_t c) {
  return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

void appendUTF8(std::string &out, uint32_t code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xc0 | code >> 6);
    out += static_cast<char>(0x80 | (code & 0x3f));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xe0 | code >> 12);
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (code & 0x3f));
  } else {
    out += static_cast<char>(0xf0 | code >> 18);
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (code & 0x3f));
  }
}

class Parser {
public:
  Parser(const uint8_t *data, size_t size, size_t maxElements)
      : data(data), size(size), pos(0), elements(0), maxElements(maxElements) {}

  bool parse(XmlNode &root, std::string &error);

private:
  bool fail(const char *text);
  bool at(const char *text) const;
  void skipSpace();
  bool skipUntil(const char *end, const char *what);
  bool skipMisc();
  bool skipDoctype();
  bool readName(std::string &name);
  bool readReference(std::string &out);
  bool readAttribute(XmlNode &node);
  bool readElement(XmlNode &node, unsigned depth);

  const uint8_t *data;
  size_t size;
  size_t pos;
  size_t elements;
  size_t maxElements;
  std::string message;
};

bool Parser::fail(const char *text) {
  if (message.empty())
    message = std::string(text) + " at offset " + std::to_string(pos);

  return false;
}

bool Parser::at(const char *text) const {
  size_t length = strlen(text);
  return size - pos >= length && memcmp(data + pos, text, length) == 0;
}

void Parser::skipSpace() {
  while (pos < size && isSpace(data[pos]))
    pos++;
}

bool Parser::skipUntil(const char *end, const char *what) {
  size_t length = strlen(end);

  while (size - pos >= length) {
    if (memcmp(data + pos, end, length) == 0) {
      pos += length;
      return true;
    }

    pos++;
  }

  pos = size;
  return fail(what);
}

// Comments, processing instructions and white space, which may stand
// between the elements of the document.
bool Parser::skipMisc() {
  for (;;) {
    skipSpace();

    if (at("<!--")) {
      pos += 4;

      if (!skipUntil("-->", "unterminated comment"))
        return false;
    } else if (at("<?")) {
      pos += 2;

      if (!skipUntil("?>", "unterminated processing instruction"))
        return false;
    } else {
      return true;
    }
  }
}

// <!DOCTYPE name ...>, with a quoted string or a bracketed internal subset
// inside, which is skipped. Declarations of entities in it are not read, so
// references to them stay unknown entities.
bool Parser::skipDoctype() {
  pos += 9;
  unsigned brackets = 0;

  while (pos < size) {
    uint8_t c = data[pos++];

    if (c == '"' || c == '\'') {
      while (pos < size && data[pos] != c)
        pos++;

      if (pos >= size)
        break;

      pos++;
    } else if (c == '[') {
      brackets++;
    } else if (c == ']' && brackets > 0) {
      brackets--;
    } else if (c == '>' && brackets == 0) {
      return true;
    }
  }

  return fail("unterminated DOCTYPE");
}

bool Parser::readName(std::string &name) {
  if (pos >= size || !isNameStart(data[pos]))
    return fail("name expected");

  size_t start = pos;

  while (pos < size && isNameChar(data[pos]))
    pos++;

  name.assign(reinterpret_cast<const char *>(data) + start, pos - start);
  return true;
}

// Reads "&...;" at 'pos' and appends what it stands for.
bool Parser::readReference(std::string &out) {
  size_t start = pos;
  pos++;

  size_t end = pos;

  while (end < size && end - pos < 12 && data[end] != ';')
    end++;

  if (end >= size || data[end] != ';') {
    pos = start;
    return fail("unterminated entity");
  }

  std::string name(reinterpret_cast<const char *>(data) + pos, end - pos);
  pos = end + 1;

  if (name == "lt") {
    out += '<';
  } else if (name == "gt") {
    out += '>';
  } else if (name == "amp") {
    out += '&';
  } else if (name == "quot") {
    out += '"';
  } else if (name == "apos") {
    out += '\'';
  } else if (name.size() > 1 && name[0] == '#') {
    bool hex = name[1] == 'x';
    size_t first = hex ? 2 : 1;
    uint32_t code = 0;

    if (first >= name.size()) {
      pos = start;
      return fail("invalid character reference");
    }

    for (size_t i = first; i < name.size(); i++) {
      char c = name[i];
      uint32_t digit;

      if (c >= '0' && c <= '9')
        digit = static_cast<uint32_t>(c - '0');
      else if (hex && c >= 'a' && c <= 'f')
        digit = static_cast<uint32_t>(c - 'a' + 10);
      else if (hex && c >= 'A' && c <= 'F')
        digit = static_cast<uint32_t>(c - 'A' + 10);
      else {
        pos = start;
        return fail("invalid character reference");
      }

      code = code * (hex ? 16 : 10) + digit;

      if (code > 0x10ffff) {
        pos = start;
        return fail("invalid character reference");
      }
    }

    // NUL, the surrogates and the two non-characters at the end are not
    // characters of XML.
    if (code == 0 || (code >= 0xd800 && code <= 0xdfff) || code == 0xfffe ||
        code == 0xffff) {
      pos = start;
      return fail("invalid character reference");
    }

    appendUTF8(out, code);
  } else {
    pos = start;
    return fail("unknown entity");
  }

  return true;
}

bool Parser::readAttribute(XmlNode &node) {
  std::string name;
  std::string value;

  if (!readName(name))
    return false;

  skipSpace();

  if (pos >= size || data[pos] != '=')
    return fail("'=' expected after an attribute name");

  pos++;
  skipSpace();

  if (pos >= size || (data[pos] != '"' && data[pos] != '\''))
    return fail("quoted attribute value expected");

  uint8_t quote = data[pos++];

  for (;;) {
    if (pos >= size)
      return fail("unterminated attribute value");

    uint8_t c = data[pos];

    if (c == quote) {
      pos++;
      break;
    }

    if (c == '<')
      return fail("'<' in an attribute value");

    if (c == '&') {
      if (!readReference(value))
        return false;
    } else {
      // White space in a value is normalized to a space.
      value += isSpace(c) ? ' ' : static_cast<char>(c);
      pos++;
    }
  }

  for (const auto &attribute : node.attributes) {
    if (attribute.first == name)
      return fail("attribute given twice");
  }

  node.attributes.push_back(std::make_pair(name, value));
  return true;
}

// 'pos' is at the '<' of the start tag.
bool Parser::readElement(XmlNode &node, unsigned depth) {
  if (depth > MaxDepth)
    return fail("elements nested too deep");

  if (++elements > maxElements)
    return fail("too many elements");

  pos++;

  if (!readName(node.name))
    return false;

  for (;;) {
    size_t before = pos;
    skipSpace();

    if (pos >= size)
      return fail("unterminated start tag");

    if (data[pos] == '/') {
      if (pos + 1 >= size || data[pos + 1] != '>')
        return fail("'>' expected after '/'");

      pos += 2;
      return true;
    }

    if (data[pos] == '>') {
      pos++;
      break;
    }

    if (pos == before)
      return fail("white space expected between attributes");

    if (!readAttribute(node))
      return false;
  }

  for (;;) {
    if (pos >= size)
      return fail("unterminated element");

    uint8_t c = data[pos];

    if (c != '<' && c != '&') {
      size_t start = pos;

      while (pos < size && data[pos] != '<' && data[pos] != '&')
        pos++;

      node.text.append(reinterpret_cast<const char *>(data) + start,
                       pos - start);
    } else if (c == '&') {
      if (!readReference(node.text))
        return false;
    } else if (at("</")) {
      pos += 2;
      std::string closing;

      if (!readName(closing))
        return false;

      if (closing != node.name)
        return fail("mismatched end tag");

      skipSpace();

      if (pos >= size || data[pos] != '>')
        return fail("'>' expected in the end tag");

      pos++;
      return true;
    } else if (at("<!--")) {
      pos += 4;

      if (!skipUntil("-->", "unterminated comment"))
        return false;
    } else if (at("<![CDATA[")) {
      pos += 9;
      size_t start = pos;

      if (!skipUntil("]]>", "unterminated CDATA section"))
        return false;

      node.text.append(reinterpret_cast<const char *>(data) + start,
                       pos - 3 - start);
    } else if (at("<?")) {
      pos += 2;

      if (!skipUntil("?>", "unterminated processing instruction"))
        return false;
    } else {
      node.children.push_back(XmlNode());

      if (!readElement(node.children.back(), depth + 1))
        return false;
    }
  }
}

bool Parser::parse(XmlNode &root, std::string &error) {
  root = XmlNode();

  if (at("\xef\xbb\xbf"))
    pos = 3;

  bool ok = skipMisc();

  if (ok && at("<!DOCTYPE")) {
    ok = skipDoctype() && skipMisc();
  }

  if (ok && (pos >= size || data[pos] != '<'))
    ok = fail("no root element");

  if (ok)
    ok = readElement(root, 1);

  if (ok)
    ok = skipMisc();

  if (ok && pos < size)
    ok = fail("data after the root element");

  if (!ok) {
    error = message.empty() ? "invalid XML" : message;
    root = XmlNode();
  }

  return ok;
}

} // unnamed namespace

const XmlNode *XmlNode::child(const std::string &childName) const {
  for (const XmlNode &node : children) {
    if (node.name == childName)
      return &node;
  }

  return nullptr;
}

bool XmlNode::attribute(const std::string &attributeName,
                        std::string &value) const {
  for (const auto &entry : attributes) {
    if (entry.first == attributeName) {
      value = entry.second;
      return true;
    }
  }

  return false;
}

std::string XmlNode::trimmedText() const {
  size_t start = 0;
  size_t end = text.size();

  while (start < end && isSpace(static_cast<uint8_t>(text[start])))
    start++;

  while (end > start && isSpace(static_cast<uint8_t>(text[end - 1])))
    end--;

  return text.substr(start, end - start);
}

bool parseXml(const uint8_t *data, size_t size, XmlNode &root,
              std::string &error, size_t maxElements) {
  Parser parser(data, size, maxElements);
  return parser.parse(root, error);
}

} // namespace archive

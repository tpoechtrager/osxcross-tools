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

#include "common/base/xml/writer.h"

#include "common/base/util/text.h"

namespace xml {

namespace {

bool isNameStart(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         c == ':';
}

bool isNameChar(unsigned char c) {
  return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

bool isPlainName(const std::string &name) {
  if (name.empty() || !isNameStart(static_cast<unsigned char>(name[0])))
    return false;

  for (char c : name) {
    if (!isNameChar(static_cast<unsigned char>(c)))
      return false;
  }

  return true;
}

bool isWhite(const std::string &text) {
  return util::trimSpace(text).empty();
}

bool escape(const std::string &text, bool attribute, std::string &out,
            std::string &error) {
  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r') {
      error = "a character that XML does not allow";
      return false;
    }

    switch (c) {
    case '&':
      out += "&amp;";
      break;
    case '<':
      out += "&lt;";
      break;
    case '>':
      out += "&gt;";
      break;
    case '\r':
      out += "&#13;";
      break;
    case '"':
      out += attribute ? "&quot;" : "\"";
      break;
    case '\t':
      out += attribute ? "&#9;" : "\t";
      break;
    case '\n':
      out += attribute ? "&#10;" : "\n";
      break;
    default:
      out += c;
    }
  }

  return true;
}

bool writeElement(const Element &element, const WriteSettings &settings,
                  size_t depth, std::string &out, std::string &error) {
  if (!isPlainName(element.name)) {
    error = "the element name '" + element.name + "' is not a plain name";
    return false;
  }

  std::string indent;

  for (size_t i = 0; i < depth; ++i)
    indent += settings.indent;

  out += indent + "<" + element.name;

  for (const std::pair<std::string, std::string> &attribute :
       element.attributes) {
    if (!isPlainName(attribute.first)) {
      error = "the attribute name '" + attribute.first + "' is not a plain "
              "name";
      return false;
    }

    out += " " + attribute.first + "=\"";

    if (!escape(attribute.second, true, out, error))
      return false;

    out += "\"";
  }

  if (element.children.empty()) {
    if (element.text.empty()) {
      out += "/>\n";
      return true;
    }

    out += ">";

    if (!escape(element.text, false, out, error))
      return false;

    out += "</" + element.name + ">\n";
    return true;
  }

  if (!isWhite(element.text)) {
    error = "the element '" + element.name + "' has children and text";
    return false;
  }

  out += ">\n";

  for (const Element &child : element.children) {
    if (!writeElement(child, settings, depth + 1, out, error))
      return false;
  }

  out += indent + "</" + element.name + ">\n";
  return true;
}

} // unnamed namespace

bool write(const Element &root, const WriteSettings &settings,
           std::string &out, std::string &error) {
  std::string text;

  if (settings.declaration)
    text += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

  if (!writeElement(root, settings, 0, text, error))
    return false;

  out += text;
  return true;
}

} // namespace xml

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

#include "project/xml.h"

namespace project {
namespace {

bool isSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// The wording of a problem. 'text' is the document, for what the code does not
// tell: whether white space came before the place where a start tag went
// wrong.
std::string describe(const xml::Error &error, const std::string &text) {
  switch (error.code) {
  case xml::Error::NAME_EXPECTED:
    return "expected a name";
  case xml::Error::UNTERMINATED_START_TAG:
  case xml::Error::SLASH_NOT_GT:
  case xml::Error::SPACE_EXPECTED: {
    const bool afterSpace =
        error.offset > 0 && isSpace(text[error.offset - 1]);
    return afterSpace ? "expected a name" : "expected '>' or an attribute";
  }
  case xml::Error::EQUALS_EXPECTED:
    return "expected '=' after the attribute " + error.detail;
  case xml::Error::QUOTE_EXPECTED:
    return "expected a quoted attribute value";
  case xml::Error::UNTERMINATED_ATTRIBUTE:
    return "unterminated attribute value";
  case xml::Error::LT_IN_ATTRIBUTE:
    return "'<' in an attribute value";
  case xml::Error::DUPLICATE_ATTRIBUTE:
    return "the attribute " + error.detail + " is given twice";
  case xml::Error::END_TAG_NOT_CLOSED:
    return "expected '>'";
  case xml::Error::UNTERMINATED_COMMENT:
    return "unterminated comment";
  case xml::Error::UNTERMINATED_PI:
    return "unterminated processing instruction";
  case xml::Error::UNTERMINATED_CDATA:
    return "unterminated CDATA section";
  case xml::Error::UNTERMINATED_DOCTYPE:
    return "unterminated DOCTYPE";
  case xml::Error::INTERNAL_SUBSET:
    return "a DOCTYPE with an internal subset is not supported";
  case xml::Error::UNTERMINATED_REFERENCE:
    return "invalid reference";
  case xml::Error::UNKNOWN_ENTITY:
    return "unknown entity &" + error.detail + ";";
  case xml::Error::INVALID_CHAR_REFERENCE:
    return "invalid character reference &" + error.detail + ";";
  case xml::Error::TOO_DEEP:
    return "elements are nested too deeply";
  case xml::Error::MISMATCHED_END_TAG:
    return "</" + error.detail + "> closes <" + error.element + ">";
  case xml::Error::UNTERMINATED_ELEMENT:
    return "unterminated element " + error.element;
  case xml::Error::NO_ROOT_ELEMENT:
    return "no root element";
  case xml::Error::EXPECTED_ELEMENT:
    return "expected an element";
  case xml::Error::DATA_AFTER_ROOT:
    return "text after the root element";
  default:
    return "invalid XML";
  }
}

} // unnamed namespace

bool readXml(const std::string &text, xml::Element &root, std::string &error) {
  xml::Settings settings;
  settings.maxDepth = 256;
  settings.internalSubset = xml::Settings::REFUSE;
  settings.doctype = xml::Settings::ANYWHERE;
  xml::Error xmlError;

  if (xml::parse(text.data(), text.size(), settings, root, xmlError)) {
    error.clear();
    return true;
  }

  // The line of the place where the item that went wrong starts.
  size_t line = 1;

  for (size_t i = 0; i < xmlError.start && i < text.size(); ++i) {
    if (text[i] == '\n')
      ++line;
  }

  error = "line " + std::to_string(line) + ": " + describe(xmlError, text);
  return false;
}

} // namespace project

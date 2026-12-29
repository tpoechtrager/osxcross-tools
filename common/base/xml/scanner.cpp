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


#include "common/base/xml/scanner.h"

#include <cstdint>
#include <cstring>

#include "common/base/util/text.h"

namespace xml {

namespace {

bool isSpace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isNameStart(unsigned char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
         c == ':' || c >= 0x80;
}

bool isNameChar(unsigned char c) {
  return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

// The number of attributes of a tag up to which a new name is compared with
// each of them.
const size_t MaxLinearAttributes = 16;

} // unnamed namespace

Scanner::Scanner(const char *data, size_t size, const Settings &settings)
    : data(data), size(size), pos(0), depth(0), elements(0), rootClosed(false),
      settings(settings) {
  if (at("\xef\xbb\xbf"))
    pos = 3;
}

// An error at 'offset'. Only the first error is kept.
bool Scanner::fail(Error::Code code, size_t offset) {
  if (failure.code == Error::NONE) {
    failure.code = code;
    failure.offset = offset;
    failure.start = offset;
  }

  return false;
}

// An error in an item that starts at 'start' and is not closed before the end
// of the input.
bool Scanner::failItem(Error::Code code, size_t start) {
  if (failure.code == Error::NONE) {
    failure.code = code;
    failure.offset = size;
    failure.start = start;
  }

  return false;
}

bool Scanner::at(const char *text) const {
  size_t length = strlen(text);
  return size - pos >= length && memcmp(data + pos, text, length) == 0;
}

void Scanner::skipSpace() {
  while (pos < size && isSpace(data[pos]))
    pos++;
}

bool Scanner::find(const char *text, size_t from, size_t &found) const {
  size_t length = strlen(text);

  for (size_t i = from; i < size && size - i >= length; i++) {
    const void *hit = memchr(data + i, text[0], size - i - length + 1);

    if (hit == nullptr)
      return false;

    i = static_cast<size_t>(static_cast<const char *>(hit) - data);

    if (memcmp(data + i, text, length) == 0) {
      found = i;
      return true;
    }
  }

  return false;
}

// A comment, an instruction or a CDATA section: from 'opener' bytes after the
// start up to the closer.
bool Scanner::readItem(Token &token, Token::Kind kind, size_t opener,
                       const char *closer, Error::Code unterminated) {
  size_t found;

  if (!find(closer, pos + opener, found))
    return failItem(unterminated, pos);

  token.kind = kind;
  token.data = data + pos + opener;
  token.size = found - pos - opener;
  pos = found + strlen(closer);
  return true;
}

bool Scanner::readName(const char *&name, size_t &length) {
  if (pos >= size || !isNameStart(static_cast<unsigned char>(data[pos])))
    return fail(Error::NAME_EXPECTED, pos);

  size_t start = pos;

  while (pos < size && isNameChar(static_cast<unsigned char>(data[pos])))
    pos++;

  name = data + start;
  length = pos - start;
  return true;
}

// Reads "&...;" at 'pos' and appends what it stands for.
bool Scanner::readReference(std::string &out) {
  size_t start = pos;
  size_t end = pos + 1;
  const size_t longest = settings.entities.empty() ? 12 : 64;

  while (end < size && end - (pos + 1) < longest && data[end] != ';')
    end++;

  if (end >= size || data[end] != ';')
    return fail(Error::UNTERMINATED_REFERENCE, start);

  std::string name(data + start + 1, end - start - 1);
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
    bool valid = first < name.size() &&
                 (settings.maxReferenceDigits == 0 ||
                  name.size() - first <= settings.maxReferenceDigits);

    for (size_t i = first; valid && i < name.size(); i++) {
      char c = name[i];
      uint32_t digit = 0;

      if (c >= '0' && c <= '9')
        digit = static_cast<uint32_t>(c - '0');
      else if (hex && c >= 'a' && c <= 'f')
        digit = static_cast<uint32_t>(c - 'a' + 10);
      else if (hex && c >= 'A' && c <= 'F')
        digit = static_cast<uint32_t>(c - 'A' + 10);
      else
        valid = false;

      code = code * (hex ? 16 : 10) + digit;

      if (code > 0x10ffff) {
        valid = false;
      }
    }

    // NUL, the surrogates and the two non-characters at the end are not
    // characters of XML.
    if (!valid || (code == 0 && !settings.acceptNul) ||
        (code >= 0xd800 && code <= 0xdfff) ||
        code == 0xfffe || code == 0xffff) {
      failure.detail = name;
      return fail(Error::INVALID_CHAR_REFERENCE, start);
    }

    util::appendUTF8(out, code);
  } else {
    const auto entity = settings.entities.find(name);

    if (entity == settings.entities.end()) {
      failure.detail = name;
      return fail(Error::UNKNOWN_ENTITY, start);
    }

    out += entity->second;
  }

  return true;
}

// <!DOCTYPE name ...>, with a quoted string or a bracketed internal subset
// inside. A '>' in a quoted string or in the subset does not end it, and the
// brackets nest.
bool Scanner::readDoctype(Token &token) {
  size_t start = pos;
  size_t i = pos + 9;
  unsigned brackets = 0;

  while (i < size) {
    char c = data[i++];

    if (c == '"' || c == '\'') {
      while (i < size && data[i] != c)
        i++;

      if (i >= size)
        break;

      i++;
    } else if (c == '[') {
      if (settings.internalSubset == Settings::REFUSE)
        return fail(Error::INTERNAL_SUBSET, start);

      brackets++;
    } else if (c == ']' && brackets > 0) {
      brackets--;
    } else if (c == '>' && brackets == 0) {
      token.kind = Token::DOCTYPE;
      token.data = data + start + 9;
      token.size = i - 1 - (start + 9);
      pos = i;
      return true;
    }
  }

  return failItem(Error::UNTERMINATED_DOCTYPE, start);
}

// An attribute in a start tag: name="value" or name='value'. 'pos' is at the
// name.
bool Scanner::readAttribute(Token &token) {
  const char *nameData;
  size_t nameSize;

  if (!readName(nameData, nameSize))
    return false;

  std::string name(nameData, nameSize);
  skipSpace();

  if (pos >= size || data[pos] != '=') {
    failure.detail = name;
    return fail(Error::EQUALS_EXPECTED, pos);
  }

  pos++;
  skipSpace();

  if (pos >= size || (data[pos] != '"' && data[pos] != '\''))
    return fail(Error::QUOTE_EXPECTED, pos);

  char quote = data[pos++];
  std::string value;
  Span span = {pos, pos};

  for (;;) {
    if (pos >= size)
      return fail(Error::UNTERMINATED_ATTRIBUTE, pos);

    char c = data[pos];

    if (c == quote) {
      span.end = pos++;
      break;
    }

    if (c == '<')
      return fail(Error::LT_IN_ATTRIBUTE, pos);

    if (c == '&') {
      if (!readReference(value))
        return false;
    } else {
      // White space in a value is normalized to a space.
      value += isSpace(c) ? ' ' : c;
      pos++;
    }
  }

  // A few attributes are compared one by one. From MaxLinearAttributes on, the
  // names are kept in a set, so that a tag with many attributes costs
  // O(n log n), not O(n^2).
  bool duplicate = false;

  if (token.attributes.size() < MaxLinearAttributes) {
    for (const auto &attribute : token.attributes) {
      if (attribute.first == name) {
        duplicate = true;
        break;
      }
    }
  } else {
    if (attributeNames.empty()) {
      for (const auto &attribute : token.attributes)
        attributeNames.insert(attribute.first);
    }

    duplicate = !attributeNames.insert(name).second;
  }

  if (duplicate) {
    failure.detail = name;
    return fail(Error::DUPLICATE_ATTRIBUTE, pos);
  }

  token.attributes.push_back(std::make_pair(name, value));
  token.valueSpans.push_back(span);
  return true;
}

// The attributes and the end of a start tag, after the name, without reading
// the attributes (Settings::opaqueAttributes).
bool Scanner::readOpaqueTag(Token &token) {
  char last = '\0';
  size_t others = 0; // characters other than white space

  while (pos < size && data[pos] != '>') {
    char c = data[pos++];

    if (c == '"' || c == '\'') {
      while (pos < size && data[pos] != c)
        pos++;

      if (pos >= size)
        return fail(Error::UNTERMINATED_ATTRIBUTE, pos);

      pos++;
      last = c;
      others++;
    } else if (!isSpace(c)) {
      last = c;
      others++;
    }
  }

  if (pos >= size)
    return fail(Error::UNTERMINATED_START_TAG, pos);

  pos++;
  token.empty = last == '/';
  token.hasAttributes = others > (token.empty ? 1u : 0u);
  return true;
}

// 'pos' is at the '<' of the start tag. The rules about where it may stand
// and how many there may be come before its name and attributes are read.
bool Scanner::readStartTag(Token &token) {
  if (rootClosed)
    return fail(Error::DATA_AFTER_ROOT, pos);

  if (settings.maxDepth != 0 && depth + 1 > settings.maxDepth)
    return fail(Error::TOO_DEEP, pos);

  if (settings.maxElements != 0 && ++elements > settings.maxElements)
    return fail(Error::TOO_MANY_ELEMENTS, pos);

  pos++;

  if (!readName(token.data, token.size))
    return false;

  token.kind = Token::START_TAG;
  token.empty = false;
  token.hasAttributes = false;
  token.attributes.clear();
  token.valueSpans.clear();
  attributeNames.clear();

  if (settings.opaqueAttributes)
    return readOpaqueTag(token);

  for (;;) {
    size_t before = pos;
    skipSpace();

    if (pos >= size)
      return fail(Error::UNTERMINATED_START_TAG, pos);

    if (data[pos] == '/') {
      if (pos + 1 >= size || data[pos + 1] != '>')
        return fail(Error::SLASH_NOT_GT, pos);

      pos += 2;
      token.empty = true;
      return true;
    }

    if (data[pos] == '>') {
      pos++;
      return true;
    }

    if (pos == before)
      return fail(Error::SPACE_EXPECTED, pos);

    if (!readAttribute(token))
      return false;
  }
}

// 'pos' is at the "</".
bool Scanner::readEndTag(Token &token) {
  pos += 2;

  if (!readName(token.data, token.size))
    return false;

  token.kind = Token::END_TAG;
  skipSpace();

  if (pos >= size || data[pos] != '>')
    return fail(Error::END_TAG_NOT_CLOSED, pos);

  pos++;
  return true;
}

bool Scanner::readMarkup(Token &token) {
  if (at("<!--"))
    return readItem(token, Token::COMMENT, 4, "-->",
                    Error::UNTERMINATED_COMMENT);

  if (at("<![CDATA["))
    return readItem(token, Token::CDATA, 9, "]]>", Error::UNTERMINATED_CDATA);

  if (at("<?"))
    return readItem(token, Token::PI, 2, "?>", Error::UNTERMINATED_PI);

  if (at("<!DOCTYPE"))
    return readDoctype(token);

  if (at("</")) {
    if (rootClosed)
      return fail(Error::DATA_AFTER_ROOT, pos);

    if (!readEndTag(token))
      return false;

    if (depth > 0 && --depth == 0)
      rootClosed = true;

    return true;
  }

  if (!readStartTag(token))
    return false;

  if (!token.empty)
    depth++;
  else if (depth == 0)
    rootClosed = true;

  return true;
}

bool Scanner::next(Token &token) {
  if (!readToken(token))
    return false;

  token.end = pos;
  return true;
}

bool Scanner::readToken(Token &token) {
  if (failure.code != Error::NONE)
    return false;

  token.offset = pos;

  if (pos >= size) {
    token.kind = Token::END;
    return true;
  }

  // Between the elements nothing is an entity: the text is white space or
  // an error of the reader of the tokens.
  if (data[pos] == '<')
    return readMarkup(token);

  if (data[pos] == '&' && depth > 0) {
    token.kind = Token::REFERENCE;
    token.decoded.clear();
    return readReference(token.decoded);
  }

  size_t start = pos;

  while (pos < size && data[pos] != '<' && (depth == 0 || data[pos] != '&'))
    pos++;

  token.kind = Token::TEXT;
  token.data = data + start;
  token.size = pos - start;
  return true;
}

} // namespace xml

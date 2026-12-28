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

#include "common/codesign/requirements/requirements.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "common/base/util/file.h"
#include "common/codesign/blob/blob.h"
#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"

namespace requirements {

bool isAppleRoot(const util::Bytes &der) {
  const std::string hash = util::toHex(crypto::hash(crypto::SHA1, der));

  for (const char *root : {
           "611e5b662c593a08ff58d14ae22452d198df6c60", // Apple Root CA
           "14698989bfb2950921a42452646d37b50af017e2", // Apple Root CA - G2
           "b52cb02fd567e0359fe8fa4d4c41037970fe01b0", // Apple Root CA - G3
       }) {
    if (hash == root)
      return true;
  }

  return false;
}

namespace {

constexpr uint32_t KindExpression = 1;

// The operations (ExprOp in requirement.h). The high byte holds flags.
enum Op {
  OP_FALSE,
  OP_TRUE,
  OP_IDENT,
  OP_APPLE_ANCHOR,
  OP_ANCHOR_HASH,
  OP_INFO_KEY_VALUE,
  OP_AND,
  OP_OR,
  OP_CD_HASH,
  OP_NOT,
  OP_INFO_KEY_FIELD,
  OP_CERT_FIELD,
  OP_TRUSTED_CERT,
  OP_TRUSTED_CERTS,
  OP_CERT_GENERIC,
  OP_APPLE_GENERIC_ANCHOR,
  OP_ENTITLEMENT_FIELD,
  OP_CERT_POLICY,
  OP_NAMED_ANCHOR,
  OP_NAMED_CODE,
  OP_PLATFORM,
  OP_NOTARIZED,
  OP_CERT_FIELD_DATE,
  OP_LEGACY_DEV_ID,
  UNKNOWN_OP
};

constexpr uint32_t OpFlagMask = 0xff000000;

enum Match {
  MATCH_EXISTS,
  MATCH_EQUAL,
  MATCH_CONTAINS,
  MATCH_BEGINS_WITH,
  MATCH_ENDS_WITH,
  MATCH_LESS_THAN,
  MATCH_GREATER_THAN,
  MATCH_LESS_EQUAL,
  MATCH_GREATER_EQUAL,
  MATCH_ON,
  MATCH_BEFORE,
  MATCH_AFTER,
  MATCH_ON_OR_BEFORE,
  MATCH_ON_OR_AFTER,
  MATCH_ABSENT,
  UNKNOWN_MATCH
};

constexpr int32_t SlotLeaf = 0;
constexpr int32_t SlotRoot = -1;

// Nesting deeper than this is rejected in all three directions.
constexpr int MaxDepth = 1024;

//
// The compiled form
//

void appendData(util::Bytes &out, const util::Bytes &data) {
  util::appendBE32(out, static_cast<uint32_t>(data.size()));
  util::append(out, data);
  out.resize(util::alignUp(out.size(), 4), 0);
}

void appendString(util::Bytes &out, const std::string &text) {
  appendData(out, util::toBytes(text));
}

class Reader {
public:
  Reader(const uint8_t *data, size_t size) : data(data), size(size), pos(0) {}

  bool readWord(uint32_t &value) {
    if (size - pos < 4)
      return false;

    value = util::readBE32(data + pos);
    pos += 4;
    return true;
  }

  bool readWord64(uint64_t &value) {
    uint32_t high = 0, low = 0;

    if (!readWord(high) || !readWord(low))
      return false;

    value = static_cast<uint64_t>(high) << 32 | low;
    return true;
  }

  bool readData(util::Bytes &value) {
    uint32_t length = 0;

    if (!readWord(length) || length > size - pos)
      return false;

    value.assign(data + pos, data + pos + length);
    pos = util::alignUp(pos + length, 4);

    if (pos > size)
      pos = size;

    return true;
  }

  bool atEnd() const { return pos >= size; }

private:
  const uint8_t *data;
  size_t size;
  size_t pos;
};

//
// Text
//

// The words of the language (the literals of requirements.grammar in
// libsecurity_codesigning). They are never values: "identifier true" is an
// error, and the decompiler quotes a value that is one of them.
const char *const Keywords[] = {
    "guest",       "host",      "designated", "library",   "plugin",
    "or",          "and",       "always",     "true",      "never",
    "false",       "identifier", "cdhash",    "platform",  "notarized",
    "legacy",      "anchor",    "apple",      "generic",   "certificate",
    "cert",        "trusted",   "info",       "entitlement", "exists",
    "absent",      "leaf",      "root",       "timestamp"};

bool isKeyword(const std::string &text) {
  for (const char *keyword : Keywords) {
    if (text == keyword)
      return true;
  }

  return false;
}

// The tokens of Apple's lexer. A DOTKEY is a name with dots (com.example,
// a.1); it is a KEYWORD if it is one of the words above. HEX is the
// digits of 0x..., HASH those of H"...".
enum TokenKind {
  KEYWORD,
  DOTKEY,
  PATHNAME,
  STRING,
  HEX,
  HASH,
  INTEGER,
  SYMBOL,
  END
};

struct Token {
  TokenKind kind;
  std::string text;
  size_t line, column;
};

bool isLetter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isHexDigit(char c) {
  return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// A letter, then letters and digits.
size_t scanIdent(const std::string &text, size_t i) {
  if (i >= text.size() || !isLetter(text[i]))
    return std::string::npos;

  while (i < text.size() && (isLetter(text[i]) || isDigit(text[i])))
    ++i;

  return i;
}

bool isPrintableChar(char c) { return c >= ' ' && c <= '~'; }

// A character as Apple's lexer shows it: 'x' or 0x0A.
std::string quoteChar(char c) {
  if (isPrintableChar(c))
    return std::string("'") + c + "'";

  char hex[5];
  snprintf(hex, sizeof(hex), "0x%02X", static_cast<uint8_t>(c));
  return hex;
}

// The line and column of an offset, both from 1. Offsets must not go back.
struct Position {
  size_t offset = 0, line = 1, column = 1;

  void advance(const std::string &text, size_t end) {
    for (; offset < end; ++offset)
      column = offset < text.size() && text[offset] == '\t'
                   ? (column + 7) / 8 * 8 + 1
                   : column + 1;
  }

  void startLine(const std::string &text, size_t newline) {
    advance(text, newline);
    offset = newline + 1;
    ++line;
    column = 1;
  }

  std::string prefix() const {
    return "line " + std::to_string(line) + ":" + std::to_string(column) +
           ": ";
  }
};

bool tokenize(const std::string &text, std::vector<Token> &tokens,
              std::string &error, bool escapedBackslash = false) {
  size_t i = 0;
  // Lines and columns are those of Apple's lexer: tab stops every 8 columns,
  // and no new line for a newline in a comment or string.
  Position position;
  const auto fail = [&](size_t offset, const std::string &message) {
    position.advance(text, offset);
    error = position.prefix() + message;
    return false;
  };
  const auto unexpected = [&](size_t offset) {
    return fail(offset, "unexpected char: " +
                            (offset >= text.size() ? std::string("EOF")
                                                   : quoteChar(text[offset])));
  };
  const auto expecting = [&](char wanted, size_t offset) {
    std::string found = "'EOF'";

    // As Apple's: ''x'' for a character, '0x0A' for another byte.
    if (offset < text.size())
      found = "'" + quoteChar(text[offset]) + "'";

    return fail(offset, std::string("expecting ''") + wanted + "'', found " +
                            found);
  };
  const auto add = [&](TokenKind kind, size_t offset,
                       const std::string &value) {
    position.advance(text, offset);
    tokens.push_back({kind, value, position.line, position.column});
  };

  while (i < text.size()) {
    const char c = text[i];
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';

    if (c == ' ' || c == '\n' || c == '\t') {
      if (c == '\n')
        position.startLine(text, i);

      ++i;
    } else if (c == '#' || (c == '/' && next == '/')) {
      while (i < text.size() && text[i] != '\n')
        ++i;
    } else if (c == '/' && next == '*') {
      // As in Apple's lexer, a '*' takes the character after it unless
      // that is a '/': "/***/" does not end the comment.
      i += 2;

      for (;;) {
        if (i >= text.size())
          return expecting('*', i);

        if (text[i] == '*' && i + 1 == text.size())
          return expecting('/', i + 1);

        if (text[i] == '*' && i + 1 < text.size() && text[i + 1] == '/') {
          i += 2;
          break;
        }

        i += text[i] == '*' ? 2 : 1;
      }
    } else if (c == '/' && isLetter(next)) {
      // A path of two or more names: /usr/bin.
      const size_t start = i;
      size_t parts = 0;

      while (i < text.size() && text[i] == '/') {
        const size_t end = scanIdent(text, i + 1);

        if (end == std::string::npos)
          return unexpected(i + 1);

        i = end;
        ++parts;
      }

      if (parts < 2)
        return unexpected(i);

      add(PATHNAME, start, text.substr(start, i - start));
    } else if ((c == 'H' && next == '"') || (c == '0' && next == 'x')) {
      const size_t start = i + 2;
      i = start;

      while (i < text.size() && isHexDigit(text[i]))
        ++i;

      const bool hash = c == 'H';

      if (i == start)
        return unexpected(i);

      if (hash && (i == text.size() || text[i] != '"'))
        return expecting('"', i);

      add(hash ? HASH : HEX, start - 2, text.substr(start, i - start));
      i += hash ? 1 : 0;
    } else if (isDigit(c)) {
      const size_t start = i;

      while (i < text.size() && isDigit(text[i]))
        ++i;

      add(INTEGER, start, text.substr(start, i - start));
    } else if (isLetter(c)) {
      const size_t start = i;
      i = scanIdent(text, i);

      while (i < text.size() && text[i] == '.') {
        size_t end = scanIdent(text, i + 1);

        if (end == std::string::npos && i + 1 < text.size() &&
            isDigit(text[i + 1])) {
          end = i + 1;

          while (end < text.size() && isDigit(text[end]))
            ++end;
        }

        if (end == std::string::npos)
          return unexpected(i + 1);

        i = end;
      }

      const std::string word = text.substr(start, i - start);
      add(isKeyword(word) ? KEYWORD : DOTKEY, start, word);
    } else if (c == '"') {
      // The only escape is \" for a quote, unless 'escapedBackslash'.
      const size_t start = i;
      std::string value;
      ++i;

      while (i < text.size() && text[i] != '"') {
        if (text[i] == '\\') {
          if (i + 1 == text.size() ||
              (text[i + 1] != '"' &&
               !(escapedBackslash && text[i + 1] == '\\')))
            return expecting('"', i + 1);

          ++i;
        }

        value += text[i++];
      }

      if (i == text.size())
        return expecting('"', i);

      ++i;
      add(STRING, start, value);
    } else {
      static const char *const Symbols[] = {
          "=>", "==", "<=", ">=", ";", "(", ")", "[", "]",
          "<",  ">",  ",",  "=",  "~", "-", "!", "*"};
      bool found = false;

      for (const char *symbol : Symbols) {
        if (!text.compare(i, strlen(symbol), symbol)) {
          add(SYMBOL, i, symbol);
          i += strlen(symbol);
          found = true;
          break;
        }
      }

      if (!found)
        return unexpected(i);
    }
  }

  add(END, text.size(), "");
  return true;
}

// A number as int32_t(atol(text)) gives it on macOS: the value saturates
// at 2^63 - 1, then the low 32 bits are kept, so 4294967295 is -1.
uint32_t toInt32(const std::string &digits) {
  const uint64_t limit = 0x7fffffffffffffffULL;
  uint64_t value = 0;

  for (char c : digits) {
    const uint64_t digit = static_cast<uint64_t>(c - '0');
    value = value > (limit - digit) / 10 ? limit : value * 10 + digit;
  }

  return static_cast<uint32_t>(value);
}

// The seconds since 2001-01-01 00:00:00 UTC of a GeneralizedTime,
// YYYYMMDDhhmmssZ or YYYYMMDDhhmmss+hhmm, as
// SecAbsoluteTimeFromDateContent() in Security's SecCertificate.c reads it
// for "timestamp": 0 for any other text, a time zone is not checked, and
// the 60th second is allowed.
int64_t parseTimestamp(const std::string &text) {
  const size_t length = text.size();
  const bool zone = length == 19;

  if (length != 15 && !zone)
    return 0;

  for (size_t i = 0; i < length; ++i) {
    const char c = text[i];

    if (!isDigit(c) && !(zone && i == length - 5 && (c == '+' || c == '-')) &&
        !(!zone && i == length - 1 && c == 'Z'))
      return 0;
  }

  const auto pair = [&](size_t i) {
    return (text[i] - '0') * 10 + (text[i + 1] - '0');
  };
  const int year = pair(0) * 100 + pair(2);
  const int month = pair(4);
  int day = pair(6);
  const int hour = pair(8), minute = pair(10), second = pair(12);
  static const int Days[13] = {0,   31,  59,  90,  120, 151, 181,
                               212, 243, 273, 304, 334, 365};
  const int leap =
      year % 4 == 0 && (year % 100 != 0 || year % 400 == 0) ? 1 : 0;

  if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 ||
      minute > 59 || second > 60 ||
      day > Days[month] - Days[month - 1] + (month == 2 ? leap : 0))
    return 0;

  int years = year - 2001;

  if (years < 0) {
    years += 1;
    day -= 1;
  }

  day += (year - 2001) * 365 + years / 4 - years / 100 + years / 400 +
         Days[month - 1] - 1 + (month > 2 ? leap : 0);
  int64_t seconds =
      ((static_cast<int64_t>(day) * 24 + hour) * 60 + minute) * 60 + second;

  if (zone) {
    const int64_t offset = (pair(15) * 60 + pair(17)) * 60;
    seconds += text[14] == '+' ? -offset : offset;
  }

  return seconds;
}

class Parser {
public:
  explicit Parser(const std::vector<Token> &tokens)
      : tokens(tokens), pos(0), depth(0) {}

  bool parseExpression(util::Bytes &out, std::string &error) {
    if (++depth > MaxDepth) {
      error = "the requirement is nested too deeply";
      return false;
    }

    util::Bytes left;

    if (!parseTerm(left, error))
      return false;

    int height = treeHeight;

    while (isWord("or")) {
      ++pos;
      util::Bytes right;

      if (!parseTerm(right, error))
        return false;

      height = std::max(height, treeHeight) + 1;

      if (height > MaxDepth) {
        error = "the requirement is nested too deeply";
        return false;
      }

      util::Bytes combined;
      util::appendBE32(combined, OP_OR);
      util::append(combined, left);
      util::append(combined, right);
      left.swap(combined);
    }

    treeHeight = height;
    --depth;
    out = left;
    return true;
  }

  // An expression of a requirement ends with any number of ';'.
  void skipSemicolons() {
    while (isSymbol(";"))
      ++pos;
  }

  bool isWord(const char *word) const {
    return tokens[pos].kind == KEYWORD && tokens[pos].text == word;
  }

  bool isSymbol(const char *symbol) const {
    return tokens[pos].kind == SYMBOL && tokens[pos].text == symbol;
  }

  const Token &peek(size_t ahead = 0) const {
    return tokens[std::min(pos + ahead, tokens.size() - 1)];
  }

  void skip() { ++pos; }

  bool atEnd() const { return tokens[pos].kind == END; }

  // The messages of Apple's parser.
  static std::string locate(const Token &token) {
    return "line " + std::to_string(token.line) + ":" +
           std::to_string(token.column) + ": ";
  }

  static bool unexpected(const Token &token, std::string &error) {
    error = locate(token) + (token.kind == END
                                 ? std::string("unexpected end of file")
                                 : "unexpected token: " + token.text);
    return false;
  }

  bool expecting(const char *what, std::string &error) const {
    error = locate(tokens[pos]) + "expecting " + what + ", found '" +
            tokens[pos].text + "'";
    return false;
  }

  // The error for a token that cannot follow the last primary. After some,
  // Apple's parser would still take a name, and says so for a word.
  bool failAfterPrimary(const char *wanted, std::string &error) const {
    const TokenKind kind = tokens[pos].kind;

    if (mayTakeName &&
        (kind == DOTKEY || kind == STRING || kind == KEYWORD || isSymbol("(")))
      return unexpected(tokens[pos], error);

    return expecting(wanted, error);
  }

private:
  bool parseTerm(util::Bytes &out, std::string &error) {
    util::Bytes left;

    if (!parsePrimary(left, error))
      return false;

    int height = treeHeight;

    while (isWord("and")) {
      ++pos;
      util::Bytes right;

      if (!parsePrimary(right, error))
        return false;

      height = std::max(height, treeHeight) + 1;

      if (height > MaxDepth) {
        error = "the requirement is nested too deeply";
        return false;
      }

      util::Bytes combined;
      util::appendBE32(combined, OP_AND);
      util::append(combined, left);
      util::append(combined, right);
      left.swap(combined);
    }

    treeHeight = height;
    out = left;
    return true;
  }

  // '=', '==' or nothing (eql in the grammar).
  void skipEquals() {
    if (isSymbol("=") || isSymbol("=="))
      ++pos;
  }

  bool expectSymbol(const char *symbol, std::string &error) {
    if (!isSymbol(symbol)) {
      if (*symbol == ')')
        return failAfterPrimary("RPAREN", error);

      return expecting(*symbol == '[' ? "LBRACK" : "RBRACK", error);
    }

    ++pos;
    return true;
  }

  // A name or a quoted string (identifierString and stringvalue in the
  // grammar).
  bool readString(std::string &value, std::string &error) {
    if (tokens[pos].kind != DOTKEY && tokens[pos].kind != STRING)
      return unexpected(tokens[pos], error);

    value = tokens[pos++].text;
    return true;
  }

  // A string or 0x... (datavalue): the value of a match.
  bool readData(std::string &value, std::string &error) {
    if (tokens[pos].kind != HEX)
      return readString(value, error);

    util::Bytes bytes;

    if (tokens[pos].text.size() % 2 ||
        !util::fromHex(tokens[pos].text, bytes)) {
      error = "odd number of digits in 0x" + tokens[pos].text;
      return false;
    }

    ++pos;
    value = util::toString(bytes);
    return true;
  }

  // A SHA-1 as H"...", of a CDHash or a certificate.
  bool readHash(util::Bytes &hash, std::string &error) {
    if (tokens[pos].kind != HASH)
      return unexpected(tokens[pos], error);

    if (tokens[pos].text.size() != 40 ||
        !util::fromHex(tokens[pos].text, hash)) {
      error = "invalid hash length";
      return false;
    }

    ++pos;
    return true;
  }

  // The SHA-1 of a certificate: H"..." or the path of a file with the
  // certificate. Apple's csreq takes the SHA-1 of the bytes of the file,
  // also if it is no certificate.
  bool readCertificateHash(util::Bytes &hash, std::string &error) {
    const TokenKind kind = tokens[pos].kind;

    if (kind != DOTKEY && kind != STRING && kind != PATHNAME)
      return readHash(hash, error);

    const std::string &path = tokens[pos].text;
    util::Bytes data;

    if (!util::readFile(path, data)) {
      error = path + ": not found";
      return false;
    }

    hash = crypto::hash(crypto::SHA1, data);
    ++pos;
    return true;
  }

  // leaf, root, or a number from the leaf (negative: from the root).
  // 'keyword' is the "certificate" before it.
  bool readSlot(const Token &keyword, uint32_t &slot, std::string &error) {
    const Token &token = tokens[pos];
    const bool negative = isSymbol("-") && peek(1).kind == INTEGER;

    if (token.kind == KEYWORD && token.text == "leaf") {
      slot = static_cast<uint32_t>(SlotLeaf);
    } else if (token.kind == KEYWORD && token.text == "root") {
      slot = static_cast<uint32_t>(SlotRoot);
    } else if (token.kind == INTEGER || negative) {
      if (negative)
        ++pos;

      slot = toInt32(tokens[pos].text);
      slot = negative ? 0 - slot : slot;
    } else if (isSymbol("-")) {
      ++pos;
      return expecting("INTEGER", error);
    } else {
      return unexpected(keyword, error);
    }

    ++pos;
    return true;
  }

  // A match after a key or field: exists, absent, = value (with '*' at
  // either end for begins/ends/contains), ~ value, < value, ...
  bool parseMatch(util::Bytes &out, std::string &error) {
    if (isWord("exists") || atEndOfOperand()) {
      if (isWord("exists"))
        ++pos;

      util::appendBE32(out, MATCH_EXISTS);
      return true;
    }

    if (isWord("absent")) {
      ++pos;
      util::appendBE32(out, MATCH_ABSENT);
      return true;
    }

    Match match = UNKNOWN_MATCH;

    if (isSymbol("=") || isSymbol("=="))
      match = MATCH_EQUAL;
    else if (isSymbol("~"))
      match = MATCH_CONTAINS;
    else if (isSymbol("<"))
      match = MATCH_LESS_THAN;
    else if (isSymbol(">"))
      match = MATCH_GREATER_THAN;
    else if (isSymbol("<="))
      match = MATCH_LESS_EQUAL;
    else if (isSymbol(">="))
      match = MATCH_GREATER_EQUAL;

    if (match == UNKNOWN_MATCH)
      return unexpected(tokens[pos], error);

    const Token &matchToken = tokens[pos++];

    // Apple's parser reports the operator itself if no value follows, but
    // not for '~'.
    if (match != MATCH_CONTAINS && !isValueStart(match))
      return unexpected(matchToken, error);

    if (match != MATCH_CONTAINS && isWord("timestamp")) {
      ++pos;

      if (tokens[pos].kind != STRING)
        return expecting("STRING", error);

      // The match on a date that corresponds to each operator.
      util::appendBE32(out, match == MATCH_EQUAL       ? MATCH_ON
                            : match == MATCH_LESS_THAN ? MATCH_BEFORE
                            : match == MATCH_GREATER_THAN ? MATCH_AFTER
                            : match == MATCH_LESS_EQUAL   ? MATCH_ON_OR_BEFORE
                                                          : MATCH_ON_OR_AFTER);
      util::appendBE64(out, static_cast<uint64_t>(
                                parseTimestamp(tokens[pos++].text)));
      return true;
    }

    // = *a ends with, = a* begins with, = *a* contains. A '*' in quotes is
    // a character.
    bool ends = match == MATCH_EQUAL && isSymbol("*");

    if (ends)
      ++pos;

    std::string value;

    if (!readData(value, error))
      return false;

    const bool begins = match == MATCH_EQUAL && isSymbol("*");

    if (begins)
      ++pos;

    mayTakeName = match == MATCH_EQUAL && !begins;

    if (begins && ends)
      match = MATCH_CONTAINS;
    else if (begins)
      match = MATCH_BEGINS_WITH;
    else if (ends)
      match = MATCH_ENDS_WITH;

    util::appendBE32(out, match);
    appendString(out, value);
    return true;
  }

  bool isValueStart(Match match) const {
    const TokenKind kind = tokens[pos].kind;
    return kind == DOTKEY || kind == STRING || kind == HEX ||
           isWord("timestamp") || (match == MATCH_EQUAL && isSymbol("*"));
  }

  bool atEndOfOperand() const {
    return atEnd() || isWord("and") || isWord("or") || isSymbol(")") ||
           isSymbol(";") ||
           (peek(1).kind == SYMBOL && peek(1).text == "=>");
  }

  // After "certificate <slot>" or "anchor": the hash of the certificate
  // or a field and its match (certslotspec in the grammar).
  bool parseCertificate(uint32_t slot, util::Bytes &out, std::string &error) {
    if (!isSymbol("[")) {
      skipEquals();
      util::Bytes hash;

      if (!readCertificateHash(hash, error))
        return false;

      util::appendBE32(out, OP_ANCHOR_HASH);
      util::appendBE32(out, slot);
      appendData(out, hash);
      return true;
    }

    std::string field;

    if (!expectSymbol("[", error) || !readString(field, error) ||
        !expectSymbol("]", error))
      return false;

    // The prefixes of certMatchOperation() in Apple's grammar.
    static const struct {
      const char *prefix;
      Op op;
    } Fields[] = {{"subject.", OP_CERT_FIELD},
                  {"field.", OP_CERT_GENERIC},
                  {"extension.", OP_CERT_GENERIC},
                  {"policy.", OP_CERT_POLICY},
                  {"timestamp.", OP_CERT_FIELD_DATE}};
    Op op = UNKNOWN_OP;
    std::string oid;

    for (const auto &entry : Fields) {
      if (!field.compare(0, strlen(entry.prefix), entry.prefix)) {
        op = entry.op;
        oid = field.substr(strlen(entry.prefix));
        break;
      }
    }

    if (op == UNKNOWN_OP) {
      error = field + ": unrecognized certificate field";
      return false;
    }

    util::appendBE32(out, op);
    util::appendBE32(out, slot);

    if (op == OP_CERT_FIELD) {
      appendString(out, field);
    } else if (der::isValidOID(oid)) {
      const util::Bytes encoded = der::oid(oid);
      appendData(out, util::Bytes(encoded.begin() + 2, encoded.end()));
    } else {
      error = "invalid OID " + oid;
      return false;
    }

    return parseMatch(out, error);
  }

  bool parsePrimary(util::Bytes &out, std::string &error) {
    const Token &token = tokens[pos];

    treeHeight = 0;
    mayTakeName = false;

    if (isSymbol("!")) {
      ++pos;
      util::appendBE32(out, OP_NOT);

      // Each '!' nests like a parenthesis.
      if (++depth > MaxDepth) {
        error = "the requirement is nested too deeply";
        return false;
      }

      if (!parsePrimary(out, error))
        return false;

      --depth;

      if (++treeHeight > MaxDepth) {
        error = "the requirement is nested too deeply";
        return false;
      }

      return true;
    }

    // A name in parentheses is a reference to named code (opNamedCode).
    if (isSymbol("(") &&
        (peek(1).kind == DOTKEY || peek(1).kind == STRING)) {
      util::appendBE32(out, OP_NAMED_CODE);
      appendString(out, peek(1).text);
      pos += 2;
      return expectSymbol(")", error);
    }

    if (isSymbol("(")) {
      const Token &next = peek(1);

      // What cannot start an expression is reported at the '('.
      if (next.kind == END || next.kind == INTEGER || next.text == ")" ||
          (next.kind == KEYWORD && (next.text == "and" || next.text == "or")))
        return unexpected(token, error);

      ++pos;
      util::Bytes inner;

      if (!parseExpression(inner, error) || !expectSymbol(")", error))
        return false;

      mayTakeName = false;

      util::append(out, inner);
      return true;
    }

    if (token.kind != KEYWORD)
      return unexpected(token, error);

    const std::string word = token.text;
    ++pos;

    if (word == "always" || word == "true") {
      util::appendBE32(out, OP_TRUE);
    } else if (word == "never" || word == "false") {
      util::appendBE32(out, OP_FALSE);
    } else if (word == "identifier") {
      skipEquals();
      std::string value;

      if (!readString(value, error))
        return false;

      util::appendBE32(out, OP_IDENT);
      appendString(out, value);
    } else if (word == "cdhash") {
      skipEquals();
      util::Bytes hash;

      const TokenKind kind = tokens[pos].kind;

      if (kind == DOTKEY || kind == STRING || kind == INTEGER)
        return expecting("HASHCONSTANT", error);

      if (!readHash(hash, error))
        return false;

      util::appendBE32(out, OP_CD_HASH);
      appendData(out, hash);
    } else if (word == "anchor") {
      if (isWord("apple")) {
        ++pos;

        if (isWord("generic")) {
          ++pos;
          util::appendBE32(out, OP_APPLE_GENERIC_ANCHOR);
        } else if (tokens[pos].kind == DOTKEY || tokens[pos].kind == STRING) {
          util::appendBE32(out, OP_NAMED_ANCHOR);
          appendString(out, tokens[pos++].text);
        } else {
          util::appendBE32(out, OP_APPLE_ANCHOR);
          mayTakeName = true;
        }
      } else if (isWord("generic")) {
        ++pos;

        if (!isWord("apple"))
          return expecting("\"apple\"", error);

        ++pos;
        util::appendBE32(out, OP_APPLE_GENERIC_ANCHOR);
      } else if (isWord("trusted")) {
        ++pos;
        util::appendBE32(out, OP_TRUSTED_CERTS);
      } else {
        const TokenKind kind = tokens[pos].kind;

        if (!isSymbol("[") && !isSymbol("=") && !isSymbol("==") &&
            kind != HASH && kind != DOTKEY && kind != STRING &&
            kind != PATHNAME)
          return unexpected(token, error);

        return parseCertificate(static_cast<uint32_t>(SlotRoot), out, error);
      }
    } else if (word == "certificate" || word == "cert") {
      if (isWord("trusted")) {
        ++pos;
        util::appendBE32(out, OP_TRUSTED_CERTS);
        return true;
      }

      uint32_t slot = 0;

      if (!readSlot(token, slot, error))
        return false;

      if (!isWord("trusted"))
        return parseCertificate(slot, out, error);

      ++pos;
      util::appendBE32(out, OP_TRUSTED_CERT);
      util::appendBE32(out, slot);
    } else if (word == "info" || word == "entitlement") {
      std::string key;

      if (!expectSymbol("[", error) || !readString(key, error) ||
          !expectSymbol("]", error))
        return false;

      util::appendBE32(out, word == "info" ? OP_INFO_KEY_FIELD
                                           : OP_ENTITLEMENT_FIELD);
      appendString(out, key);
      return parseMatch(out, error);
    } else if (word == "platform") {
      const bool equals = isSymbol("=") || isSymbol("==");
      skipEquals();

      if (tokens[pos].kind != INTEGER) {
        if (atEnd() && !equals)
          return unexpected(tokens[pos], error);

        return expecting("INTEGER", error);
      }

      util::appendBE32(out, static_cast<uint32_t>(OP_PLATFORM));
      util::appendBE32(out, toInt32(tokens[pos++].text));
    } else if (word == "notarized") {
      util::appendBE32(out, OP_NOTARIZED);
    } else if (word == "legacy") {
      util::appendBE32(out, OP_LEGACY_DEV_ID);
    } else {
      return unexpected(token, error);
    }

    return true;
  }

  const std::vector<Token> &tokens;
  size_t pos;
  int depth;
  // Height of the operator tree that the last parse function produced. The
  // decompiler limits the depth to MaxDepth, so the parser must too.
  int treeHeight = 0;
  bool mayTakeName = false;
};

util::Bytes wrapExpression(const util::Bytes &expression) {
  util::Bytes blob;
  util::appendBE32(blob, blob::MagicRequirement);
  util::appendBE32(blob, static_cast<uint32_t>(expression.size() + 12));
  util::appendBE32(blob, KindExpression);
  util::append(blob, expression);
  return blob;
}

bool getTypeOfName(const std::string &name, uint32_t &type) {
  static const char *const Names[] = {"host", "guest", "designated",
                                      "library", "plugin"};

  for (uint32_t i = 0; i < 5; ++i) {
    if (name == Names[i]) {
      type = i + 1;
      return true;
    }
  }

  return false;
}

// The type before "=>" in a requirement set.
bool isRequirementType(const Token &token, uint32_t &type) {
  if (token.kind == INTEGER) {
    type = toInt32(token.text);
    return true;
  }

  return token.kind == KEYWORD && getTypeOfName(token.text, type);
}

// As Apple's decompiler writes the type: 0 is "invalid", which cannot be
// compiled again.
std::string getNameOfType(uint32_t type) {
  static const char *const Names[] = {"invalid", "host",    "guest",
                                      "designated", "library", "plugin"};
  return type <= 5 ? Names[type]
                   : "/*unknown type*/ " +
                         std::to_string(static_cast<int32_t>(type));
}

//
// Decompiling
//

// A string as Apple's codesign writes it: without quotes if it consists
// of letters and digits (and dots, with 'dots'), does not start with a
// digit and is no word of the language; as hexadecimal "0x..." if it has
// characters that cannot be printed; in quotes otherwise. The empty string
// is quoted.
std::string quote(const std::string &text, bool dots = false) {
  bool simple =
      !text.empty() && !isdigit(static_cast<unsigned char>(text[0]));

  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (!isgraph(byte) && !isspace(byte))
      return "0x" + util::toHex(util::toBytes(text));

    simple = simple && (isalnum(byte) || (c == '.' && dots));
  }

  simple = simple && !isKeyword(text);

  if (simple)
    return text;

  std::string out = "\"";

  for (char c : text) {
    if (c == '"' || c == '\\')
      out += '\\';

    out += c;
  }

  return out + "\"";
}

std::string slotName(int32_t slot) {
  if (slot == SlotLeaf)
    return "leaf";

  if (slot == SlotRoot)
    return "root";

  return std::to_string(slot);
}

enum Precedence { TOP, IN_OR, IN_AND, IN_NOT };

// A time in seconds since 2001-01-01 00:00:00 UTC as the description of a
// CFDate on macOS 26: "<2020-01-01 00:00:00 +0000>". The calendar is the
// Julian one before 1582-10-15, years before 1 are 0, -1, ..., and "<>"
// stands for a time out of the range of ICU (its MIN_MILLIS and
// MAX_MILLIS).
std::string formatTimestamp(int64_t seconds) {
  const int64_t minimum = -184303902528000LL - 978307200;
  const int64_t maximum = 183882168921600LL - 978307200;

  if (seconds < minimum || seconds > maximum)
    return "<>";

  int64_t days = seconds / 86400, time = seconds % 86400;

  if (time < 0) {
    time += 86400;
    days -= 1;
  }

  // Days since 0000-03-01, in 4-year cycles of the Julian calendar or
  // 400-year cycles of the Gregorian one; 2451911 is the Julian day number
  // of 2001-01-01 and 2299161 that of 1582-10-15.
  const int64_t dayNumber = days + 2451911;
  const bool julian = dayNumber < 2299161;
  const int64_t cycle = julian ? 1461 : 146097;
  const int64_t z = dayNumber - (julian ? 1721118 : 1721120);
  const int64_t era = (z >= 0 ? z : z - cycle + 1) / cycle;
  const int64_t dayOfEra = z - era * cycle;
  const int64_t yearOfEra =
      julian ? (dayOfEra - dayOfEra / 1460) / 365
             : (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 -
                dayOfEra / 146096) /
                   365;
  const int64_t dayOfYear =
      dayOfEra - 365 * yearOfEra - yearOfEra / 4 +
      (julian ? 0 : yearOfEra / 100 - yearOfEra / 400);
  const int64_t monthIndex = (5 * dayOfYear + 2) / 153;
  const int64_t day = dayOfYear - (153 * monthIndex + 2) / 5 + 1;
  const int64_t month = monthIndex < 10 ? monthIndex + 3 : monthIndex - 9;
  const int64_t year =
      yearOfEra + era * (julian ? 4 : 400) + (month <= 2 ? 1 : 0);

  char text[64];
  snprintf(text, sizeof(text), "<%s%04lld-%02d-%02d %02d:%02d:%02d +0000>",
           year < 0 ? "-" : "", static_cast<long long>(year < 0 ? -year : year),
           static_cast<int>(month), static_cast<int>(day),
           static_cast<int>(time / 3600), static_cast<int>(time / 60 % 60),
           static_cast<int>(time % 60));
  return text;
}

bool decompileMatch(Reader &reader, std::string &out) {
  uint32_t match = 0;
  util::Bytes value;

  if (!reader.readWord(match))
    return false;

  if (match == MATCH_EXISTS) {
    out += " /* exists */";
    return true;
  }

  if (match == MATCH_ABSENT) {
    // Apple's decompiler prints the trailing space too.
    out += " absent ";
    return true;
  }

  if (match >= MATCH_ON && match <= MATCH_ON_OR_AFTER) {
    static const char *const Operators[] = {" = ", " < ", " > ", " <= ",
                                            " >= "};
    uint64_t seconds = 0;

    if (!reader.readWord64(seconds))
      return false;

    out += Operators[match - MATCH_ON] +
           formatTimestamp(static_cast<int64_t>(seconds));
    return true;
  }

  if (!reader.readData(value))
    return false;

  const std::string text = util::toString(value);

  switch (match) {
  case MATCH_EQUAL:
    out += " = " + quote(text);
    return true;
  case MATCH_CONTAINS:
    out += " ~ " + quote(text);
    return true;
  case MATCH_BEGINS_WITH:
    out += " = " + quote(text) + "*";
    return true;
  case MATCH_ENDS_WITH:
    out += " = *" + quote(text);
    return true;
  case MATCH_LESS_THAN:
    out += " < " + quote(text);
    return true;
  case MATCH_GREATER_THAN:
    out += " > " + quote(text);
    return true;
  case MATCH_LESS_EQUAL:
    out += " <= " + quote(text);
    return true;
  case MATCH_GREATER_EQUAL:
    out += " >= " + quote(text);
    return true;
  default:
    return false;
  }
}

bool decompileOp(Reader &reader, Precedence context, int depth,
                 std::string &out) {
  uint32_t word = 0;

  if (depth > MaxDepth || !reader.readWord(word))
    return false;

  const uint32_t op = word & ~OpFlagMask;
  util::Bytes data;
  uint32_t slot = 0;

  switch (op) {
  case OP_FALSE:
    out += "never";
    return true;
  case OP_TRUE:
    out += "always";
    return true;
  case OP_IDENT:
    if (!reader.readData(data))
      return false;

    out += "identifier " + quote(util::toString(data));
    return true;
  case OP_APPLE_ANCHOR:
    out += "anchor apple";
    return true;
  case OP_APPLE_GENERIC_ANCHOR:
    out += "anchor apple generic";
    return true;
  case OP_ANCHOR_HASH:
    if (!reader.readWord(slot) || !reader.readData(data))
      return false;

    out += "certificate " + slotName(static_cast<int32_t>(slot)) +
           " = H\"" + util::toHex(data) + "\"";
    return true;
  case OP_INFO_KEY_VALUE: {
    util::Bytes value;

    if (!reader.readData(data) || !reader.readData(value))
      return false;

    out += "info[" + quote(util::toString(data), /*dots=*/true) + "] = " +
           quote(util::toString(value));
    return true;
  }
  case OP_AND:
  case OP_OR: {
    const Precedence own = op == OP_AND ? IN_AND : IN_OR;
    const bool parentheses = context > own;

    if (parentheses)
      out += "(";

    if (!decompileOp(reader, own, depth + 1, out))
      return false;

    out += op == OP_AND ? " and " : " or ";

    if (!decompileOp(reader, own, depth + 1, out))
      return false;

    if (parentheses)
      out += ")";

    return true;
  }
  case OP_CD_HASH:
    if (!reader.readData(data))
      return false;

    out += "cdhash H\"" + util::toHex(data) + "\"";
    return true;
  case OP_NOT:
    out += "! ";
    return decompileOp(reader, IN_NOT, depth + 1, out);
  case OP_INFO_KEY_FIELD:
  case OP_ENTITLEMENT_FIELD:
    if (!reader.readData(data))
      return false;

    out += std::string(op == OP_INFO_KEY_FIELD ? "info[" : "entitlement[") +
           quote(util::toString(data), /*dots=*/true) + "]";
    return decompileMatch(reader, out);
  case OP_CERT_FIELD:
    if (!reader.readWord(slot) || !reader.readData(data))
      return false;

    out += "certificate " + slotName(static_cast<int32_t>(slot)) + "[" +
           quote(util::toString(data), /*dots=*/true) + "]";
    return decompileMatch(reader, out);
  case OP_CERT_GENERIC:
  case OP_CERT_POLICY:
  case OP_CERT_FIELD_DATE: {
    if (!reader.readWord(slot) || !reader.readData(data))
      return false;

    util::Bytes encoded = der::encode(der::TagOID, data);
    der::Reader oidReader(encoded);
    der::Element element;
    std::string oid;

    if (!oidReader.next(element) || !der::parseOID(element, oid))
      return false;

    out += "certificate " + slotName(static_cast<int32_t>(slot)) + "[" +
           (op == OP_CERT_GENERIC  ? "field."
            : op == OP_CERT_POLICY ? "policy."
                                   : "timestamp.") +
           oid + "]";
    return decompileMatch(reader, out);
  }
  case OP_TRUSTED_CERT:
    if (!reader.readWord(slot))
      return false;

    out += "certificate " + slotName(static_cast<int32_t>(slot)) + " trusted";
    return true;
  case OP_TRUSTED_CERTS:
    out += "anchor trusted";
    return true;
  case OP_NAMED_ANCHOR:
  case OP_NAMED_CODE:
    if (!reader.readData(data))
      return false;

    out += op == OP_NAMED_ANCHOR
               ? "anchor apple " + quote(util::toString(data))
               : "(" + quote(util::toString(data)) + ")";
    return true;
  case OP_PLATFORM:
    if (!reader.readWord(slot))
      return false;

    out += "platform = " + std::to_string(static_cast<int32_t>(slot));
    return true;
  case OP_NOTARIZED:
    out += "notarized";
    return true;
  case OP_LEGACY_DEV_ID:
    out += "legacy";
    return true;
  default:
    return false;
  }
}

bool decompileRequirement(const util::Bytes &blob, std::string &text) {
  if (blob.size() < 12 ||
      util::readBE32(blob.data()) != blob::MagicRequirement ||
      util::readBE32(blob.data() + 4) != blob.size() ||
      util::readBE32(blob.data() + 8) != KindExpression)
    return false;

  Reader reader(blob.data() + 12, blob.size() - 12);
  return decompileOp(reader, TOP, 0, text);
}

//
// Evaluation
//

// The operator and the right side of a match: a text or a time, or none for
// MATCH_EXISTS and MATCH_ABSENT.
struct Operand {
  Operand() : op(MATCH_EXISTS), time(0) {}

  uint32_t op;
  std::string text;
  int64_t time; // seconds since 2001-01-01 00:00:00 UTC
};

// CFStringCompare() of Apple's CoreFoundation with
// kCFCompareNumerically: numbers in the texts compare by their value, so
// "1.10" is greater than "1.9". Returns less than, equal to or greater than
// 0.
int compareNumerically(const std::string &a, const std::string &b) {
  size_t i = 0, j = 0;

  while (i < a.size() && j < b.size()) {
    if (isDigit(a[i]) && isDigit(b[j])) {
      const auto readNumber = [](const std::string &text, size_t &pos) {
        size_t begin = pos;

        while (pos < text.size() && isDigit(text[pos]))
          ++pos;

        while (begin + 1 < pos && text[begin] == '0')
          ++begin;

        return text.substr(begin, pos - begin);
      };
      const std::string x = readNumber(a, i), y = readNumber(b, j);

      if (x.size() != y.size())
        return x.size() < y.size() ? -1 : 1;

      if (x != y)
        return x < y ? -1 : 1;

      continue;
    }

    if (a[i] != b[j])
      return static_cast<unsigned char>(a[i]) <
                     static_cast<unsigned char>(b[j])
                 ? -1
                 : 1;

    ++i;
    ++j;
  }

  return i < a.size() ? 1 : j < b.size() ? -1 : 0;
}

bool matchText(const Operand &match, const std::string &text) {
  const std::string &value = match.text;

  switch (match.op) {
  case MATCH_EQUAL:
    return text == value;
  // CFStringFindWithOptions() does not find an empty text.
  case MATCH_CONTAINS:
    return !value.empty() && text.find(value) != std::string::npos;
  case MATCH_BEGINS_WITH:
    return !value.empty() && !text.compare(0, value.size(), value);
  case MATCH_ENDS_WITH:
    return !value.empty() && text.size() >= value.size() &&
           !text.compare(text.size() - value.size(), value.size(), value);
  case MATCH_LESS_THAN:
    return compareNumerically(text, value) < 0;
  case MATCH_GREATER_THAN:
    return compareNumerically(text, value) > 0;
  case MATCH_LESS_EQUAL:
    return compareNumerically(text, value) <= 0;
  case MATCH_GREATER_EQUAL:
    return compareNumerically(text, value) >= 0;
  default:
    return false;
  }
}

bool matchTime(const Operand &match, int64_t time) {
  switch (match.op) {
  case MATCH_ON:
    return time == match.time;
  case MATCH_BEFORE:
    return time < match.time;
  case MATCH_AFTER:
    return time > match.time;
  case MATCH_ON_OR_BEFORE:
    return time <= match.time;
  case MATCH_ON_OR_AFTER:
    return time >= match.time;
  default:
    return false;
  }
}

// A match on a value of a property list, as Requirement::Interpreter::Match
// of Apple's libsecurity_codesigning: only a text matches a text and only a
// date matches a time, false does not "exist", and one element of an array
// is enough. Fails for a date that cannot be compared.
bool matchValue(const Operand &match, const plist::Value &value, bool &result) {
  result = false;

  switch (value.type) {
  case plist::Value::NONE:
    result = match.op == MATCH_ABSENT;
    return true;
  case plist::Value::ARRAY:
    for (const plist::Value &element : value.values) {
      if (!matchValue(match, element, result))
        return false;

      if (result)
        return true;
    }

    break;
  case plist::Value::STRING:
    result = matchText(match, value.string);
    break;
  case plist::Value::DATE:
    if (match.op >= MATCH_ON && match.op <= MATCH_ON_OR_AFTER) {
      // "2020-01-01T00:00:00Z" without the punctuation.
      std::string text;

      for (char c : value.string) {
        if (isDigit(c) || c == 'Z')
          text += c;
      }

      if (text.size() != 15 || value.string.size() != 20)
        return false;

      result = matchTime(match, parseTimestamp(text));
    }

    break;
  default:
    break;
  }

  if (match.op == MATCH_EXISTS)
    result = value.type != plist::Value::BOOLEAN || value.boolean;

  return true;
}

const Certificate *getCertificate(const Context &context, int32_t slot) {
  const size_t count = context.certificates.size();
  // A negative slot counts from the root. One beyond the leaf wraps around
  // and is not below count.
  const size_t index = slot >= 0 ? static_cast<size_t>(slot)
                                 : count + static_cast<size_t>(slot);
  return index < count ? &context.certificates[index] : nullptr;
}

bool hasAppleRoot(const Context &context) {
  const Certificate *root = getCertificate(context, SlotRoot);
  return root && isAppleRoot(root->der);
}

// Whether Apple signed the code as its own software. The certificates of
// developers have Apple's root, too, but another CA below it and no marker
// (Requirement::Interpreter::appleSigned() of Apple's
// libsecurity_codesigning). Apple's codesign also accepts the ad hoc
// signatures of the trust cache of the running system.
bool isAppleSoftware(const Context &context) {
  const Certificate *leaf = getCertificate(context, 0);
  const Certificate *issuer = getCertificate(context, -2);

  if (!hasAppleRoot(context) || !leaf || !issuer ||
      !leaf->extensions.count("1.2.840.113635.100.6.22"))
    return false;

  const auto name = issuer->subject.find("CN");
  const auto organization = issuer->subject.find("O");
  return name != issuer->subject.end() &&
         name->second == "Apple Code Signing Certification Authority" &&
         organization != issuer->subject.end() &&
         organization->second == "Apple Inc.";
}

const plist::Value &getValue(const plist::Value *dict,
                             const util::Bytes &key) {
  static const plist::Value None;
  return dict ? (*dict)[util::toString(key).c_str()] : None;
}

bool readMatch(Reader &reader, Operand &match) {
  util::Bytes text;
  uint64_t time = 0;

  if (!reader.readWord(match.op))
    return false;

  if (match.op >= MATCH_ON && match.op <= MATCH_ON_OR_AFTER) {
    if (!reader.readWord64(time))
      return false;

    match.time = static_cast<int64_t>(time);
    return true;
  }

  if (match.op == MATCH_EXISTS || match.op == MATCH_ABSENT)
    return true;

  if (!reader.readData(text))
    return false;

  match.text = util::toString(text);
  return true;
}

void addUnchecked(const Context &context, const char *term) {
  if (context.unchecked)
    context.unchecked->insert(term);
}

bool evaluateOp(Reader &reader, const Context &context, int depth,
                bool &result) {
  uint32_t word = 0;

  if (depth > MaxDepth || !reader.readWord(word))
    return false;

  const uint32_t op = word & ~OpFlagMask;
  util::Bytes data, value;
  uint32_t slot = 0;
  Operand match;

  switch (op) {
  case OP_FALSE:
  case OP_TRUE:
    result = op == OP_TRUE;
    return true;
  case OP_IDENT:
    if (!reader.readData(data))
      return false;

    result = context.identifier == util::toString(data);
    return true;
  case OP_APPLE_ANCHOR:
    result = isAppleSoftware(context);
    return true;
  case OP_APPLE_GENERIC_ANCHOR:
    result = hasAppleRoot(context);
    return true;
  case OP_ANCHOR_HASH: {
    if (!reader.readWord(slot) || !reader.readData(data))
      return false;

    const Certificate *certificate =
        getCertificate(context, static_cast<int32_t>(slot));
    result = certificate &&
             crypto::hash(crypto::SHA1, certificate->der) == data;
    return true;
  }
  case OP_INFO_KEY_VALUE:
    if (!reader.readData(data) || !reader.readData(value))
      return false;

    match.op = MATCH_EQUAL;
    match.text = util::toString(value);
    return matchValue(match, getValue(context.infoPlist, data), result);
  case OP_AND:
  case OP_OR: {
    bool left = false, right = false;

    if (!evaluateOp(reader, context, depth + 1, left) ||
        !evaluateOp(reader, context, depth + 1, right))
      return false;

    result = op == OP_AND ? left && right : left || right;
    return true;
  }
  case OP_CD_HASH:
    if (!reader.readData(data))
      return false;

    result = !context.cdHash.empty() && context.cdHash == data;
    return true;
  case OP_NOT:
    if (!evaluateOp(reader, context, depth + 1, result))
      return false;

    result = !result;
    return true;
  case OP_INFO_KEY_FIELD:
  case OP_ENTITLEMENT_FIELD: {
    if (!reader.readData(data) || !readMatch(reader, match))
      return false;

    return matchValue(match,
                      getValue(op == OP_INFO_KEY_FIELD ? context.infoPlist
                                                       : context.entitlements,
                               data),
                      result);
  }
  case OP_CERT_FIELD: {
    if (!reader.readWord(slot) || !reader.readData(data) ||
        !readMatch(reader, match))
      return false;

    const Certificate *certificate =
        getCertificate(context, static_cast<int32_t>(slot));
    const std::string field = util::toString(data);
    result = false;

    // The compiler does not take this field, but Apple's codesign evaluates
    // it, with the addresses of the subjectAltName extension.
    if (certificate && field == "email")
      return false;

    // Without the certificate or the attribute, "absent" is false, too.
    if (certificate && !field.compare(0, 8, "subject.")) {
      const auto entry = certificate->subject.find(field.substr(8));

      if (entry != certificate->subject.end())
        return matchValue(match, plist::makeString(entry->second), result);
    }

    return true;
  }
  case OP_CERT_GENERIC:
  case OP_CERT_POLICY:
  case OP_CERT_FIELD_DATE: {
    if (!reader.readWord(slot) || !reader.readData(data) ||
        !readMatch(reader, match))
      return false;

    const Certificate *certificate =
        getCertificate(context, static_cast<int32_t>(slot));
    const util::Bytes encoded = der::encode(der::TagOID, data);
    der::Reader oidReader(encoded);
    der::Element element;
    std::string oid;

    if (!oidReader.next(element) || !der::parseOID(element, oid))
      return false;

    if (op == OP_CERT_FIELD_DATE) {
      int64_t time = 0;

      if (certificate) {
        const auto entry = certificate->extensionTexts.find(oid);

        if (entry != certificate->extensionTexts.end())
          time = parseTimestamp(entry->second);
      }

      // Without the certificate or a date in the extension, only "absent" is
      // true.
      if (!time || match.op == MATCH_EXISTS || match.op == MATCH_ABSENT)
        result = match.op == (time ? MATCH_EXISTS : MATCH_ABSENT);
      else
        result = matchTime(match, time);

      return true;
    }

    const std::set<std::string> none;
    const std::set<std::string> &set =
        !certificate           ? none
        : op == OP_CERT_POLICY ? certificate->policies
                               : certificate->extensions;
    // Without the certificate, "absent" is false, too.
    result = certificate &&
             match.op == (set.count(oid) ? MATCH_EXISTS : MATCH_ABSENT);
    return true;
  }
  case OP_TRUSTED_CERT:
    if (!reader.readWord(slot))
      return false;

    // Trust settings live in the keychains of macOS.
    addUnchecked(context, "trusted");
    result = false;
    return true;
  case OP_TRUSTED_CERTS:
  case OP_NOTARIZED:
  case OP_LEGACY_DEV_ID:
    addUnchecked(context, op == OP_TRUSTED_CERTS ? "anchor trusted"
                          : op == OP_NOTARIZED   ? "notarized"
                                                 : "legacy");
    result = false;
    return true;
  case OP_NAMED_ANCHOR:
  case OP_NAMED_CODE:
    if (!reader.readData(data))
      return false;

    addUnchecked(context, op == OP_NAMED_ANCHOR ? "a named anchor"
                                                : "a named requirement");
    result = false;
    return true;
  case OP_PLATFORM:
    if (!reader.readWord(slot))
      return false;

    result = context.platform == slot;
    return true;
  default:
    return false;
  }
}

} // unnamed namespace

bool compileExpression(const std::string &text, util::Bytes &requirement,
                       std::string &error, bool escapedBackslash) {
  std::vector<Token> tokens;

  if (!tokenize(text, tokens, error, escapedBackslash))
    return false;

  Parser parser(tokens);
  util::Bytes expression;

  if (!parser.parseExpression(expression, error))
    return false;

  parser.skipSemicolons();

  if (!parser.atEnd())
    return parser.failAfterPrimary("EOF", error);

  requirement = wrapExpression(expression);
  return true;
}

bool compile(const std::string &text, util::Bytes &blob, std::string &error) {
  std::vector<Token> tokens;

  if (!tokenize(text, tokens, error))
    return false;

  uint32_t type = 0;

  if (!isRequirementType(tokens[0], type)) {
    if (tokens.size() > 1 && tokens[1].kind == SYMBOL && tokens[1].text == "=>")
      return Parser::unexpected(tokens[0], error);

    return compileExpression(text, blob, error);
  }

  // Ordered by type; a later requirement of a type replaces an earlier
  // one, as in Apple's Requirements::Maker.
  Parser parser(tokens);
  std::map<uint32_t, util::Bytes> requirements;

  while (!parser.atEnd()) {
    if (!isRequirementType(parser.peek(), type))
      return parser.failAfterPrimary("EOF", error);

    parser.skip();

    if (!parser.isSymbol("=>"))
      return parser.expecting("ARROW", error);

    parser.skip();
    util::Bytes expression;

    if (!parser.parseExpression(expression, error))
      return false;

    parser.skipSemicolons();
    requirements[type] = wrapExpression(expression);
  }

  std::vector<blob::Entry> entries;

  for (const auto &requirement : requirements) {
    blob::Entry entry;
    entry.type = requirement.first;
    entry.payload = requirement.second;
    entries.push_back(entry);
  }

  blob = blob::makeSuperBlob(blob::MagicRequirements, entries);
  return true;
}

bool parseSet(const util::Bytes &blob,
              std::vector<blob::Entry> &requirements, std::string &error) {
  std::vector<blob::Entry> result;
  std::string detail;

  if (!blob::parseSuperBlob(blob.data(), blob.size(),
                            blob::MagicRequirements,
                            blob::RequirementSetProfile, result, detail)) {
    error = "invalid requirement set";
    return false;
  }

  requirements = result;
  error.clear();
  return true;
}

bool decompile(const util::Bytes &blob, std::string &text,
               std::string &error) {
  if (blob.size() >= 4 &&
      util::readBE32(blob.data()) == blob::MagicRequirement) {
    text.clear();

    if (!decompileRequirement(blob, text)) {
      error = "invalid requirement";
      return false;
    }

    return true;
  }

  std::vector<blob::Entry> entries;

  if (!parseSet(blob, entries, error))
    return false;

  std::string result;

  for (const auto &entry : entries) {
    std::string expression;

    if (!decompileRequirement(entry.payload, expression)) {
      error = "invalid requirement";
      return false;
    }

    result += getNameOfType(entry.type) + " => " + expression + "\n";
  }

  text = result;
  return true;
}

bool evaluate(const util::Bytes &requirement, const Context &context,
              bool &satisfied, std::string &error) {
  if (requirement.size() < 12 ||
      util::readBE32(requirement.data()) != blob::MagicRequirement ||
      util::readBE32(requirement.data() + 8) != KindExpression) {
    error = "invalid requirement";
    return false;
  }

  Reader reader(requirement.data() + 12, requirement.size() - 12);

  if (!evaluateOp(reader, context, 0, satisfied)) {
    error = "invalid requirement";
    return false;
  }

  return true;
}

} // namespace requirements

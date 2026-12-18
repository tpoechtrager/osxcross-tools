/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "requirements/requirements.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"

namespace requirements {

const char *const AppleRootCASHA1 =
    "611e5b662c593a08ff58d14ae22452d198df6c60";

namespace {

constexpr uint32_t MagicRequirement = 0xfade0c00;
constexpr uint32_t MagicRequirements = 0xfade0c01;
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
constexpr int MaxDepth = 64;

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

enum TokenKind { WORD, STRING, HASH, SYMBOL, END };

struct Token {
  TokenKind kind;
  std::string text;
};

bool tokenize(const std::string &text, std::vector<Token> &tokens,
              std::string &error) {
  size_t i = 0;

  while (i < text.size()) {
    const char c = text[i];

    if (isspace(static_cast<unsigned char>(c))) {
      ++i;
    } else if (!text.compare(i, 2, "/*")) {
      const size_t end = text.find("*/", i + 2);

      if (end == std::string::npos) {
        error = "unterminated comment";
        return false;
      }

      i = end + 2;
    } else if (c == '#' || !text.compare(i, 2, "//")) {
      while (i < text.size() && text[i] != '\n')
        ++i;
    } else if (c == '"' || (c == 'H' && i + 1 < text.size() &&
                            text[i + 1] == '"')) {
      const bool hash = c == 'H';
      std::string value;
      i += hash ? 2 : 1;

      while (i < text.size() && text[i] != '"') {
        if (text[i] == '\\' && i + 1 < text.size())
          ++i;

        value += text[i++];
      }

      if (i == text.size()) {
        error = "unterminated string";
        return false;
      }

      ++i;
      tokens.push_back({hash ? HASH : STRING, value});
    } else if (isalnum(static_cast<unsigned char>(c)) || c == '_' ||
               c == '.' || c == '*' || c == '-') {
      std::string value;

      while (i < text.size() &&
             (isalnum(static_cast<unsigned char>(text[i])) ||
              strchr("_.*-", text[i])))
        value += text[i++];

      tokens.push_back({WORD, value});
    } else {
      static const char *const Symbols[] = {"=>", "<=", ">=", "(", ")", "[",
                                            "]",  "=",  "<",  ">", "!", "~"};
      bool found = false;

      for (const char *symbol : Symbols) {
        if (!text.compare(i, strlen(symbol), symbol)) {
          tokens.push_back({SYMBOL, symbol});
          i += strlen(symbol);
          found = true;
          break;
        }
      }

      if (!found) {
        error = std::string("unexpected character '") + c + "'";
        return false;
      }
    }
  }

  tokens.push_back({END, ""});
  return true;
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

    while (isWord("or")) {
      ++pos;
      util::Bytes right;

      if (!parseTerm(right, error))
        return false;

      util::Bytes combined;
      util::appendBE32(combined, OP_OR);
      util::append(combined, left);
      util::append(combined, right);
      left.swap(combined);
    }

    --depth;
    out = left;
    return true;
  }

  bool isWord(const char *word) const {
    return tokens[pos].kind == WORD && tokens[pos].text == word;
  }

  bool isSymbol(const char *symbol) const {
    return tokens[pos].kind == SYMBOL && tokens[pos].text == symbol;
  }

  const Token &peek(size_t ahead = 0) const {
    return tokens[std::min(pos + ahead, tokens.size() - 1)];
  }

  void skip() { ++pos; }

  bool atEnd() const { return tokens[pos].kind == END; }

private:
  bool parseTerm(util::Bytes &out, std::string &error) {
    util::Bytes left;

    if (!parsePrimary(left, error))
      return false;

    while (isWord("and")) {
      ++pos;
      util::Bytes right;

      if (!parsePrimary(right, error))
        return false;

      util::Bytes combined;
      util::appendBE32(combined, OP_AND);
      util::append(combined, left);
      util::append(combined, right);
      left.swap(combined);
    }

    out = left;
    return true;
  }

  bool expectSymbol(const char *symbol, std::string &error) {
    if (!isSymbol(symbol)) {
      error = std::string("expected '") + symbol + "' instead of '" +
              tokens[pos].text + "'";
      return false;
    }

    ++pos;
    return true;
  }

  bool readValue(std::string &value, std::string &error) {
    if (tokens[pos].kind != WORD && tokens[pos].kind != STRING) {
      error = "expected a value instead of '" + tokens[pos].text + "'";
      return false;
    }

    value = tokens[pos++].text;
    return true;
  }

  bool readHash(util::Bytes &hash, std::string &error) {
    if (tokens[pos].kind != HASH || !util::fromHex(tokens[pos].text, hash)) {
      error = "expected a hash H\"...\"";
      return false;
    }

    ++pos;
    return true;
  }

  // leaf, root, anchor, or a number from the leaf (negative: from the
  // root).
  bool readSlot(int32_t &slot, std::string &error) {
    const Token &token = tokens[pos];

    if (token.kind == WORD && token.text == "leaf") {
      slot = SlotLeaf;
    } else if (token.kind == WORD &&
               (token.text == "root" || token.text == "anchor")) {
      slot = SlotRoot;
    } else if (token.kind == WORD && !token.text.empty() &&
               (isdigit(static_cast<unsigned char>(token.text[0])) ||
                token.text[0] == '-')) {
      slot = static_cast<int32_t>(strtol(token.text.c_str(), nullptr, 10));
    } else {
      error = "expected a certificate slot instead of '" + token.text + "'";
      return false;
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

    if (isSymbol("="))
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

    if (match == UNKNOWN_MATCH) {
      error = "expected a match instead of '" + tokens[pos].text + "'";
      return false;
    }

    ++pos;

    // A '*' outside of quotes makes = a wildcard match: *"a" or *a ends
    // with, "a"* or a* begins with, *a* contains. In quotes it is a
    // character.
    bool ends = match == MATCH_EQUAL && isWord("*");

    if (ends)
      ++pos;

    const bool quoted = tokens[pos].kind == STRING;
    std::string value;

    if (!readValue(value, error))
      return false;

    bool begins = match == MATCH_EQUAL && isWord("*");

    if (begins)
      ++pos;

    if (match == MATCH_EQUAL && !quoted && value.size() > 1) {
      if (value.back() == '*') {
        begins = true;
        value.pop_back();
      }

      if (value.size() > 1 && value.front() == '*') {
        ends = true;
        value.erase(0, 1);
      }
    }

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

  bool atEndOfOperand() const {
    return atEnd() || isWord("and") || isWord("or") || isSymbol(")") ||
           (tokens[pos].kind == WORD && peek(1).kind == SYMBOL &&
            peek(1).text == "=>");
  }

  bool parseCertificate(util::Bytes &out, std::string &error) {
    int32_t slot = SlotLeaf;

    if (!readSlot(slot, error))
      return false;

    if (isWord("trusted")) {
      ++pos;
      util::appendBE32(out, OP_TRUSTED_CERT);
      util::appendBE32(out, static_cast<uint32_t>(slot));
      return true;
    }

    if (isSymbol("=")) {
      ++pos;
      util::Bytes hash;

      if (!readHash(hash, error))
        return false;

      util::appendBE32(out, OP_ANCHOR_HASH);
      util::appendBE32(out, static_cast<uint32_t>(slot));
      appendData(out, hash);
      return true;
    }

    std::string field;

    if (!expectSymbol("[", error) || !readValue(field, error) ||
        !expectSymbol("]", error))
      return false;

    if (!field.compare(0, 6, "field.") || !field.compare(0, 7, "policy.")) {
      const bool policy = field[0] == 'p';
      const std::string oid = field.substr(policy ? 7 : 6);

      if (!der::isValidOID(oid)) {
        error = "invalid OID " + oid;
        return false;
      }

      const util::Bytes encoded = der::oid(oid);

      util::appendBE32(out, policy ? OP_CERT_POLICY : OP_CERT_GENERIC);
      util::appendBE32(out, static_cast<uint32_t>(slot));
      appendData(out, util::Bytes(encoded.begin() + 2, encoded.end()));
    } else {
      util::appendBE32(out, OP_CERT_FIELD);
      util::appendBE32(out, static_cast<uint32_t>(slot));
      appendString(out, field);
    }

    return parseMatch(out, error);
  }

  bool parsePrimary(util::Bytes &out, std::string &error) {
    const Token &token = tokens[pos];

    if (isSymbol("!")) {
      ++pos;
      util::appendBE32(out, OP_NOT);
      return parsePrimary(out, error);
    }

    if (isSymbol("(")) {
      ++pos;
      util::Bytes inner;

      if (!parseExpression(inner, error) || !expectSymbol(")", error))
        return false;

      util::append(out, inner);
      return true;
    }

    if (token.kind != WORD) {
      error = "unexpected '" + token.text + "'";
      return false;
    }

    const std::string word = token.text;
    ++pos;

    if (word == "always" || word == "true") {
      util::appendBE32(out, OP_TRUE);
    } else if (word == "never" || word == "false") {
      util::appendBE32(out, OP_FALSE);
    } else if (word == "identifier") {
      if (isSymbol("="))
        ++pos;

      std::string value;

      if (!readValue(value, error))
        return false;

      util::appendBE32(out, OP_IDENT);
      appendString(out, value);
    } else if (word == "cdhash") {
      util::Bytes hash;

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
        } else {
          util::appendBE32(out, OP_APPLE_ANCHOR);
        }
      } else if (isWord("trusted")) {
        ++pos;
        util::appendBE32(out, OP_TRUSTED_CERTS);
      } else if (isSymbol("=")) {
        ++pos;
        util::Bytes hash;

        if (!readHash(hash, error))
          return false;

        util::appendBE32(out, OP_ANCHOR_HASH);
        util::appendBE32(out, static_cast<uint32_t>(SlotRoot));
        appendData(out, hash);
      } else {
        std::string name;

        if (!readValue(name, error))
          return false;

        util::appendBE32(out, OP_NAMED_ANCHOR);
        appendString(out, name);
      }
    } else if (word == "certificate" || word == "cert") {
      return parseCertificate(out, error);
    } else if (word == "info" || word == "entitlement") {
      std::string key;

      if (!expectSymbol("[", error) || !readValue(key, error) ||
          !expectSymbol("]", error))
        return false;

      util::appendBE32(out, word == "info" ? OP_INFO_KEY_FIELD
                                           : OP_ENTITLEMENT_FIELD);
      appendString(out, key);
      return parseMatch(out, error);
    } else if (word == "platform") {
      std::string value;

      if (!expectSymbol("=", error) || !readValue(value, error))
        return false;

      util::appendBE32(out, OP_PLATFORM);
      util::appendBE32(out,
                       static_cast<uint32_t>(strtoul(value.c_str(), nullptr,
                                                     0)));
    } else if (word == "notarized") {
      util::appendBE32(out, OP_NOTARIZED);
    } else if (word == "legacy") {
      util::appendBE32(out, OP_LEGACY_DEV_ID);
    } else {
      error = "unknown keyword '" + word + "'";
      return false;
    }

    return true;
  }

  const std::vector<Token> &tokens;
  size_t pos;
  int depth;
};

util::Bytes wrapExpression(const util::Bytes &expression) {
  util::Bytes blob;
  util::appendBE32(blob, MagicRequirement);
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

std::string getNameOfType(uint32_t type) {
  static const char *const Names[] = {"host", "guest", "designated",
                                      "library", "plugin"};
  return type >= 1 && type <= 5 ? Names[type - 1] : std::to_string(type);
}

//
// Decompiling
//

// A string as Apple's codesign writes it: without quotes if it consists
// of letters and digits (and dots, with 'dots'), does not start with a
// digit and is no word of the language; as hexadecimal "0x..." if it has
// characters that cannot be printed; in quotes otherwise.
std::string quote(const std::string &text, bool dots = false) {
  static const char *const Keywords[] = {
      "guest",       "host",      "designated", "library",   "plugin",
      "or",          "and",       "always",     "true",      "never",
      "false",       "identifier", "cdhash",    "platform",  "notarized",
      "legacy",      "anchor",    "apple",      "generic",   "certificate",
      "cert",        "trusted",   "info",       "entitlement", "exists",
      "absent",      "leaf",      "root",       "timestamp", ""};
  bool simple = text.empty() || !isdigit(static_cast<unsigned char>(text[0]));

  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (!isgraph(byte) && !isspace(byte))
      return "0x" + util::toHex(util::toBytes(text));

    simple = simple && (isalnum(byte) || (c == '.' && dots));
  }

  for (const char *keyword : Keywords)
    simple = simple && text != keyword;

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
    out += " absent";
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
  case OP_CERT_POLICY: {
    if (!reader.readWord(slot) || !reader.readData(data))
      return false;

    util::Bytes encoded = der::encode(der::TagOID, data);
    der::Reader oidReader(encoded);
    der::Element element;
    std::string oid;

    if (!oidReader.next(element) || !der::parseOID(element, oid))
      return false;

    out += "certificate " + slotName(static_cast<int32_t>(slot)) + "[" +
           (op == OP_CERT_GENERIC ? "field." : "policy.") + oid + "]";
    return decompileMatch(reader, out);
  }
  case OP_TRUSTED_CERT:
    if (!reader.readWord(slot))
      return false;

    out += static_cast<int32_t>(slot) == SlotRoot
               ? std::string("anchor trusted")
               : "certificate " + slotName(static_cast<int32_t>(slot)) +
                     " trusted";
    return true;
  case OP_TRUSTED_CERTS:
    out += "anchor trusted";
    return true;
  case OP_NAMED_ANCHOR:
  case OP_NAMED_CODE:
    if (!reader.readData(data))
      return false;

    out += op == OP_NAMED_ANCHOR ? "anchor " + util::toString(data)
                                 : "(" + util::toString(data) + ")";
    return true;
  case OP_PLATFORM:
    if (!reader.readWord(slot))
      return false;

    out += "platform = " + std::to_string(slot);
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
  if (blob.size() < 12 || util::readBE32(blob.data()) != MagicRequirement ||
      util::readBE32(blob.data() + 4) != blob.size() ||
      util::readBE32(blob.data() + 8) != KindExpression)
    return false;

  Reader reader(blob.data() + 12, blob.size() - 12);
  return decompileOp(reader, TOP, 0, text);
}

//
// Evaluation
//

bool matchValue(uint32_t match, const util::Bytes &expected, bool present,
                const std::string &actual) {
  const std::string value = util::toString(expected);

  switch (match) {
  case MATCH_EXISTS:
    return present;
  case MATCH_ABSENT:
    return !present;
  case MATCH_EQUAL:
    return present && actual == value;
  case MATCH_CONTAINS:
    return present && actual.find(value) != std::string::npos;
  case MATCH_BEGINS_WITH:
    return present && !actual.compare(0, value.size(), value);
  case MATCH_ENDS_WITH:
    return present && actual.size() >= value.size() &&
           !actual.compare(actual.size() - value.size(), value.size(), value);
  case MATCH_LESS_THAN:
    return present && actual < value;
  case MATCH_GREATER_THAN:
    return present && actual > value;
  case MATCH_LESS_EQUAL:
    return present && actual <= value;
  case MATCH_GREATER_EQUAL:
    return present && actual >= value;
  default:
    return false;
  }
}

const Certificate *getCertificate(const Context &context, int32_t slot) {
  const int32_t count = static_cast<int32_t>(context.certificates.size());
  const int32_t index = slot >= 0 ? slot : count + slot;
  return index >= 0 && index < count ? &context.certificates[index] : nullptr;
}

bool readMatch(Reader &reader, uint32_t &match, util::Bytes &value) {
  if (!reader.readWord(match))
    return false;

  return match == MATCH_EXISTS || match == MATCH_ABSENT ||
         reader.readData(value);
}

std::string getPlistText(const plist::Value &value) {
  if (value.type == plist::Value::BOOLEAN)
    return value.boolean ? "true" : "false";

  return value.string;
}

bool evaluateOp(Reader &reader, const Context &context, int depth,
                bool &result) {
  uint32_t word = 0;

  if (depth > MaxDepth || !reader.readWord(word))
    return false;

  const uint32_t op = word & ~OpFlagMask;
  util::Bytes data, value;
  uint32_t slot = 0, match = 0;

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
  case OP_APPLE_GENERIC_ANCHOR: {
    const Certificate *root = getCertificate(context, SlotRoot);
    result = root && util::toHex(crypto::hash(crypto::SHA1, root->der)) ==
                         AppleRootCASHA1;
    return true;
  }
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

    result = context.infoPlist &&
             (*context.infoPlist)[util::toString(data).c_str()].string ==
                 util::toString(value);
    return true;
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
    if (!reader.readData(data) || !readMatch(reader, match, value))
      return false;

    const plist::Value *dict =
        op == OP_INFO_KEY_FIELD ? context.infoPlist : context.entitlements;
    const plist::Value none;
    const plist::Value &entry =
        dict ? (*dict)[util::toString(data).c_str()] : none;
    result = matchValue(match, value, entry.type != plist::Value::NONE,
                        getPlistText(entry));
    return true;
  }
  case OP_CERT_FIELD: {
    if (!reader.readWord(slot) || !reader.readData(data) ||
        !readMatch(reader, match, value))
      return false;

    const Certificate *certificate =
        getCertificate(context, static_cast<int32_t>(slot));
    const std::string field = util::toString(data);
    std::string actual;
    bool present = false;

    if (certificate && !field.compare(0, 8, "subject.")) {
      const auto entry = certificate->subject.find(field.substr(8));
      present = entry != certificate->subject.end();

      if (present)
        actual = entry->second;
    }

    result = matchValue(match, value, present, actual);
    return true;
  }
  case OP_CERT_GENERIC:
  case OP_CERT_POLICY: {
    if (!reader.readWord(slot) || !reader.readData(data) ||
        !readMatch(reader, match, value))
      return false;

    const Certificate *certificate =
        getCertificate(context, static_cast<int32_t>(slot));
    const util::Bytes encoded = der::encode(der::TagOID, data);
    der::Reader oidReader(encoded);
    der::Element element;
    std::string oid;

    if (!oidReader.next(element) || !der::parseOID(element, oid))
      return false;

    const std::set<std::string> *set =
        certificate ? (op == OP_CERT_GENERIC ? &certificate->extensions
                                             : &certificate->policies)
                    : nullptr;
    const bool present = set && set->count(oid);
    result = match == MATCH_EXISTS ? present
                                   : match == MATCH_ABSENT && !present;
    return true;
  }
  case OP_TRUSTED_CERT:
    if (!reader.readWord(slot))
      return false;

    // Trust settings live in the keychains of macOS.
    result = false;
    return true;
  case OP_TRUSTED_CERTS:
  case OP_NOTARIZED:
  case OP_LEGACY_DEV_ID:
    result = false;
    return true;
  case OP_NAMED_ANCHOR:
  case OP_NAMED_CODE:
    if (!reader.readData(data))
      return false;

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
                       std::string &error) {
  std::vector<Token> tokens;

  if (!tokenize(text, tokens, error))
    return false;

  Parser parser(tokens);
  util::Bytes expression;

  if (!parser.parseExpression(expression, error))
    return false;

  if (!parser.atEnd()) {
    error = "unexpected '" + parser.peek().text + "'";
    return false;
  }

  requirement = wrapExpression(expression);
  return true;
}

bool compile(const std::string &text, util::Bytes &blob, std::string &error) {
  std::vector<Token> tokens;

  if (!tokenize(text, tokens, error))
    return false;

  if (!(tokens.size() > 1 && tokens[1].kind == SYMBOL &&
        tokens[1].text == "=>"))
    return compileExpression(text, blob, error);

  Parser parser(tokens);
  std::vector<std::pair<uint32_t, util::Bytes>> entries;

  while (!parser.atEnd()) {
    uint32_t type = 0;

    if (parser.peek().kind != WORD ||
        !getTypeOfName(parser.peek().text, type)) {
      error = "unknown requirement type '" + parser.peek().text + "'";
      return false;
    }

    parser.skip();

    if (!parser.isSymbol("=>")) {
      error = "expected '=>'";
      return false;
    }

    parser.skip();
    util::Bytes expression;

    if (!parser.parseExpression(expression, error))
      return false;

    entries.push_back(std::make_pair(type, wrapExpression(expression)));
  }

  blob = makeSet(entries);
  return true;
}

util::Bytes makeSet(
    const std::vector<std::pair<uint32_t, util::Bytes>> &requirements) {
  util::Bytes blob;
  const size_t header = 12 + 8 * requirements.size();
  size_t offset = header;
  util::appendBE32(blob, MagicRequirements);
  util::appendBE32(blob, 0);
  util::appendBE32(blob, static_cast<uint32_t>(requirements.size()));

  for (const auto &entry : requirements) {
    util::appendBE32(blob, entry.first);
    util::appendBE32(blob, static_cast<uint32_t>(offset));
    offset += entry.second.size();
  }

  for (const auto &entry : requirements)
    util::append(blob, entry.second);

  util::writeBE32(blob.data() + 4, static_cast<uint32_t>(blob.size()));
  return blob;
}

bool parseSet(const util::Bytes &blob,
              std::vector<std::pair<uint32_t, util::Bytes>> &requirements,
              std::string &error) {
  error = "invalid requirement set";

  if (blob.size() < 12 || util::readBE32(blob.data()) != MagicRequirements ||
      util::readBE32(blob.data() + 4) != blob.size())
    return false;

  const uint32_t count = util::readBE32(blob.data() + 8);

  if (count > (blob.size() - 12) / 8)
    return false;

  std::vector<std::pair<uint32_t, util::Bytes>> result;

  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t type = util::readBE32(blob.data() + 12 + 8 * i);
    const uint32_t offset = util::readBE32(blob.data() + 16 + 8 * i);

    if (offset > blob.size() - 8)
      return false;

    const uint32_t length = util::readBE32(blob.data() + offset + 4);

    if (length < 12 || length > blob.size() - offset)
      return false;

    result.push_back(std::make_pair(
        type, util::Bytes(blob.begin() + offset,
                          blob.begin() + offset + length)));
  }

  requirements = result;
  error.clear();
  return true;
}

bool decompile(const util::Bytes &blob, std::string &text,
               std::string &error) {
  if (blob.size() >= 4 && util::readBE32(blob.data()) == MagicRequirement) {
    text.clear();

    if (!decompileRequirement(blob, text)) {
      error = "invalid requirement";
      return false;
    }

    return true;
  }

  std::vector<std::pair<uint32_t, util::Bytes>> entries;

  if (!parseSet(blob, entries, error))
    return false;

  std::string result;

  for (const auto &entry : entries) {
    std::string expression;

    if (!decompileRequirement(entry.second, expression)) {
      error = "invalid requirement";
      return false;
    }

    result += getNameOfType(entry.first) + " => " + expression + "\n";
  }

  text = result;
  return true;
}

bool evaluate(const util::Bytes &requirement, const Context &context,
              bool &satisfied, std::string &error) {
  if (requirement.size() < 12 ||
      util::readBE32(requirement.data()) != MagicRequirement ||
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

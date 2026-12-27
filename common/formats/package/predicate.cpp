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

#include "common/formats/package/predicate.h"

#include <vector>

#include "common/base/util/text.h"

namespace package {

namespace {

const size_t MaxLength = 4096;
const int MaxDepth = 32;

enum TokenKind { TOKEN_END, TOKEN_WORD, TOKEN_NUMBER, TOKEN_STRING,
                 TOKEN_SYMBOL };

struct Token {
  TokenKind kind;
  std::string text; // a string with its quotes, as it is written
};

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isWordStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isWord(char c) { return isWordStart(c) || isDigit(c) || c == '.'; }

// Digits with an optional fraction: without leading zeros and trailing zeros
// of the fraction.
std::string formatNumber(const std::string &number) {
  const bool negative = number[0] == '-';
  std::string digits = number.substr(negative ? 1 : 0);
  const size_t point = digits.find('.');
  std::string fraction;

  if (point != std::string::npos) {
    fraction = digits.substr(point + 1);
    digits.resize(point);
    fraction.resize(fraction.find_last_not_of('0') + 1);
  }

  const size_t first = digits.find_first_not_of('0');
  digits = first == std::string::npos ? "0" : digits.substr(first);
  return (negative ? "-" : "") + digits +
         (fraction.empty() ? "" : "." + fraction);
}

class Parser {
public:
  explicit Parser(const std::string &text) : text(text), at(0) {}

  bool parse(std::string &formatted) {
    Node node;

    if (text.size() > MaxLength || !next() || !parseOr(node, 0) ||
        token.kind != TOKEN_END)
      return false;

    formatted = node.text;
    return true;
  }

private:
  enum NodeKind { COMPARISON, AND, OR, NOT };

  struct Node {
    NodeKind kind;
    std::string text;
    std::string negated; // of NOT: the text of what it negates
    NodeKind negatedKind; // of NOT: its kind
  };

  bool next() {
    while (at < text.size() && (text[at] == ' ' || text[at] == '\t' ||
                                text[at] == '\n' || text[at] == '\r'))
      ++at;

    token.text.clear();

    if (at == text.size()) {
      token.kind = TOKEN_END;
      return true;
    }

    const char c = text[at];

    if (isWordStart(c)) {
      token.kind = TOKEN_WORD;

      while (at < text.size() && isWord(text[at]))
        token.text += text[at++];
    } else if (isDigit(c) || (c == '-' && at + 1 < text.size() &&
                              isDigit(text[at + 1]))) {
      token.kind = TOKEN_NUMBER;
      token.text += text[at++];

      while (at < text.size() && isDigit(text[at]))
        token.text += text[at++];

      if (at + 1 < text.size() && text[at] == '.' && isDigit(text[at + 1])) {
        do
          token.text += text[at++];
        while (at < text.size() && isDigit(text[at]));
      }

      if (at < text.size() && isWord(text[at]))
        return false;
    } else if (c == '"' || c == '\'') {
      return readString(c);
    } else {
      token.kind = TOKEN_SYMBOL;
      static const char *const Symbols[] = {"==", "!=", "<>", "<=", "=<",
                                            ">=", "=>", "&&", "||", "=",
                                            "<",  ">",  "!",  "(",  ")",
                                            "{",  "}",  ",",  "[",  "]"};

      for (const char *symbol : Symbols) {
        const std::string candidate = symbol;

        if (text.compare(at, candidate.size(), candidate) == 0) {
          token.text = candidate;
          at += candidate.size();
          return true;
        }
      }

      return false;
    }

    return true;
  }

  // NSPredicate writes strings in double quotes. Escapes are kept; a single
  // quoted string that would need new ones is refused.
  bool readString(char quote) {
    token.kind = TOKEN_STRING;
    token.text = "\"";

    for (++at; at < text.size(); ++at) {
      const char c = text[at];

      if (c == quote) {
        ++at;
        token.text += '"';
        return true;
      }

      if (static_cast<unsigned char>(c) < 0x20 ||
          (quote == '\'' && (c == '"' || c == '\\')))
        return false;

      token.text += c;

      if (c == '\\') {
        if (++at == text.size() || (text[at] != '"' && text[at] != '\\'))
          return false;

        token.text += text[at];
      }
    }

    return false;
  }

  bool isSymbol(const char *symbol) const {
    return token.kind == TOKEN_SYMBOL && token.text == symbol;
  }

  bool isKeyword(const char *keyword) const {
    return token.kind == TOKEN_WORD &&
           util::asciiLower(token.text) == keyword;
  }

  bool parseOr(Node &node, int depth) {
    return parseChain(node, depth, OR, "or", "||", " OR ", &Parser::parseAnd);
  }

  bool parseAnd(Node &node, int depth) {
    return parseChain(node, depth, AND, "and", "&&", " AND ",
                      &Parser::parseUnary);
  }

  // Operands joined with one operator. A compound operand of the same kind
  // is merged, one of another kind is put in parentheses.
  bool parseChain(Node &node, int depth, NodeKind kind, const char *word,
                  const char *symbol, const char *separator,
                  bool (Parser::*operand)(Node &, int)) {
    std::vector<Node> operands(1);

    if (!(this->*operand)(operands.back(), depth))
      return false;

    while (isKeyword(word) || isSymbol(symbol)) {
      operands.emplace_back();

      if (!next() || !(this->*operand)(operands.back(), depth))
        return false;
    }

    if (operands.size() == 1) {
      node = operands.front();
      return true;
    }

    node.kind = kind;
    node.text.clear();

    for (const Node &part : operands) {
      if (!node.text.empty())
        node.text += separator;

      const bool other = (part.kind == AND || part.kind == OR) &&
                         part.kind != kind;
      node.text += other ? "(" + part.text + ")" : part.text;
    }

    return true;
  }

  bool parseUnary(Node &node, int depth) {
    if (depth >= MaxDepth)
      return false;

    if (isKeyword("not") || isSymbol("!")) {
      Node operand;

      if (!next() || !parseUnary(operand, depth + 1))
        return false;

      // Two negations cancel each other.
      if (operand.kind == NOT) {
        node.kind = operand.negatedKind;
        node.text = operand.negated;
        return true;
      }

      node.kind = NOT;
      node.negated = operand.text;
      node.negatedKind = operand.kind;
      const bool compound = operand.kind == AND || operand.kind == OR;
      node.text = compound ? "NOT (" + operand.text + ")"
                                       : "NOT " + operand.text;
      return true;
    }

    if (isSymbol("("))
      return next() && parseOr(node, depth + 1) && isSymbol(")") && next();

    node.kind = COMPARISON;
    std::string left, operation, right;

    if (!parseValue(left) || !parseOperator(operation) || !parseValue(right))
      return false;

    node.text = left + " " + operation + " " + right;
    return true;
  }

  bool parseValue(std::string &value) {
    if (isSymbol("{")) {
      value = "{";

      do {
        std::string element;

        if (!next() || !parseScalar(element))
          return false;

        value += (value.size() > 1 ? ", " : "") + element;
      } while (isSymbol(","));

      value += "}";
      return isSymbol("}") && next();
    }

    return parseScalar(value);
  }

  bool parseScalar(std::string &value) {
    if (token.kind == TOKEN_NUMBER)
      value = formatNumber(token.text);
    else if (token.kind == TOKEN_STRING)
      value = token.text;
    else if (isKeyword("true") || isKeyword("yes"))
      value = "1";
    else if (isKeyword("false") || isKeyword("no"))
      value = "0";
    else if (token.kind == TOKEN_WORD && !isKeyword("and") &&
             !isKeyword("or") && !isKeyword("not"))
      value = token.text;
    else
      return false;

    return next();
  }

  bool parseOperator(std::string &operation) {
    static const char *const Symbols[][2] = {
        {"==", "=="}, {"=", "=="},  {"!=", "!="}, {"<>", "!="}, {"<=", "<="},
        {"=<", "<="}, {">=", ">="}, {"=>", ">="}, {"<", "<"},   {">", ">"}};

    for (const auto &symbol : Symbols) {
      if (isSymbol(symbol[0])) {
        operation = symbol[1];
        return next();
      }
    }

    static const char *const Words[][2] = {
        {"beginswith", "BEGINSWITH"}, {"endswith", "ENDSWITH"},
        {"contains", "CONTAINS"},     {"like", "LIKE"},
        {"matches", "MATCHES"},       {"in", "IN"},
        {"between", "BETWEEN"}};

    for (const auto &word : Words) {
      if (isKeyword(word[0])) {
        operation = word[1];
        return next() && parseModifiers(operation);
      }
    }

    return false;
  }

  // "[c]", "[d]" or "[cd]" behind a string operator.
  bool parseModifiers(std::string &operation) {
    if (!isSymbol("["))
      return true;

    if (!next() || (!isKeyword("c") && !isKeyword("d") && !isKeyword("cd")))
      return false;

    operation += "[" + util::asciiLower(token.text) + "]";
    return next() && isSymbol("]") && next();
  }

  const std::string &text;
  size_t at;
  Token token;
};

} // unnamed namespace

bool formatPredicate(const std::string &text, std::string &formatted) {
  return Parser(text).parse(formatted);
}

} // namespace package

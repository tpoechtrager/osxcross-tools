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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/symbol-names.h"

#include <cstdint>
#include <vector>

#include "common/base/util/text.h"

namespace compile {
namespace {

enum CharClass {
  SEPARATOR,
  UPPER, // also title case
  LOWER,
  LETTER, // without case
  DIGIT,
  MARK // a combining mark, part of the character before it
};

struct Range {
  uint32_t first, last;
  CharClass type;
};

// What is not listed is a letter without case. Punctuation, symbols and
// private use separate words, as for actool; a symbol with one of them would
// not compile.
const Range Ranges[] = {
    {0x0000, 0x002F, SEPARATOR},   {0x0030, 0x0039, DIGIT},
    {0x003A, 0x0040, SEPARATOR},   {0x0041, 0x005A, UPPER},
    {0x005B, 0x0060, SEPARATOR},   {0x0061, 0x007A, LOWER},
    {0x007B, 0x00A9, SEPARATOR},   {0x00AA, 0x00AA, LETTER},
    {0x00AB, 0x00B1, SEPARATOR},   {0x00B2, 0x00B3, DIGIT},
    {0x00B4, 0x00B4, SEPARATOR},   {0x00B5, 0x00B5, LOWER},
    {0x00B6, 0x00B8, SEPARATOR},   {0x00B9, 0x00B9, DIGIT},
    {0x00BA, 0x00BA, LETTER},      {0x00BB, 0x00BB, SEPARATOR},
    {0x00BC, 0x00BE, DIGIT},       {0x00BF, 0x00BF, SEPARATOR},
    {0x00C0, 0x00D6, UPPER},       {0x00D7, 0x00D7, SEPARATOR},
    {0x00D8, 0x00DE, UPPER},       {0x00DF, 0x00F6, LOWER},
    {0x00F7, 0x00F7, SEPARATOR},   {0x00F8, 0x00FF, LOWER},
    {0x02C2, 0x02C5, SEPARATOR},   {0x02D2, 0x02DF, SEPARATOR},
    {0x02E5, 0x02EB, SEPARATOR},   {0x02ED, 0x02ED, SEPARATOR},
    {0x02EF, 0x02FF, SEPARATOR},   {0x0300, 0x036F, MARK},
    {0x037E, 0x037E, SEPARATOR},   {0x0387, 0x0387, SEPARATOR},
    {0x055A, 0x055F, SEPARATOR},   {0x0589, 0x058A, SEPARATOR},
    {0x05BE, 0x05BE, SEPARATOR},   {0x05C0, 0x05C0, SEPARATOR},
    {0x05C3, 0x05C3, SEPARATOR},   {0x05C6, 0x05C6, SEPARATOR},
    {0x05F3, 0x05F4, SEPARATOR},   {0x0609, 0x060D, SEPARATOR},
    {0x061B, 0x061F, SEPARATOR},   {0x0660, 0x0669, DIGIT},
    {0x066A, 0x066D, SEPARATOR},   {0x06D4, 0x06D4, SEPARATOR},
    {0x0964, 0x0965, SEPARATOR},   {0x0970, 0x0970, SEPARATOR},
    {0x0E4F, 0x0E4F, SEPARATOR},   {0x10FB, 0x10FB, SEPARATOR},
    {0x1360, 0x1368, SEPARATOR},   {0x1400, 0x1400, SEPARATOR},
    {0x166D, 0x166E, SEPARATOR},   {0x1680, 0x1680, SEPARATOR},
    {0x169B, 0x169C, SEPARATOR},   {0x16EB, 0x16ED, SEPARATOR},
    {0x180E, 0x180E, SEPARATOR},   {0x1AB0, 0x1AFF, MARK},
    {0x1DC0, 0x1DFF, MARK},        {0x2000, 0x206F, SEPARATOR},
    {0x20A0, 0x20CF, SEPARATOR},   {0x20D0, 0x20FF, MARK},
    {0x2100, 0x2125, SEPARATOR},   {0x2126, 0x2126, UPPER},
    {0x2127, 0x2129, SEPARATOR},   {0x212A, 0x212B, UPPER},
    {0x212C, 0x214F, SEPARATOR},   {0x2150, 0x218F, DIGIT},
    {0x2190, 0x245F, SEPARATOR},   {0x2460, 0x24FF, DIGIT},
    {0x2500, 0x2BFF, SEPARATOR},   {0x2E00, 0x2E7F, SEPARATOR},
    {0x3000, 0x3004, SEPARATOR},   {0x3008, 0x3020, SEPARATOR},
    {0x3030, 0x3030, SEPARATOR},   {0x303D, 0x303F, SEPARATOR},
    {0x3099, 0x309A, MARK},        {0xE000, 0xF8FF, SEPARATOR},
    {0xFDD0, 0xFDEF, SEPARATOR},   {0xFE00, 0xFE0F, MARK},
    {0xFE10, 0xFE19, SEPARATOR},   {0xFE20, 0xFE2F, MARK},
    {0xFE30, 0xFE6F, SEPARATOR},   {0xFEFF, 0xFEFF, SEPARATOR},
    {0xFF01, 0xFF0F, SEPARATOR},   {0xFF10, 0xFF19, DIGIT},
    {0xFF1A, 0xFF20, SEPARATOR},   {0xFF21, 0xFF3A, UPPER},
    {0xFF3B, 0xFF40, SEPARATOR},   {0xFF41, 0xFF5A, LOWER},
    {0xFFF0, 0xFFFF, SEPARATOR},   {0x10100, 0x1013F, SEPARATOR},
    {0x1D000, 0x1D164, SEPARATOR}, {0x1F000, 0x1FAFF, SEPARATOR},
    {0x1FB00, 0x1FBFF, SEPARATOR}, {0xE0000, 0xE007F, SEPARATOR},
    {0xE0100, 0xE01EF, MARK},      {0xF0000, 0x10FFFF, SEPARATOR}};

CharClass getClass(uint32_t c) {
  for (const Range &range : Ranges)
    if (c >= range.first && c <= range.last)
      return range.type;

  // Latin Extended-A and -B, Latin Additional and the Cyrillic supplement
  // have the upper and the lower form side by side.
  if (c >= 0x0100 && c <= 0x017F) {
    if (c == 0x0138 || c == 0x0149 || c == 0x017F)
      return LOWER;
    if (c == 0x0178)
      return UPPER;
    const bool oddIsUpper =
        (c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E);
    return (c % 2 != 0) == oddIsUpper ? UPPER : LOWER;
  }
  if (c >= 0x01C4 && c <= 0x01CC)
    return (c - 0x01C4) % 3 == 2 ? LOWER : UPPER;
  if (c >= 0x01CD && c <= 0x01DC)
    return c % 2 != 0 ? UPPER : LOWER;
  if ((c >= 0x01DE && c <= 0x01EF) || (c >= 0x01F8 && c <= 0x021F) ||
      (c >= 0x0460 && c <= 0x0481) || (c >= 0x048A && c <= 0x04BF) ||
      (c >= 0x04D0 && c <= 0x052F) || (c >= 0x1E00 && c <= 0x1E95) ||
      (c >= 0x1EA0 && c <= 0x1EFF))
    return c % 2 == 0 ? UPPER : LOWER;
  if ((c >= 0x0250 && c <= 0x02AF) || (c >= 0x1E96 && c <= 0x1E9D) ||
      (c >= 0xFB00 && c <= 0xFB06))
    return LOWER;
  if (c == 0x1E9E || (c >= 0x0391 && c <= 0x03AB) ||
      (c >= 0x0400 && c <= 0x042F))
    return UPPER;
  if ((c >= 0x03AC && c <= 0x03CE) || (c >= 0x0430 && c <= 0x045F))
    return LOWER;
  return LETTER;
}

uint32_t toLower(uint32_t c) {
  const CharClass type = getClass(c);
  if (c >= 0x2160 && c <= 0x216F) // Roman numbers
    return c + 16;
  if (c >= 0x24B6 && c <= 0x24CF) // circled letters
    return c + 26;
  if (type != UPPER)
    return c;
  if (c <= 0x00DE || (c >= 0x0391 && c <= 0x03AB) ||
      (c >= 0x0410 && c <= 0x042F) || (c >= 0xFF21 && c <= 0xFF3A))
    return c + 32;
  if (c >= 0x0400 && c <= 0x040F)
    return c + 80;
  if (c == 0x0130)
    return 'i'; // and a dot above, which the caller adds
  if (c == 0x0178)
    return 0x00FF;
  if (c == 0x01C4 || c == 0x01C7 || c == 0x01CA)
    return c + 2;
  if (c == 0x1E9E)
    return 0x00DF;
  if (c == 0x2126)
    return 0x03C9;
  if (c == 0x212A)
    return 'k';
  if (c == 0x212B)
    return 0x00E5;
  return c + 1;
}

// The upper form of the first character of a word; "ss" has two.
std::vector<uint32_t> toUpper(uint32_t c) {
  switch (c) {
  case 0x00DF:
    return {'S', 'S'};
  case 0xFB00:
    return {'F', 'F'};
  case 0xFB01:
    return {'F', 'I'};
  case 0xFB02:
    return {'F', 'L'};
  case 0x0131:
    return {'I'};
  case 0x017F:
    return {'S'};
  case 0x00FF:
    return {0x0178};
  case 0x00B5:
    return {0x039C};
  case 0x03C2:
    return {0x03A3};
  }

  if (getClass(c) != LOWER)
    return {c};
  if (c <= 0x00FE || (c >= 0x03B1 && c <= 0x03CB) ||
      (c >= 0x0430 && c <= 0x044F) || (c >= 0xFF41 && c <= 0xFF5A))
    return {c - 32};
  if (c >= 0x0450 && c <= 0x045F)
    return {c - 80};
  // Those with the two forms side by side.
  if (toLower(c - 1) == c)
    return {c - 1};
  return {c};
}

// The code points of UTF-8 text; a byte that is none is a separator.
std::vector<uint32_t> decode(const std::string &text) {
  std::vector<uint32_t> result;
  for (size_t i = 0; i < text.size();) {
    const uint8_t first = text[i];
    const int length = first < 0x80             ? 1
                       : (first & 0xE0) == 0xC0 ? 2
                       : (first & 0xF0) == 0xE0 ? 3
                       : (first & 0xF8) == 0xF0 ? 4
                                                : 0;
    uint32_t c = length <= 1 ? first : first & (0x7F >> length);
    int used = 1;
    while (used < length && i + used < text.size() &&
           (uint8_t(text[i + used]) & 0xC0) == 0x80)
      c = c << 6 | (uint8_t(text[i + used++]) & 0x3F);
    result.push_back(length && used == length ? c : ' ');
    i += used;
  }
  return result;
}

void encode(uint32_t c, std::string &text) {
  if (c < 0x80) {
    text += char(c);
    return;
  }
  const int length = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
  text += char((0xF00 >> length) | c >> (6 * (length - 1)));
  for (int i = length - 2; i >= 0; --i)
    text += char(0x80 | ((c >> (6 * i)) & 0x3F));
}

std::string encode(const std::vector<uint32_t> &word) {
  std::string text;
  for (uint32_t c : word)
    encode(c, text);
  return text;
}

typedef std::vector<uint32_t> Word;

// Words end at separators, between a lower and an upper letter, before the
// last of several upper letters that a lower one follows, and between letters
// and digits.
std::vector<Word> splitWords(const std::string &name) {
  const Word text = decode(name);
  std::vector<Word> words;
  Word word;
  CharClass previous = SEPARATOR;

  for (size_t i = 0; i < text.size(); ++i) {
    const CharClass type = getClass(text[i]);
    if (type == MARK) {
      if (!word.empty())
        word.push_back(text[i]);
      continue;
    }

    size_t next = i + 1;
    while (next < text.size() && getClass(text[next]) == MARK)
      ++next;

    const bool letter = type == UPPER || type == LOWER || type == LETTER;
    const bool afterLetter =
        previous == UPPER || previous == LOWER || previous == LETTER;
    const bool boundary =
        type == SEPARATOR || (previous == LOWER && type == UPPER) ||
        (previous == UPPER && type == UPPER && next < text.size() &&
         getClass(text[next]) == LOWER) ||
        (afterLetter && type == DIGIT) || (previous == DIGIT && letter);

    if (boundary && !word.empty()) {
      words.push_back(std::move(word));
      word.clear();
    }
    if (type != SEPARATOR)
      word.push_back(text[i]);
    previous = type;
  }

  if (!word.empty())
    words.push_back(std::move(word));
  return words;
}

// Whether every letter is an upper one.
bool isAllUpper(const std::vector<Word> &words) {
  for (const Word &word : words)
    for (uint32_t c : word) {
      const CharClass type = getClass(c);
      if (type == LOWER || type == LETTER || (type != UPPER && toLower(c) != c))
        return false;
    }
  return true;
}

std::string join(const std::vector<Word> &words, const char *separator) {
  std::string result;
  for (const Word &word : words) {
    if (!result.empty())
      result += separator;
    result += encode(word);
  }
  return result;
}

std::string lower(const Word &word) {
  std::string result;
  for (uint32_t c : word) {
    encode(toLower(c), result);
    if (c == 0x0130)
      encode(0x0307, result);
  }
  return result;
}

std::string capitalize(const Word &word) {
  Word result = toUpper(word.front());
  result.insert(result.end(), word.begin() + 1, word.end());
  return encode(result);
}

std::string makeSwiftSymbol(const std::string &name, bool isNamespace) {
  std::vector<Word> words = splitWords(name);

  // The suffix says what the accessor says already.
  while (words.size() > 1) {
    const std::string last = util::asciiLower(encode(words.back()));
    if (last != "color" && last != "image")
      break;
    words.pop_back();
  }

  std::string result;
  if (isAllUpper(words))
    result = join(words, "_");
  else
    for (size_t i = 0; i < words.size(); ++i)
      result += i == 0 && !isNamespace ? lower(words[i]) : capitalize(words[i]);

  if (!result.empty() && result[0] >= '0' && result[0] <= '9')
    result.insert(0, "_");
  return result;
}

// In backticks if the name is a keyword. "Protocol" and "Type" are those of
// the metatypes.
std::string escapeKeyword(const std::string &symbol) {
  static const char *const Keywords[] = {
      "Any",       "Protocol",    "Self",
      "Type",      "as",          "associatedtype",
      "break",     "case",        "catch",
      "class",     "continue",    "default",
      "defer",     "deinit",      "do",
      "else",      "enum",        "extension",
      "false",     "fallthrough", "fileprivate",
      "for",       "func",        "guard",
      "if",        "import",      "in",
      "init",      "inout",       "internal",
      "is",        "let",         "nil",
      "operator",  "private",     "precedencegroup",
      "protocol",  "public",      "repeat",
      "rethrows",  "return",      "self",
      "static",    "struct",      "subscript",
      "super",     "switch",      "throw",
      "throws",    "true",        "try",
      "typealias", "var",         "where",
      "while"};
  for (const char *keyword : Keywords)
    if (symbol == keyword)
      return "`" + symbol + "`";
  return symbol;
}

} // unnamed namespace

std::string getSwiftAssetSymbol(const std::string &name) {
  return escapeKeyword(makeSwiftSymbol(name, false));
}

std::string getSwiftNamespaceSymbol(const std::string &name) {
  return escapeKeyword(makeSwiftSymbol(name, true));
}

std::string getObjcSymbol(const std::string &name) {
  const std::vector<Word> words = splitWords(name);

  std::string capitalized;
  if (isAllUpper(words)) {
    capitalized = (words.size() > 1 ? "_" : "") + join(words, "_");
    // Upper letters of any script stay.
    for (uint32_t c : decode(capitalized))
      if (getClass(c) == UPPER)
        return capitalized;
  } else {
    for (const Word &word : words)
      capitalized += capitalize(word);
  }

  // Only ASCII is left; a letter with a mark is not ASCII.
  const Word text = decode(capitalized);
  std::string result;
  for (size_t i = 0; i < text.size(); ++i)
    if (text[i] < 0x80 &&
        (i + 1 == text.size() || getClass(text[i + 1]) != MARK))
      result += char(text[i]);
  return result;
}

} // namespace compile

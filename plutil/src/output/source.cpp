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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#include "output/source.h"

#include <stdio.h>
#include <stdlib.h>

#include <cmath>

#include "common/base/util/file.h"
#include "output/order.h"

namespace output {

namespace {

enum Language { SWIFT, OBJC };

// The characters that are left out of a variable name: symbols and controls.
bool isLeftOut(uint32_t code) {
  if (code < 0x80) {
    const char c = static_cast<char>(code);
    return code < 0x20 || code == 0x7f || c == '$' || c == '+' || c == '<' ||
           c == '=' || c == '>' || c == '^' || c == '`' || c == '|' ||
           c == '~';
  }

  static const uint32_t Ranges[][2] = {
      {0x80, 0x9f},     {0xa2, 0xa6},     {0xa8, 0xa9},     {0xac, 0xac},
      {0xae, 0xb1},     {0xb4, 0xb4},     {0xb8, 0xb8},     {0xd7, 0xd7},
      {0xf7, 0xf7},     {0x20a0, 0x20cf}, {0x2190, 0x2307}, {0x2400, 0x2767},
      {0x2794, 0x27bf}, {0x2800, 0x28ff}, {0x2b00, 0x2bff}, {0x1f000, 0x1faff}};

  for (const auto &range : Ranges) {
    if (code >= range[0] && code <= range[1])
      return true;
  }

  return false;
}

// The file name without its last extension; space and "-" become "_".
std::string getVariableName(const std::string &input) {
  std::string name = util::getBaseName(input);
  const size_t dot = name.find_last_of('.');

  if (dot != std::string::npos && dot)
    name.erase(dot);

  std::string out;

  for (size_t pos = 0; pos < name.size();) {
    const size_t start = pos;
    const uint32_t code = decodeUTF8(name, pos);

    if (code == ' ' || code == '-')
      out += '_';
    else if (!isLeftOut(code))
      out += name.substr(start, pos - start);
  }

  return out;
}

// swiftc rejects these in a string literal. It accepts the C1 controls.
bool isASCIIControl(char c) {
  return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
}

std::string escapeSwift(char c) {
  char escape[8];
  snprintf(escape, sizeof(escape), "\\u{%x}",
           static_cast<unsigned>(static_cast<unsigned char>(c)));
  return escape;
}

std::string quote(const std::string &text, Language language) {
  std::string out = "\"";

  for (const char c : text) {
    if (c == '\\' || c == '"')
      (out += '\\') += c;
    else if (c == '\n')
      out += "\\n";
    else if (c == '\r')
      out += "\\r";
    else if (!c)
      out += language == SWIFT ? "\\0" : "\\000";
    else if (language == SWIFT && c == '\t')
      out += "\\t";
    else if (language == SWIFT && isASCIIControl(c))
      out += escapeSwift(c);
    else
      out += c;
  }

  return out + "\"";
}

std::string format(const char *pattern, int precision, double number) {
  std::string out(400, '\0');
  const int size =
      snprintf(&out[0], out.size(), pattern, precision, number);
  out.resize(static_cast<size_t>(size));
  return out;
}

// The shortest decimal that is read back as 'number'.
std::string formatExact(double number) {
  std::string out;

  for (int precision = 15; precision <= 17; ++precision) {
    out = format("%.*g", precision, number);

    if (strtod(out.c_str(), nullptr) == number)
      break;
  }

  return out;
}

// As printf("%f"), which Apple's tool uses, unless that changes the number.
std::string formatReal(const std::string &text) {
  const double real = strtod(text.c_str(), nullptr);

  if (std::isnan(real))
    return "nan";

  if (std::isinf(real))
    return real < 0 ? "-inf" : "inf";

  const std::string fixed = format("%.*f", 6, real);
  return strtod(fixed.c_str(), nullptr) == real ? fixed : formatExact(real);
}

// Seconds as Swift prints a Double.
std::string formatSeconds(double seconds) {
  std::string out = formatExact(seconds);

  if (out.find_first_of(".e") == std::string::npos)
    out += ".0";

  return out;
}

std::string formatData(const std::string &bytes) {
  std::string out = "Data(bytes: [";

  for (const char c : bytes) {
    char hex[8];
    snprintf(hex, sizeof(hex), "0x%02X,",
             static_cast<unsigned>(static_cast<unsigned char>(c)));
    out += hex;
  }

  return out + "])";
}

bool writeLiteral(const plist::Value &value, Language language, size_t level,
                  std::string &out, std::string &error) {
  const std::string at = language == OBJC ? "@" : "";
  const bool dict = value.isDict();

  switch (value.type) {
  case plist::Value::STRING:
    out += at + quote(value.string, language);
    return true;
  case plist::Value::INTEGER:
    out += at + value.string;
    return true;
  case plist::Value::REAL:
    out += at + formatReal(value.string);
    return true;
  case plist::Value::BOOLEAN:
    if (language == OBJC)
      out += value.boolean ? "@YES" : "@NO";
    else
      out += value.boolean ? "true" : "false";

    return true;
  case plist::Value::DATE:
    if (language == OBJC)
      break;

    out += "Date(timeIntervalSinceReferenceDate: " +
           formatSeconds(plist::getDateSeconds(value)) + ")";
    return true;
  case plist::Value::DATA:
    if (language == OBJC)
      break;

    out += formatData(value.string);
    return true;
  case plist::Value::ARRAY:
  case plist::Value::DICT: {
    out += at + (dict && language == OBJC ? "{" : "[") + "\n";
    std::vector<size_t> order;

    if (dict)
      order = sortKeys(value);

    for (size_t i = 0; i < value.size(); ++i) {
      const size_t member = dict ? order[i] : i;
      out.append(4 * (level + 1), ' ');

      if (dict)
        out += at + quote(value.keys[member], language) + " : ";

      if (!writeLiteral(value.values[member], language, level + 1, out,
                        error))
        return false;

      out += ",\n";
    }

    out.append(4 * level, ' ');
    out += dict && language == OBJC ? "}" : "]";
    return true;
  }
  default:
    break;
  }

  if (language == OBJC)
    error = "Input contains an object that cannot be represented in Obj-C "
            "literal syntax";
  else
    error = std::string("Swift literal syntax does not support classes of "
                        "type ") +
            (value.type == plist::Value::UID ? "__NSCFType" : "NSNull");

  return false;
}

std::string getComment(const std::string &input) {
  return "/// Generated from " + util::getBaseName(input) + "\n";
}

} // unnamed namespace

bool writeSwift(const plist::Value &value, const std::string &input,
                Source &source, std::string &error) {
  std::string literal;

  if (!writeLiteral(value, SWIFT, 0, literal, error))
    return false;

  // Swift needs the type of a collection whose members differ.
  std::string type;

  for (const plist::Value &member : value.values) {
    if (member.type != value.values.front().type)
      type = value.isDict() ? " : [String : Any]" : " : [Any]";
  }

  source.code = getComment(input) + "let " + getVariableName(input) + type +
                " = " + literal + "\n";
  return true;
}

bool writeObjC(const plist::Value &value, const std::string &input,
               Source &source, std::string &error) {
  std::string literal;

  if (!writeLiteral(value, OBJC, 0, literal, error))
    return false;

  const char *const type = value.isDict()     ? "NSDictionary"
                           : value.isArray()  ? "NSArray"
                           : value.isString() ? "NSString"
                                              : "NSNumber";
  const std::string start = getComment(input) +
                            "__attribute__((visibility(\"hidden\")))\n";
  const std::string name =
      std::string(type) + " * const " + getVariableName(input);
  source.code = start + name + " = " + literal + ";\n";
  source.header = "#import <Foundation/Foundation.h>\n\n" + start +
                  "extern " + name + ";\n";
  return true;
}

} // namespace output

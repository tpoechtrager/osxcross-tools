/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// NSNumberFormatter. The values and the patterns follow from measurements at
// macOS 10.13 to 26.0: 2592 combinations of the attributes that the checks
// below allow, and about 400 single values.

#include "appkit/formatters.h"

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace appkit {

namespace {

// maximumIntegerDigits without the attribute.
const int64_t NoDigitLimit = 309;

// From this macOS on, a localized formatter of the decimal style that the cell
// has no title for gets the separators of the Mac's region.
const target::Version RegionSeparators(15, 0);

// The element <real>, <integer> or <nil> with this key.
const document::Node *findNumber(const document::Node &formatter,
                                 const char *key) {
  const document::Node *node = document::findChild(formatter, "real", key);
  return node ? node : document::findChild(formatter, "integer", key);
}

// The NSNumber that <real> or <integer> says, null without one.
resources::Object *readNumber(document::Reader &reader, const char *key,
                              nib::Builder &builder) {
  document::Problems &problems = builder.getPass().problems;
  resources::Graph &graph = builder.getGraph();
  // Without a value it would be a limit of zero that the title is not
  // checked against.
  const document::Node *limit = findNumber(reader.getNode(), key);
  if (limit && !document::findValue(*limit, "value"))
    reader.refuseElement("with a limit without a value is not supported");
  if (const document::Node *node = reader.child("integer", key)) {
    document::Reader number(*node, problems);
    return graph.integer(number.integer("value", 0));
  }
  if (const document::Node *node = reader.child("real", key)) {
    document::Reader number(*node, problems);
    return graph.real(number.number("value", 0));
  }
  return nullptr;
}

// Whether the formatter has <nil key="...">.
bool isNil(document::Reader &reader, const char *key, nib::Builder &builder) {
  const document::Node *node = reader.child("nil", key);
  if (node)
    document::Reader(*node, builder.getPass().problems);
  return node;
}

// The title of the cell, which may be an element of it.
struct Title : nib::Note {
  std::string text;
};

// A title of letters and spaces, which no formatter takes as a number unless
// it is lenient.
bool isWords(const std::string &title) {
  bool letters = false;
  std::string lower; // without the spaces around it
  for (const char c : title) {
    const char small = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    lower += small;
    if (small >= 'a' && small <= 'z')
      letters = true;
    else if (small != ' ')
      return false;
  }
  if (letters) {
    lower.erase(0, lower.find_first_not_of(' '));
    lower.erase(lower.find_last_not_of(' ') + 1);
  }
  return letters && lower != "nan" && lower != "inf" && lower != "infinity";
}

// The digits before the point. 'one': the format has a rounding increment of 1.
std::string integerPattern(bool grouped, int64_t minimum, int64_t maximum,
                           bool one) {
  const bool limited = maximum < NoDigitLimit;
  const size_t length = static_cast<size_t>(
      grouped ? (limited && maximum > 4 ? maximum : 4)
              : (limited ? maximum : (minimum > 1 ? minimum : 1)));
  std::string digits(length, '#');
  if (minimum)
    digits[length - 1] = '0';
  if (one)
    digits[length - 1] = '1';
  if (grouped)
    digits.insert(length - 3, 1, ',');
  return digits;
}

// The string of a separator that the document names, which can only be the one
// that the formatter has without it. Null without the attribute.
resources::Object *readSeparator(document::Reader &reader,
                                 const char *attribute, const char *only,
                                 nib::Builder &builder) {
  if (!reader.has(attribute))
    return nullptr;
  reader.expect(attribute, only);
  return builder.getGraph().text("NSString", only);
}

// An NSAttributedString of a symbol, with 'attributes' unless null.
resources::Object *makeSymbol(resources::Graph &graph, const char *text,
                              resources::Object *attributes) {
  resources::Object *symbol =
      graph.make("NSAttributedString", "NSAttributedString");
  symbol->setObject("NSString", graph.text("NSString", text));
  if (attributes)
    symbol->setObject("NSAttributes", attributes);
  return symbol;
}

// The value of minimum and maximum of a formatter without one: not a number.
// One object for all formatters of a NIB.
resources::Object *getNoLimit(nib::Builder &builder) {
  resources::Object *&none = builder.getNamed("noNumberLimit");
  if (!none) {
    none = builder.getGraph().make("NSDecimalNumberPlaceholder",
                                   "NSDecimalNumberPlaceholder");
    none->setInteger("NS.exponent", 0);
    none->setInteger("NS.length", 0);
    none->setBoolean("NS.negative", true);
    none->setBoolean("NS.compact", false);
    none->setInteger("NS.mantissa.bo", 1);
    none->setData("NS.mantissa", util::Bytes(16, 0));
  }
  return none;
}

} // unnamed namespace

void fillNumberFormatter(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node &node = reader.getNode();

  // Without a behavior, Apple's ibtool hangs; "10_0" is another archive.
  const document::Choice behaviors[] = {
      {"default10_4", 1}, {"custom10_4", 1}, {nullptr, 0}};
  if (!reader.has("formatterBehavior") ||
      !reader.choice("formatterBehavior", behaviors, 0))
    reader.refuseElement("of this behavior is not supported");
  const document::Choice styles[] = {{"decimal", 1}, {nullptr, 0}};
  const int64_t style = reader.choice("numberStyle", styles, 0);

  const bool grouping = reader.flag("usesGroupingSeparator", true);
  const int64_t groupingSize = reader.integer("groupingSize", 3);
  if (reader.has("groupingSize") && groupingSize != 0)
    reader.refuse("groupingSize");
  const bool grouped = grouping && groupingSize;
  const int64_t minimumDigits = reader.integer("minimumIntegerDigits", 1);
  const int64_t maximumDigits =
      reader.integer("maximumIntegerDigits", NoDigitLimit);
  // The pattern of integerPattern() is only made of the counts that are left.
  if (minimumDigits != 0 && minimumDigits != 1) {
    reader.refuse("minimumIntegerDigits");
    return;
  }
  if (maximumDigits != 2 && maximumDigits != 3 && maximumDigits != 5 &&
      maximumDigits != 42 && maximumDigits != NoDigitLimit) {
    reader.refuse("maximumIntegerDigits");
    return;
  }
  const int64_t minimumFraction = reader.integer("minimumFractionDigits", 0);
  const int64_t maximumFraction = reader.integer("maximumFractionDigits", 0);
  // With grouping, what Apple's ibtool writes for two fixed digits depends on
  // more than the attributes.
  const bool twoFixed = reader.has("minimumFractionDigits") &&
                        minimumFraction == 2 && maximumFraction == 2 &&
                        !grouped;
  if (!twoFixed && (reader.has("minimumFractionDigits") ||
                    (reader.has("maximumFractionDigits") &&
                     maximumFraction != 3)))
    reader.refuseElement("with these fraction digits is not supported");

  const bool floats = reader.flag("allowsFloats", true);
  const bool lenient = reader.flag("lenient", false);
  const bool localizes = reader.flag("localizesFormat", true);
  resources::Object *const decimal =
      readSeparator(reader, "decimalSeparator", ".", builder);
  resources::Object *const thousand =
      readSeparator(reader, "groupingSeparator", ",", builder);

  const auto *note = static_cast<const Title *>(builder.findNote(node));
  const std::string title = note ? note->text : std::string();
  const bool titled = !title.empty();
  const std::string format = reader.text("positiveFormat", "");
  const bool ownFormat = reader.has("positiveFormat");
  if (ownFormat && format != "#,##1")
    reader.refuse("positiveFormat");
  // Parsing a title leniently changes the pattern that is made from the
  // attributes.
  if (lenient && titled &&
      (!ownFormat || minimumDigits != 1 || maximumDigits != NoDigitLimit))
    reader.refuseElement("that is lenient, with a title, is not supported");
  // With two fraction digits, Apple's ibtool reads the title as a floating
  // point number, or keeps it as a text such as "7.00" without floats.
  if (titled && twoFixed)
    reader.refuseElement("with a title and two fraction digits is not "
                         "supported");
  // Without a title, Apple's ibtool writes "," and "." on a Mac with German
  // settings, from macOS 15.0 on only with the decimal style (2027-01-01).
  // Documents with Auto Layout got "." and "," in text fields, which was not
  // measured for other cells.
  if (localizes && !titled && !(decimal && thousand) &&
      builder.getPass().target.deployment < RegionSeparators)
    reader.refuseElement("without a title gets the separators of the Mac "
                         "below macOS 15.0 and is not supported");
  if (style && localizes && !titled &&
      builder.getPass().target.deployment >= RegionSeparators)
    reader.refuseElement("of the decimal style without a title gets the "
                         "separators of the Mac from macOS 15.0 on and is "
                         "not supported");

  const document::Node *increment = findNumber(node, "roundingIncrement");
  double rounding = 0;
  if (increment) {
    const std::string *value = document::findValue(*increment, "value");
    if (!value || !document::parseNumber(*value, rounding) || rounding != 1)
      reader.refuseElement("with this rounding increment is not supported");
  }
  // From macOS 15.0 on the increment is not written if only the format says it.
  if (ownFormat && !increment)
    reader.refuseElement("with this format and no rounding increment is not "
                         "supported");

  resources::Object *const minimum = readNumber(reader, "minimum", builder);
  resources::Object *const maximum = readNumber(reader, "maximum", builder);
  resources::Object *const rounded =
      readNumber(reader, "roundingIncrement", builder);
  const bool positiveInfinity =
      !isNil(reader, "positiveInfinitySymbol", builder);
  const bool negativeInfinity =
      !isNil(reader, "negativeInfinitySymbol", builder);

  const std::string fraction = twoFixed          ? ".00"
                               : maximumFraction ? ".###"
                                                 : "";
  // With a title that it does not take, Apple's ibtool makes a pattern with
  // grouping as without maximumIntegerDigits.
  const bool words = titled && isWords(title);
  if (words && minimumDigits != 1)
    reader.refuseElement("with a title that is no number and this "
                         "minimumIntegerDigits is not supported");
  const int64_t patternDigits =
      words && grouped ? NoDigitLimit : maximumDigits;
  const std::string made =
      integerPattern(grouped, minimumDigits, patternDigits, increment) +
      fraction;
  const std::string positive = ownFormat ? format : made;

  // The root locale, one object for all formatters of a NIB.
  resources::Object *locale = nullptr;
  if (!localizes) {
    resources::Object *&root = builder.getNamed("rootLocale");
    if (!root) {
      root = graph.make("NSLocale", "NSLocale");
      root->setObject("NS.identifier", graph.text("NSString", ""));
    }
    locale = root;
  }

  // In the order of the names.
  std::vector<std::pair<const char *, resources::Object *>> values = {
      {"allowsFloats", graph.boolean(floats)},
      {"alwaysShowsDecimalSeparator", graph.boolean(false)},
      {"decimalSeparator", decimal},
      {"formatWidth", graph.integer(0)},
      {"formatterBehavior", graph.integer(1040)},
      {"generatesDecimalNumbers", graph.boolean(false)},
      {"groupingSeparator", thousand},
      {"groupingSize", graph.integer(groupingSize)},
      {"lenient", graph.boolean(lenient)},
      {"locale", locale},
      {"maximum", maximum},
      {"maximumFractionDigits", graph.integer(maximumFraction)},
      {"maximumIntegerDigits", graph.integer(maximumDigits)},
      {"minimum", minimum},
      {"minimumFractionDigits", graph.integer(minimumFraction)},
      {"minimumIntegerDigits", graph.integer(minimumDigits)},
      {"negativeInfinitySymbol",
       negativeInfinity ? graph.text("NSString", "-\xe2\x88\x9e") : nullptr},
      {"nilSymbol", graph.text("NSString", "")},
      {"numberStyle", style ? graph.integer(style) : nullptr},
      {"paddingPosition", graph.integer(0)},
      {"positiveFormat",
       ownFormat ? graph.text("NSString", positive) : nullptr},
      {"positiveInfinitySymbol",
       positiveInfinity ? graph.text("NSString", "+\xe2\x88\x9e") : nullptr},
      {"roundingIncrement", rounded},
      {"roundingMode", graph.integer(4)},
      {"secondaryGroupingSize", graph.integer(0)},
      {"usesGroupingSeparator", graph.boolean(grouping)}};
  resources::Object *attributes = graph.dictionary("NSMutableDictionary");
  for (const auto &value : values)
    if (value.second)
      attributes->append(graph.text("NSString", value.first), value.second);

  resources::Object *&empty = builder.getNamed("formatterAttributes");
  if (!empty)
    empty = graph.dictionary("NSDictionary");
  resources::Object *handler =
      graph.make("NSDecimalNumberHandler", "NSDecimalNumberHandler");
  handler->setInteger("NS.roundingmode", 3);
  handler->setBoolean("NS.raise.overflow", true);
  handler->setBoolean("NS.raise.underflow", true);
  handler->setBoolean("NS.raise.dividebyzero", true);

  object.setObject("NS.attributes", attributes);
  object.setObject("NS.positiveformat", graph.text("NSString", positive));
  object.setObject("NS.negativeformat", graph.text("NSString", made));
  object.setObject("NS.positiveattrs", nullptr);
  object.setObject("NS.negativeattrs", nullptr);
  object.setObject("NS.zero", nullptr);
  object.setObject("NS.nil", makeSymbol(graph, "", nullptr));
  object.setObject("NS.nan", makeSymbol(graph, "NaN", empty));
  object.setObject("NS.min", minimum ? minimum : getNoLimit(builder));
  object.setObject("NS.max", maximum ? maximum : getNoLimit(builder));
  object.setObject("NS.rounding", handler);
  object.setObject("NS.decimal", graph.text("NSString", "."));
  object.setObject("NS.thousand", graph.text("NSString", ","));
  object.setBoolean("NS.hasthousands", grouping);
  object.setBoolean("NS.localized", localizes);
  object.setBoolean("NS.allowsfloats", floats);
}

FormattedTitle readFormattedTitle(document::Reader &cell,
                                  const document::Node &formatter,
                                  const std::string &title,
                                  nib::Builder &builder) {
  std::unique_ptr<Title> note(new Title);
  note->text = title;
  builder.setNote(formatter, std::move(note));
  FormattedTitle read = {false, false, 0};
  if (title.empty())
    return read;

  const std::string *lenient = document::findValue(formatter, "lenient");
  if (isWords(title) && !(lenient && *lenient == "YES")) {
    read.text = true;
    return read;
  }

  // Else only an integer as Apple's ibtool prints it, which the formatter
  // takes.
  const size_t sign = title[0] == '-';
  const size_t digits = title.size() - sign;
  read.number = digits && digits <= 9 && (title[sign] != '0' || title == "0") &&
                document::parseInteger(title, read.value);
  const std::string *limit =
      document::findValue(formatter, "maximumIntegerDigits");
  int64_t most = NoDigitLimit;
  if (limit && document::parseInteger(*limit, most))
    read.number = read.number && static_cast<int64_t>(digits) <= most;
  const char *const keys[] = {"minimum", "maximum"};
  for (size_t i = 0; i < 2; ++i) {
    const document::Node *node = findNumber(formatter, keys[i]);
    const std::string *bound =
        node ? document::findValue(*node, "value") : nullptr;
    double number = 0;
    if (bound && document::parseNumber(*bound, number))
      read.number =
          read.number && (i ? read.value <= number : read.value >= number);
  }
  if (!read.number)
    cell.refuse("title");
  return read;
}

} // namespace appkit

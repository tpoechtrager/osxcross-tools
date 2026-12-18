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

#include "common/codesign/signature/constraints.h"

#include "common/codesign/signature/entitlements.h"

namespace signature {

namespace {

using plist::Value;

bool validQuery(const Value &query) {
  // macOS 26 checks the shape of the instructions, even for an opcode
  // it does not know. It does not interpret the operands here.
  if (!query.isArray())
    return false;

  for (const Value &op : query.values) {
    if (!op.isArray() || op.size() != 2 || op[0].type != Value::INTEGER)
      return false;
  }

  return true;
}

// Apple's validator accepts booleans as integers and 0 and 1 as
// booleans. The encoded value keeps its original property list type.
bool matchesType(Value::Type type, const Value &value) {
  if (type == Value::INTEGER && value.type == Value::BOOLEAN)
    return true;

  if (type == Value::BOOLEAN && value.type == Value::INTEGER)
    return value.string == "0" || value.string == "1";

  return value.type == type;
}

bool validFact(Value::Type type, const Value &value) {
  if (matchesType(type, value))
    return true;

  if (!value.isDict() || value.size() > 1 || type == Value::BOOLEAN)
    return false;

  if (!value.size())
    return true;

  const std::string &op = value.keys.front();
  const Value &operand = value.values.front();

  if (op == "$in") {
    if (!operand.isArray())
      return false;

    for (const Value &item : operand.values) {
      if (!matchesType(type, item))
        return false;
    }

    return true;
  }

  return type == Value::INTEGER && matchesType(type, operand) &&
         (op == "$lt" || op == "$lte" || op == "$gt" || op == "$gte");
}

bool logical(const std::string &name) {
  return name == "$and" || name == "$or" || name == "$optional";
}

bool validExpression(const Value &dict, bool optional, bool library,
                     std::string &error) {
  if (!dict.isDict() || (optional ? dict.size() > 1 : !dict.size()))
    return false;

  for (size_t i = 0; i < dict.size(); ++i) {
    const std::string &name = dict.keys[i];
    const Value &value = dict.values[i];
    bool valid = false;

    if (library && (name == "launch-type" || name == "is-init-proc" ||
                    name == "entitlements")) {
      error = "unsupported library constraint " + name;
      return false;
    }

    if (logical(name)) {
      valid = validExpression(value, name == "$optional", library, error);
    } else if (name == "$and-array" || name == "$or-array") {
      valid = value.isArray() && value.size();

      for (const Value &item : value.values) {
        if (!valid || !item.isArray() || item.size() != 2 ||
            !item[0].isString() || !logical(item[0].string) ||
            !validExpression(item[1], item[0].string == "$optional", library,
                             error)) {
          valid = false;
          break;
        }
      }
    } else if (name == "entitlements") {
      valid = value.isDict() &&
              (!value.size() ||
               (value.size() == 1 && validQuery(value["$query"])));
    } else if (name == "cdhash") {
      valid = validFact(Value::DATA, value);
    } else if (name == "launch-type" || name == "validation-category" ||
               name == "platform-identifier") {
      valid = validFact(Value::INTEGER, value);
    } else if (name == "team-identifier" || name == "signing-identifier") {
      valid = validFact(Value::STRING, value);
    } else if (name == "is-init-proc" || name == "is-main-binary" ||
               name == "is-sip-protected" ||
               name == "on-authorized-authapfs-volume" ||
               name == "on-system-volume") {
      valid = matchesType(Value::BOOLEAN, value);
    } else {
      valid = optional;
    }

    if (!valid) {
      if (error.empty())
        error = "invalid or unknown constraint " + name;
      return false;
    }
  }

  return true;
}

} // unnamed namespace

bool validateConstraint(const Value &value, bool library,
                        std::string &error) {
  if (validExpression(value, /*optional=*/false, library, error))
    return true;

  if (error.empty())
    error = "expected a nonempty constraint dictionary";
  return false;
}

bool encodeConstraint(const Value &value, util::Bytes &der,
                      std::string &error) {
  if (!value.isDict()) {
    error = "expected a constraint dictionary";
    return false;
  }

  Value root = plist::makeDict();
  root.set("ccat", plist::makeInteger(0));
  root.set("comp", plist::makeInteger(1));
  root.set("reqs", value);
  root.set("vers", plist::makeInteger(1));
  return encodeDictionaryDER(root, /*allowData=*/true, der, error);
}

} // namespace signature

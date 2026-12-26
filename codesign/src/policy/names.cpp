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

#include "policy/names.h"

#include <algorithm>

#include <cctype>
#include <cstdlib>

#include "common/codesign/signature/code-directory.h"

namespace policy {

namespace {

struct HashName {
  uint8_t type;
  const char *option;
  const char *display;
};

const HashName HashNames[] = {
    {signature::HashTypeSHA1, "sha1", "sha1"},
    {signature::HashTypeSHA256, "sha256", "sha256"},
    {signature::HashTypeSHA256Truncated, "sha256_truncated",
     "sha256 (truncated)"},
    {signature::HashTypeSHA384, "sha384", "sha384"},
};

struct FlagName {
  uint32_t flag;
  const char *name;
};

// In the order of the bits. -o takes the first one, without "adhoc", that
// starts with a name.
const FlagName FlagNames[] = {
    {signature::FlagHost, "host"},
    {signature::FlagAdhoc, "adhoc"},
    {signature::FlagForceHard, "hard"},
    {signature::FlagForceKill, "kill"},
    {signature::FlagForceExpiration, "expires"},
    {signature::FlagRestrict, "restrict"},
    {signature::FlagEnforcement, "enforcement"},
    {signature::FlagLibraryValidation, "library-validation"},
    {signature::FlagRuntime, "runtime"},
    {signature::FlagLinkerSigned, "linker-signed"},
};

} // unnamed namespace

std::string getFlagNames(uint32_t flags) {
  std::string names;

  for (const FlagName &flag : FlagNames) {
    if (flags & flag.flag)
      names += (names.empty() ? "" : ",") + std::string(flag.name);
  }

  return names;
}

bool parseFlags(const std::string &text, uint32_t &flags,
                std::string &error) {
  if (!text.empty() && isdigit(static_cast<unsigned char>(text[0]))) {
    char *end = nullptr;
    const unsigned long long value = strtoull(text.c_str(), &end, 0);

    if (*end || value > 0xffffffffu) {
      error = "invalid flags \"" + text + "\"";
      return false;
    }

    flags = static_cast<uint32_t>(value);
    return true;
  }

  uint32_t result = 0;
  size_t start = 0;

  while (start <= text.size()) {
    size_t comma = text.find(',', start);

    if (comma == std::string::npos)
      comma = text.size();

    const std::string name = text.substr(start, comma - start);
    uint32_t flag = 0;

    for (const FlagName &entry : FlagNames) {
      if (!flag && !name.empty() && entry.flag != signature::FlagAdhoc &&
          !std::string(entry.name).compare(0, name.size(), name))
        flag = entry.flag;
    }

    if (!flag) {
      error = "invalid flag \"" + name + "\"";
      return false;
    }

    result |= flag;
    start = comma + 1;
  }

  flags = result;
  return true;
}

bool parseInfoPlistFlags(const plist::Value &value, uint32_t &flags) {
  if (value.type == plist::Value::INTEGER) {
    // A leading zero does not make it octal.
    const int base = value.string.find_first_of("xX") == std::string::npos
                         ? 10
                         : 16;
    flags = static_cast<uint32_t>(
        strtoull(value.string.c_str(), nullptr, base));
    return true;
  }

  if (!value.isString())
    return false;

  uint32_t result = 0;
  size_t start = 0;

  while (start <= value.string.size()) {
    size_t comma = value.string.find(',', start);

    if (comma == std::string::npos)
      comma = value.string.size();

    const std::string name = value.string.substr(start, comma - start);
    uint32_t flag = 0;

    for (const FlagName &entry : FlagNames) {
      if (name == entry.name && entry.flag != signature::FlagAdhoc)
        flag = entry.flag;
    }

    if (!flag)
      return false;

    result |= flag;
    start = comma + 1;
  }

  flags = result;
  return true;
}

std::string getHashTypeName(uint8_t hashType) {
  for (const HashName &hash : HashNames) {
    if (hash.type == hashType)
      return hash.display;
  }

  return "unknown";
}

bool parseHashTypes(const std::string &text, std::vector<uint8_t> &types) {
  size_t start = 0;

  while (start <= text.size()) {
    size_t comma = text.find(',', start);

    if (comma == std::string::npos)
      comma = text.size();

    const std::string name = text.substr(start, comma - start);
    bool found = false;

    for (const HashName &hash : HashNames) {
      if (name == hash.option) {
        types.push_back(hash.type);
        found = true;
      }
    }

    if (!found)
      return false;

    start = comma + 1;
  }

  // Apple's codesign orders the CodeDirectories by hash type, whatever the
  // order of the option, and the CDHashes in the CMS signature follow them.
  std::sort(types.begin(), types.end());
  types.erase(std::unique(types.begin(), types.end()), types.end());
  return true;
}

} // namespace policy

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

#include "common/platform/windows-path.h"

#include <cstdint>
#include <vector>

namespace platform {
namespace windows {

namespace {

bool isSeparator(char c) { return c == '/' || c == '\\'; }

bool isLetter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool hasPrefix(const std::string &text, const char *prefix) {
  return text.compare(0, std::string(prefix).size(), prefix) == 0;
}

} // unnamed namespace

std::string normalizePath(const std::string &path) {
  std::string result = path;

  for (char &c : result) {
    if (c == '\\')
      c = '/';
  }

  // "\\?\C:\x" and "\\?\UNC\srv\share" are the long forms of "C:\x" and
  // "\\srv\share".
  if (hasPrefix(result, "//?/UNC/"))
    return "//" + result.substr(8);

  if (hasPrefix(result, "//?/") && result.size() >= 6 &&
      isLetter(result[4]) && result[5] == ':')
    return result.substr(4);

  return result;
}

size_t getRootLength(const std::string &path) {
  if (path.size() >= 3 && isLetter(path[0]) && path[1] == ':' &&
      isSeparator(path[2]))
    return 3;

  if (path.size() >= 3 && isSeparator(path[0]) && isSeparator(path[1]) &&
      !isSeparator(path[2])) {
    // "//server/share/": the root includes the separator after the share.
    // Without a share or without the last separator, all of it is the root.
    const size_t server = path.find_first_of("/\\", 2);

    if (server == std::string::npos)
      return path.size();

    const size_t share = path.find_first_of("/\\", server + 1);
    return share == std::string::npos ? path.size() : share + 1;
  }

  return !path.empty() && isSeparator(path[0]) ? 1 : 0;
}

bool isAbsolutePath(const std::string &path) {
  return getRootLength(path) != 0;
}

std::string toNativeSeparators(const std::string &path) {
  std::string result = path;

  for (char &c : result) {
    if (c == '/')
      c = '\\';
  }

  return result;
}

std::string addLongPathPrefix(const std::string &path) {
  if (hasPrefix(path, "\\\\?\\") || hasPrefix(path, "\\\\.\\"))
    return path;

  if (path.size() >= 3 && isLetter(path[0]) && path[1] == ':' &&
      path[2] == '\\')
    return "\\\\?\\" + path;

  if (path.size() >= 3 && path[0] == '\\' && path[1] == '\\' &&
      path[2] != '\\')
    return "\\\\?\\UNC\\" + path.substr(2);

  return path;
}

// Removes "." and "..": "a/./b/../c" -> "a/c". ".." at the start of a
// relative path stays, and at the root it is dropped.
static std::string collapseDots(const std::string &path) {
  const size_t root = getRootLength(path);
  std::vector<std::string> parts;
  size_t pos = root;

  while (pos <= path.size()) {
    size_t end = path.find('/', pos);

    if (end == std::string::npos)
      end = path.size();

    const std::string name = path.substr(pos, end - pos);

    if (name == "..") {
      if (!parts.empty() && parts.back() != "..")
        parts.pop_back();
      else if (root == 0)
        parts.push_back(name);
    } else if (!name.empty() && name != ".") {
      parts.push_back(name);
    }

    pos = end + 1;
  }

  std::string result = path.substr(0, root);

  for (size_t i = 0; i < parts.size(); ++i)
    result += (i || (root && result.back() != '/') ? "/" : "") + parts[i];

  return result.empty() ? "." : result;
}

std::string resolveLinkTarget(const std::string &linkPath,
                              const std::string &target) {
  if (getRootLength(target) != 0)
    return collapseDots(target);

  const size_t slash = linkPath.rfind('/');
  const std::string directory = slash == std::string::npos
                                    ? std::string()
                                    : linkPath.substr(0, slash + 1);
  return collapseDots(directory + target);
}

std::u16string utf8ToUtf16(const std::string &text) {
  std::u16string result;
  size_t i = 0;

  while (i < text.size()) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    uint32_t code = 0xfffd;
    size_t length = 1;

    if (c < 0x80) {
      code = c;
    } else if (c >= 0xc2 && c <= 0xf4) {
      const size_t extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
      uint32_t value = c & (0x3f >> extra);
      size_t used = 1;

      while (used <= extra && i + used < text.size() &&
             (static_cast<unsigned char>(text[i + used]) & 0xc0) == 0x80) {
        value = (value << 6) | (static_cast<unsigned char>(text[i + used]) &
                                0x3f);
        ++used;
      }

      length = used;

      // Complete, not overlong, no surrogate, not above U+10FFFF.
      const uint32_t minimum = extra == 1 ? 0x80 : extra == 2 ? 0x800 : 0x10000;

      if (used == extra + 1 && value >= minimum && value <= 0x10ffff &&
          !(value >= 0xd800 && value <= 0xdfff))
        code = value;
    }

    i += length;

    if (code >= 0x10000) {
      code -= 0x10000;
      result += static_cast<char16_t>(0xd800 + (code >> 10));
      result += static_cast<char16_t>(0xdc00 + (code & 0x3ff));
    } else {
      result += static_cast<char16_t>(code);
    }
  }

  return result;
}

std::string utf16ToUtf8(const std::u16string &text) {
  std::string result;

  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t code = text[i];

    if (code >= 0xd800 && code <= 0xdbff && i + 1 < text.size() &&
        text[i + 1] >= 0xdc00 && text[i + 1] <= 0xdfff) {
      code = 0x10000 + ((code - 0xd800) << 10) + (text[i + 1] - 0xdc00);
      ++i;
    } else if (code >= 0xd800 && code <= 0xdfff) {
      code = 0xfffd;
    }

    if (code < 0x80) {
      result += static_cast<char>(code);
    } else if (code < 0x800) {
      result += static_cast<char>(0xc0 | (code >> 6));
      result += static_cast<char>(0x80 | (code & 0x3f));
    } else if (code < 0x10000) {
      result += static_cast<char>(0xe0 | (code >> 12));
      result += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
      result += static_cast<char>(0x80 | (code & 0x3f));
    } else {
      result += static_cast<char>(0xf0 | (code >> 18));
      result += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
      result += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
      result += static_cast<char>(0x80 | (code & 0x3f));
    }
  }

  return result;
}

} // namespace windows
} // namespace platform

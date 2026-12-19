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

#include "common/base/util/bytes.h"

namespace util {

void appendBE16(Bytes &bytes, uint16_t value) {
  bytes.push_back(static_cast<uint8_t>(value >> 8));
  bytes.push_back(static_cast<uint8_t>(value));
}

void appendBE32(Bytes &bytes, uint32_t value) {
  uint8_t buffer[4];
  writeBE32(buffer, value);
  bytes.insert(bytes.end(), buffer, buffer + 4);
}

void appendBE64(Bytes &bytes, uint64_t value) {
  uint8_t buffer[8];
  writeBE64(buffer, value);
  bytes.insert(bytes.end(), buffer, buffer + 8);
}

void append(Bytes &bytes, const Bytes &other) {
  bytes.insert(bytes.end(), other.begin(), other.end());
}

void append(Bytes &bytes, const std::string &text) {
  bytes.insert(bytes.end(), text.begin(), text.end());
}

Bytes toBytes(const std::string &text) {
  return Bytes(text.begin(), text.end());
}

std::string toString(const Bytes &bytes) {
  return std::string(bytes.begin(), bytes.end());
}

std::string toHex(const uint8_t *data, size_t size) {
  static const char Digits[] = "0123456789abcdef";
  std::string text;
  text.reserve(size * 2);

  for (size_t i = 0; i < size; ++i) {
    text += Digits[data[i] >> 4];
    text += Digits[data[i] & 0xf];
  }

  return text;
}

std::string toHex(const Bytes &bytes) {
  return toHex(bytes.data(), bytes.size());
}

namespace {

int digitValue(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';

  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;

  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;

  return -1;
}

} // unnamed namespace

bool fromHex(const std::string &text, Bytes &bytes) {
  if (text.size() % 2)
    return false;

  Bytes result;
  result.reserve(text.size() / 2);

  for (size_t i = 0; i < text.size(); i += 2) {
    const int high = digitValue(text[i]);
    const int low = digitValue(text[i + 1]);

    if (high < 0 || low < 0)
      return false;

    result.push_back(static_cast<uint8_t>(high << 4 | low));
  }

  bytes = result;
  return true;
}

} // namespace util

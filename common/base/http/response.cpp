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

#include "common/base/http/response.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/text.h"

namespace http {

namespace {

// Far more than the servers that the tools talk to send.
constexpr size_t MaxHeadSize = 64 * 1024;
constexpr size_t MaxChunkLineSize = 1024;

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// tchar of RFC 9110, 5.6.2.
bool isTokenChar(char c) {
  return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c && strchr("!#$%&'*+-.^_`|~", c));
}

bool isToken(const std::string &text) {
  return !text.empty() && std::all_of(text.begin(), text.end(), isTokenChar);
}

bool parseLength(const std::string &text, uint64_t &length) {
  if (text.empty() || text.size() > 18 ||
      !std::all_of(text.begin(), text.end(), isDigit))
    return false;

  length = 0;

  for (char c : text)
    length = length * 10 + static_cast<uint64_t>(c - '0');

  return true;
}

} // unnamed namespace

std::string Response::getHeader(const std::string &name) const {
  const std::string wanted = util::asciiLower(name);

  for (const Header &header : headers) {
    if (header.name == wanted)
      return header.value;
  }

  return std::string();
}

ResponseParser::ResponseParser(Response &response, uint64_t maxBodySize,
                               BodySink *sink)
    : response(response), maxBodySize(maxBodySize), sink(sink), tunnel(false),
      state(STATUS_LINE), headSize(0), left(0), bodySize(0) {
  response = Response();
}

bool ResponseParser::add(const char *data, size_t size, std::string &error) {
  while (size && state != COMPLETE) {
    size_t used;

    if (state == BODY || state == CHUNK || state == UNTIL_CLOSE) {
      used = size;

      if (state != UNTIL_CLOSE && left < used)
        used = static_cast<size_t>(left);

      if (!addBody(data, used, error))
        return false;

      if (state != UNTIL_CLOSE) {
        left -= used;

        if (left == 0)
          state = state == BODY ? COMPLETE : CHUNK_END;
      }
    } else {
      const char *const end =
          static_cast<const char *>(memchr(data, '\n', size));
      used = end ? static_cast<size_t>(end - data) + 1 : size;

      // Another protocol may never send the end of a line.
      if (state == STATUS_LINE) {
        const std::string start =
            (line + std::string(data, std::min<size_t>(used, 5))).substr(0, 5);

        if (start.compare(0, 5, "HTTP/", start.size()) != 0) {
          error = "the response is not HTTP";
          return false;
        }
      }

      const size_t maxSize =
          state == CHUNK_SIZE ? MaxChunkLineSize : MaxHeadSize - headSize;

      if (line.size() + used > maxSize) {
        error = state == CHUNK_SIZE ? "invalid chunks in the response"
                                    : "the header of the response is too long";
        return false;
      }

      line.append(data, used);

      if (end) {
        if (line.size() < 2 || line[line.size() - 2] != '\r') {
          error = state == STATUS_LINE ? "the response is not HTTP"
                                       : "invalid line in the response";
          return false;
        }

        if (state != CHUNK_SIZE && state != CHUNK_END)
          headSize += line.size();

        line.resize(line.size() - 2);

        if (!addLine(error))
          return false;

        line.clear();
      }
    }

    data += used;
    size -= used;
  }

  return true;
}

bool ResponseParser::finish(std::string &error) {
  if (state == UNTIL_CLOSE)
    state = COMPLETE;

  if (state == COMPLETE)
    return true;

  error = "the connection was closed before the end of the response";
  return false;
}

bool ResponseParser::addLine(std::string &error) {
  switch (state) {
  case STATUS_LINE:
    if (!parseStatusLine()) {
      error = "the response is not HTTP";
      return false;
    }

    state = HEADERS;
    return true;
  case HEADERS:
    return line.empty() ? startBody(error) : parseHeader(error);
  case CHUNK_SIZE:
    return parseChunkSize(error);
  case CHUNK_END:
    if (!line.empty()) {
      error = "invalid chunks in the response";
      return false;
    }

    state = CHUNK_SIZE;
    return true;
  case TRAILERS:
    // Their contents do not matter to us.
    if (line.empty())
      state = COMPLETE;

    return true;
  case BODY:
  case UNTIL_CLOSE:
  case CHUNK:
  case COMPLETE:
    break;
  }

  return true;
}

bool ResponseParser::addBody(const char *data, size_t size,
                             std::string &error) {
  if (size > maxBodySize - bodySize) {
    error = "the response is too large";
    return false;
  }

  bodySize += size;

  if (sink)
    return sink->write(data, size, error);

  response.body.insert(response.body.end(), data, data + size);
  return true;
}

// "HTTP/1.1 200 OK"; the reason may be missing, also with its space.
bool ResponseParser::parseStatusLine() {
  if (line.size() < 12 || line.compare(0, 7, "HTTP/1.") != 0 ||
      !isDigit(line[7]) || line[8] != ' ' || line[9] < '1' || line[9] > '5' ||
      !isDigit(line[10]) || !isDigit(line[11]) ||
      (line.size() > 12 && line[12] != ' '))
    return false;

  response.status =
      (line[9] - '0') * 100 + (line[10] - '0') * 10 + (line[11] - '0');
  return true;
}

bool ResponseParser::parseHeader(std::string &error) {
  const size_t colon = line.find(':');
  Header header;

  if (colon != std::string::npos) {
    header.name = util::asciiLower(line.substr(0, colon));
    header.value = util::trimBlanks(line.substr(colon + 1));
  }

  // A folded line starts with a blank, which no name has.
  if (!isToken(header.name) ||
      header.value.find_first_of(std::string("\0\r", 2)) !=
          std::string::npos) {
    error = "invalid header in the response";
    return false;
  }

  response.headers.push_back(header);
  return true;
}

bool ResponseParser::startBody(std::string &error) {
  bool hasLength = false;
  std::vector<std::string> encodings;
  uint64_t length = 0;

  for (const Header &header : response.headers) {
    if (header.name == "content-length") {
      uint64_t value = 0;

      if (!parseLength(header.value, value) ||
          (hasLength && value != length)) {
        error = "invalid Content-Length in the response";
        return false;
      }

      hasLength = true;
      length = value;
    } else if (header.name == "transfer-encoding") {
      encodings.push_back(util::asciiLower(header.value));
    }
  }

  if (tunnel && response.status / 100 == 2) {
    state = COMPLETE;
    return true;
  }

  if (response.status == 101) {
    error = "the server switched to another protocol";
    return false;
  }

  // The final response follows an interim one.
  if (response.status < 200) {
    response = Response();
    state = STATUS_LINE;
    return true;
  }

  response.contentType = response.getHeader("content-type");

  if (response.status == 204 || response.status == 304) {
    state = COMPLETE;
    return true;
  }

  if (!encodings.empty()) {
    if (hasLength || encodings.size() > 1 || encodings[0] != "chunked") {
      error = "invalid Transfer-Encoding in the response";
      return false;
    }

    state = CHUNK_SIZE;
  } else if (hasLength) {
    if (length > maxBodySize) {
      error = "the response is too large";
      return false;
    }

    left = length;
    state = length ? BODY : COMPLETE;
  } else {
    state = UNTIL_CLOSE;
  }

  return true;
}

bool ResponseParser::parseChunkSize(std::string &error) {
  uint64_t size = 0;
  size_t digits = 0;

  for (; digits < line.size(); ++digits) {
    const char c = line[digits];
    unsigned digit;

    if (isDigit(c))
      digit = static_cast<unsigned>(c - '0');
    else if (c >= 'a' && c <= 'f')
      digit = static_cast<unsigned>(c - 'a') + 10;
    else if (c >= 'A' && c <= 'F')
      digit = static_cast<unsigned>(c - 'A') + 10;
    else
      break;

    if (size > UINT64_MAX >> 4) {
      error = "invalid chunks in the response";
      return false;
    }

    size = size * 16 + digit;
  }

  // An extension may follow, also after blanks.
  const std::string rest = util::trimBlanks(line.substr(digits));

  if (digits == 0 || (!rest.empty() && rest[0] != ';')) {
    error = "invalid chunks in the response";
    return false;
  }

  if (size > maxBodySize - bodySize) {
    error = "the response is too large";
    return false;
  }

  left = size;
  state = size ? CHUNK : TRAILERS;
  return true;
}

} // namespace http

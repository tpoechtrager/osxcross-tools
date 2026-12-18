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

#include "common/http/http.h"

#include <chrono>
#include <cstdlib>
#include <utility>
#include <vector>

#include "common/platform/platform.h"

namespace http {

namespace {

// Time-stamp responses are a few kilobytes.
constexpr size_t MaxResponseSize = 1 << 20;

typedef std::chrono::steady_clock Clock;

std::string toLower(std::string text) {
  for (char &c : text) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return text;
}

bool isDigits(const std::string &text) {
  if (text.empty())
    return false;

  for (char c : text) {
    if (c < '0' || c > '9')
      return false;
  }

  return true;
}

// The milliseconds until 'deadline', at least 0.
int remaining(Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
      deadline - Clock::now());
  return left.count() > 0 ? static_cast<int>(left.count()) : 0;
}

PostResult getResult(platform::IoResult result) {
  switch (result) {
  case platform::IO_OK:
    return POST_OK;
  case platform::IO_TIMED_OUT:
    return POST_TIMED_OUT;
  case platform::IO_FAILED:
    break;
  }

  return POST_FAILED;
}

// The header block ends with an empty line; 'end' is the offset after it.
bool findHeaderEnd(const std::string &data, size_t &end) {
  const size_t at = data.find("\r\n\r\n");

  if (at == std::string::npos)
    return false;

  end = at + 4;
  return true;
}

// The status and the headers (names in lower case) of a response.
bool parseHead(const std::string &head, int &status,
               std::vector<std::pair<std::string, std::string>> &headers) {
  size_t lineEnd = head.find("\r\n");
  const std::string statusLine = head.substr(0, lineEnd);

  // "HTTP/1.1 200 OK"
  if (statusLine.compare(0, 5, "HTTP/") != 0)
    return false;

  const size_t space = statusLine.find(' ');

  if (space == std::string::npos ||
      !isDigits(statusLine.substr(space + 1, 3)))
    return false;

  status = atoi(statusLine.c_str() + space + 1);

  while (lineEnd != std::string::npos && lineEnd + 2 < head.size()) {
    const size_t start = lineEnd + 2;
    lineEnd = head.find("\r\n", start);
    const std::string line = head.substr(start, lineEnd - start);

    if (line.empty())
      break;

    const size_t colon = line.find(':');

    if (colon == std::string::npos)
      return false;

    std::string value = line.substr(colon + 1);
    value.erase(0, value.find_first_not_of(" \t"));
    value.erase(value.find_last_not_of(" \t") + 1);
    headers.emplace_back(toLower(line.substr(0, colon)), value);
  }

  return true;
}

// Decodes a body with "Transfer-Encoding: chunked"; false while it is
// incomplete or if it is malformed ('complete' tells them apart).
bool decodeChunked(const std::string &data, util::Bytes &body,
                   bool &complete) {
  size_t pos = 0;
  body.clear();
  complete = false;

  for (;;) {
    const size_t lineEnd = data.find("\r\n", pos);

    if (lineEnd == std::string::npos)
      return false;

    const std::string line = data.substr(pos, lineEnd - pos);
    char *end = nullptr;
    const unsigned long size = strtoul(line.c_str(), &end, 16);

    // Chunk extensions follow a ';'.
    if (end == line.c_str() || (*end && *end != ';')) {
      complete = true;
      return false;
    }

    pos = lineEnd + 2;

    if (size == 0) {
      complete = true;
      return true;
    }

    if (size > MaxResponseSize || data.size() < pos + size + 2)
      return false;

    body.insert(body.end(), data.begin() + pos, data.begin() + pos + size);
    pos += size + 2;
  }
}

} // unnamed namespace

bool parseURL(const std::string &text, URL &url) {
  if (toLower(text.substr(0, 7)) != "http://")
    return false;

  const size_t start = 7;
  size_t end = text.find_first_of("/?#", start);

  if (end == std::string::npos)
    end = text.size();

  URL result;
  result.hostHeader = text.substr(start, end - start);
  result.path = end < text.size() && text[end] == '/' ? text.substr(end)
                                                      : "/" + text.substr(end);
  result.path = result.path.substr(0, result.path.find('#'));
  std::string authority = result.hostHeader;

  if (authority.find('@') != std::string::npos)
    return false;

  std::string port;

  if (!authority.empty() && authority[0] == '[') {
    const size_t close = authority.find(']');

    if (close == std::string::npos)
      return false;

    result.host = authority.substr(1, close - 1);

    if (close + 1 < authority.size()) {
      if (authority[close + 1] != ':')
        return false;

      port = authority.substr(close + 2);
    }
  } else {
    const size_t colon = authority.find(':');
    result.host = authority.substr(0, colon);

    if (colon != std::string::npos)
      port = authority.substr(colon + 1);
  }

  if (result.host.empty())
    return false;

  if (port.empty()) {
    port = "80";
  } else if (!isDigits(port) || port.size() > 5 || atoi(port.c_str()) == 0 ||
             atoi(port.c_str()) > 65535) {
    return false;
  }

  result.port = port;
  url = result;
  return true;
}

PostResult post(const URL &url, const std::string &contentType,
                const util::Bytes &body, double timeoutSeconds,
                Response &response, std::string &error) {
  const Clock::time_point deadline =
      Clock::now() + std::chrono::milliseconds(
                         static_cast<int64_t>(timeoutSeconds * 1000));
  platform::Connection connection;
  PostResult result = getResult(platform::connect(
      url.host, url.port, remaining(deadline), connection, error));

  if (result != POST_OK)
    return result;

  std::string request = "POST " + url.path + " HTTP/1.1\r\n"
                        "Host: " + url.hostHeader + "\r\n"
                        "Content-Type: " + contentType + "\r\n"
                        "Content-Length: " + std::to_string(body.size()) +
                        "\r\n"
                        "Connection: close\r\n"
                        "\r\n";
  request.append(body.begin(), body.end());
  result = getResult(platform::sendAll(connection, request,
                                       remaining(deadline), error));

  if (result == POST_TIMED_OUT) {
    error = "the request timed out";
  } else if (result == POST_FAILED) {
    error = "cannot send the request: " + error;
  }

  if (result != POST_OK)
    return result;

  // With "Connection: close", the server ends the response by closing the
  // connection, unless Content-Length or chunks end it first.
  std::string data;
  size_t headEnd = 0;
  bool haveHead = false, closed = false;
  int status = 0;
  std::vector<std::pair<std::string, std::string>> headers;
  bool chunked = false;
  bool hasLength = false;
  size_t length = 0;
  util::Bytes content;

  for (;;) {
    if (!haveHead && findHeaderEnd(data, headEnd)) {
      if (!parseHead(data.substr(0, headEnd), status, headers)) {
        error = "the response is not HTTP";
        return POST_FAILED;
      }

      haveHead = true;

      for (const auto &header : headers) {
        if (header.first == "transfer-encoding" &&
            toLower(header.second) == "chunked") {
          chunked = true;
        } else if (header.first == "content-length") {
          if (!isDigits(header.second) || header.second.size() > 9) {
            error = "invalid Content-Length in the response";
            return POST_FAILED;
          }

          hasLength = true;
          length = static_cast<size_t>(atol(header.second.c_str()));
        } else if (header.first == "content-type") {
          response.contentType = header.second;
        }
      }
    }

    if (haveHead) {
      const std::string rest = data.substr(headEnd);

      if (chunked) {
        bool complete = false;

        if (decodeChunked(rest, content, complete))
          break;

        if (complete) {
          error = "invalid chunks in the response";
          return POST_FAILED;
        }
      } else if (hasLength && rest.size() >= length) {
        content.assign(rest.begin(), rest.begin() + length);
        break;
      } else if (closed && !hasLength) {
        content.assign(rest.begin(), rest.end());
        break;
      }
    }

    if (closed) {
      error = "the connection was closed before the end of the response";
      return POST_FAILED;
    }

    if (data.size() > MaxResponseSize) {
      error = "the response is too large";
      return POST_FAILED;
    }

    char buffer[4096];
    size_t count = 0;
    result = getResult(platform::receive(connection, buffer, sizeof(buffer),
                                         count, remaining(deadline), error));

    if (result == POST_TIMED_OUT) {
      error = "the response timed out";
      return result;
    }

    if (result == POST_FAILED) {
      error = "cannot read the response: " + error;
      return result;
    }

    if (count == 0)
      closed = true;
    else
      data.append(buffer, count);
  }

  response.status = status;
  response.body = content;
  return POST_OK;
}

} // namespace http

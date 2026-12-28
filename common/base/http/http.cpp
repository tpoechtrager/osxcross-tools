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

#include "common/base/http/http.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"

namespace http {

namespace {

constexpr size_t ReadSize = 16 * 1024;

bool isDigits(const std::string &text) {
  if (text.empty())
    return false;

  for (char c : text) {
    if (c < '0' || c > '9')
      return false;
  }

  return true;
}

// Removes leading zeros, so that ports can be compared; false if it is not a
// port.
bool normalizePort(std::string &port) {
  if (!isDigits(port))
    return false;

  port.erase(0, port.find_first_not_of('0'));
  return !port.empty() && port.size() <= 5 && atoi(port.c_str()) <= 65535;
}

// Whether the text can go into a line of the request as it is.
bool isPrintable(const std::string &text, bool allowBlanks) {
  for (char c : text) {
    const unsigned char u = static_cast<unsigned char>(c);

    if (u == 0x7f || u < 0x20 || (u == 0x20 && !allowBlanks)) {
      if (u != '\t' || !allowBlanks)
        return false;
    }
  }

  return true;
}

// Whether the system would take the host for an IPv4 or IPv6 address. A name
// never ends with a number (RFC 1123, 2.1).
bool isAddress(const std::string &host) {
  if (host.find(':') != std::string::npos)
    return true;

  const std::string last =
      util::asciiLower(host.substr(host.find_last_of('.') + 1));
  return isDigits(last) || last.compare(0, 2, "0x") == 0;
}

// The characters of a host name. An international name has to be written in
// its form for the DNS (xn--...).
bool isHostName(const std::string &host) {
  return util::asciiLower(host).find_first_not_of(
             "abcdefghijklmnopqrstuvwxyz0123456789.-_") == std::string::npos;
}

// The first of the variables that is set and not empty.
std::string getVariable(const char *lower, const char *upper) {
  std::string value;

  if (platform::getEnvironment(lower, value) && !value.empty())
    return value;

  value.clear();
  platform::getEnvironment(upper, value);
  return value;
}

// Whether the list of no_proxy has the host, or a domain that it is in.
bool isInList(const std::string &list, const URL &url) {
  const std::string host = util::asciiLower(url.host);
  size_t start = 0;

  while (start <= list.size()) {
    const size_t end = std::min(list.find(',', start), list.size());
    std::string entry =
        util::asciiLower(util::trimBlanks(list.substr(start, end - start)));
    start = end + 1;

    if (entry == "*")
      return true;

    const size_t colon = entry.find(':');

    if (colon != std::string::npos) {
      std::string port = entry.substr(colon + 1);

      if (!normalizePort(port) || port != url.port)
        continue;

      entry.resize(colon);
    }

    if (!entry.empty() && entry[0] == '.')
      entry.erase(0, 1);

    if (!entry.empty() &&
        (host == entry || util::endsWith(host, "." + entry)))
      return true;
  }

  return false;
}

// Replaces %XX; false if something else follows a '%'.
bool decodePercent(const std::string &text, std::string &out) {
  out.clear();

  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '%') {
      out += text[i];
      continue;
    }

    const std::string digits = text.substr(i + 1, 2);

    if (digits.size() != 2 ||
        digits.find_first_not_of("0123456789abcdefABCDEF") !=
            std::string::npos)
      return false;

    out += static_cast<char>(strtoul(digits.c_str(), nullptr, 16));
    i += 2;
  }

  return true;
}

Result getResult(platform::IoResult result) {
  switch (result) {
  case platform::IO_OK:
    return RESULT_OK;
  case platform::IO_TIMED_OUT:
    return RESULT_TIMED_OUT;
  case platform::IO_FAILED:
    break;
  }

  return RESULT_FAILED;
}

// The end time of the next read or write.
Clock::time_point getStepDeadline(Clock::time_point deadline,
                                  int stallSeconds) {
  return stallSeconds
             ? std::min(deadline,
                        Clock::now() + std::chrono::seconds(stallSeconds))
             : deadline;
}

// Reads the response into 'parser'. 'step' is the size of a read: 1 leaves what
// follows the response in the connection.
Result readResponse(Stream &stream, ResponseParser &parser,
                    Clock::time_point deadline, int stallSeconds, size_t step,
                    std::string &error) {
  char buffer[ReadSize];

  while (!parser.isComplete()) {
    size_t count = 0;
    const Result result =
        stream.read(buffer, std::min(step, sizeof(buffer)), count,
                    getStepDeadline(deadline, stallSeconds), error);

    if (result == RESULT_TIMED_OUT) {
      error = "the response timed out";
      return result;
    }

    if (result != RESULT_OK) {
      error = "cannot read the response: " + error;
      return result;
    }

    if (count == 0) {
      if (!parser.finish(error))
        return RESULT_CUT_OFF;
    } else if (!parser.add(buffer, count, error)) {
      return RESULT_FAILED;
    }
  }

  return RESULT_OK;
}

Result explainWrite(Result result, std::string &error) {
  if (result == RESULT_TIMED_OUT)
    error = "the request timed out";
  else if (result != RESULT_OK)
    error = "cannot send the request: " + error;

  return result;
}

// Asks the proxy for a connection to the host.
Result openTunnel(platform::Connection &connection, const URL &url,
                  const Proxy &proxy, Clock::time_point deadline,
                  std::string &error) {
  const std::string target = url.host + ":" + url.port;
  std::string head = "CONNECT " + target + " HTTP/1.1\r\n"
                     "Host: " + target + "\r\n";

  if (!proxy.authorization.empty())
    head += "Proxy-Authorization: " + proxy.authorization + "\r\n";

  head += "\r\n";
  const std::unique_ptr<Stream> stream = makePlainStream(connection);
  Result result = explainWrite(
      stream->write(head.data(), head.size(), deadline, error), error);
  Response response;
  ResponseParser parser(response, 1 << 20);
  parser.setTunnel();

  if (result == RESULT_OK)
    result = readResponse(*stream, parser, deadline, /*stallSeconds=*/0,
                          /*step=*/1, error);

  if (result == RESULT_OK && response.status / 100 != 2) {
    error = "status " + std::to_string(response.status);
    result = RESULT_FAILED;
  }

  if (result != RESULT_OK)
    error = "the proxy " + proxy.host + " refused the connection: " + error;

  return result;
}

// The start of the request, up to the empty line.
// 'proxy' is set if the request goes to one without a tunnel. It then needs the
// whole URL.
bool makeHead(const Request &request, const Proxy &proxy, uint64_t bodySize,
              std::string &head, std::string &error) {
  if (request.method != "GET" && request.method != "POST" &&
      request.method != "PUT") {
    error = "invalid HTTP method";
    return false;
  }

  if (!isPrintable(request.url.path, /*allowBlanks=*/false) ||
      !isPrintable(request.url.hostHeader, /*allowBlanks=*/false)) {
    error = "invalid characters in the URL";
    return false;
  }

  const std::string origin =
      proxy.host.empty() ? "" : "http://" + request.url.hostHeader;
  head = request.method + " " + origin + request.url.path + " HTTP/1.1\r\n"
         "Host: " + request.url.hostHeader + "\r\n";

  if (!proxy.authorization.empty())
    head += "Proxy-Authorization: " + proxy.authorization + "\r\n";

  for (const Header &header : request.headers) {
    const std::string name = util::asciiLower(header.name);

    // The value is not shown: it may be a secret.
    if (name.empty() || !isPrintable(name, /*allowBlanks=*/false) ||
        name.find(':') != std::string::npos ||
        !isPrintable(header.value, /*allowBlanks=*/true) || name == "host" ||
        name == "content-length" || name == "transfer-encoding" ||
        name == "connection") {
      error = "invalid HTTP header " + util::escape(header.name);
      return false;
    }

    head += header.name + ": " + header.value + "\r\n";
  }

  if (request.method != "GET" || bodySize)
    head += "Content-Length: " + std::to_string(bodySize) + "\r\n";

  head += "Connection: close\r\n\r\n";
  return true;
}

// 'local' is set if the error is not one of the connection.
Result writeRequest(const Request &request, const std::string &head,
                    Stream &stream, Clock::time_point deadline, bool &local,
                    std::string &error) {
  local = false;

  if (!request.source) {
    // In one piece, because some servers expect the short requests in one
    // packet.
    std::string data = head;
    data.append(request.body.begin(), request.body.end());
    return stream.write(data.data(), data.size(),
                        getStepDeadline(deadline, request.stallSeconds),
                        error);
  }

  Result result =
      stream.write(head.data(), head.size(),
                   getStepDeadline(deadline, request.stallSeconds), error);
  uint64_t left = request.sourceSize;
  std::vector<char> buffer(64 * 1024);

  while (result == RESULT_OK && left) {
    size_t count = 0;
    const size_t size =
        left < buffer.size() ? static_cast<size_t>(left) : buffer.size();
    local = true;

    if (!request.source->read(buffer.data(), size, count, error))
      return RESULT_FAILED;

    if (count == 0) {
      error = "the data ended too early";
      return RESULT_FAILED;
    }

    local = false;
    left -= count;
    result = stream.write(buffer.data(), count,
                          getStepDeadline(deadline, request.stallSeconds),
                          error);
  }

  return result;
}

} // unnamed namespace

bool parseURL(const std::string &text, URL &url) {
  URL result;
  result.secure = util::asciiLower(text.substr(0, 8)) == "https://";

  if (!result.secure && util::asciiLower(text.substr(0, 7)) != "http://")
    return false;

  const size_t start = result.secure ? 8 : 7;
  size_t end = text.find_first_of("/?#", start);

  if (end == std::string::npos)
    end = text.size();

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

  if (port.empty())
    port = result.secure ? "443" : "80";
  else if (!normalizePort(port))
    return false;

  result.port = port;
  url = result;
  return true;
}

bool findProxy(const URL &url, Proxy &proxy, std::string &error) {
  proxy = Proxy();

  const std::string name = url.secure ? "https_proxy" : "http_proxy";
  std::string value = getVariable(name.c_str(),
                                  url.secure ? "HTTPS_PROXY" : "http_proxy");

  if (value.empty() || isInList(getVariable("no_proxy", "NO_PROXY"), url))
    return true;

  if (value.find("://") == std::string::npos)
    value.insert(0, "http://");

  const size_t start = value.find("://") + 3;
  const size_t end = std::min(value.find('/', start), value.size());
  const size_t at = value.substr(0, end).rfind('@');
  std::string credentials;

  if (at != std::string::npos) {
    if (!decodePercent(value.substr(start, at - start), credentials)) {
      error = name + ": invalid user or password";
      return false;
    }

    value.erase(start, at + 1 - start);
  }

  URL address;

  // The value is not shown: it may have a password.
  if (!parseURL(value, address) || address.secure) {
    error = name + ": only proxies with http://host:port are supported";
    return false;
  }

  proxy.host = address.host;
  proxy.port = address.port;

  if (!credentials.empty())
    proxy.authorization = "Basic " + util::encodeBase64(credentials);

  return true;
}

Result send(const Request &request, Connector *connector,
            Clock::time_point deadline, Response &response,
            std::string &error) {
  const URL &url = request.url;
  response = Response();
  Proxy proxy;
  std::string head;

  if (url.secure) {
    if (!connector) {
      error = "https is not supported here";
      return RESULT_FAILED;
    }

    if (isAddress(url.host)) {
      error = url.host + ": https needs a host name, not an IP address";
      return RESULT_FAILED;
    }

    if (!isHostName(url.host)) {
      error = "invalid characters in the URL";
      return RESULT_FAILED;
    }

    if (!connector->isAvailable(error))
      return RESULT_FAILED;
  }

  if (!findProxy(url, proxy, error) ||
      !makeHead(request, url.secure ? Proxy() : proxy,
                request.source ? request.sourceSize : request.body.size(),
                head, error))
    return RESULT_FAILED;

  platform::Connection connection;
  const bool useProxy = !proxy.host.empty();
  Result result = getResult(
      platform::connect(useProxy ? proxy.host : url.host,
                        useProxy ? proxy.port : url.port,
                        getRemainingTime(
                            getStepDeadline(deadline, request.stallSeconds)),
                        connection, error));

  if (result == RESULT_OK && useProxy && url.secure)
    result = openTunnel(connection, url, proxy,
                        getStepDeadline(deadline, request.stallSeconds),
                        error);

  if (result != RESULT_OK)
    return result;

  std::unique_ptr<Stream> stream;

  if (url.secure) {
    result = connector->connect(
        connection, url.host, getStepDeadline(deadline, request.stallSeconds),
        stream, error);

    if (result == RESULT_TIMED_OUT)
      error = "the TLS handshake timed out";

    if (result != RESULT_OK) {
      error = url.host + ": " + error;
      return result;
    }
  } else {
    stream = makePlainStream(connection);
  }

  bool local = false;
  std::string writeError;
  result = explainWrite(writeRequest(request, head, *stream, deadline, local,
                                     writeError),
                        writeError);
  ResponseParser parser(response, request.maxResponseSize, request.sink);
  response.wasSent = true;

  if (result != RESULT_OK && (local || result == RESULT_TIMED_OUT)) {
    error = writeError;
    return result;
  }

  const Result readResult =
      readResponse(*stream, parser, deadline, request.stallSeconds, ReadSize,
                   error);

  // A server that refuses a request may answer and close the connection before
  // it has read everything. Its answer says more than the failed write.
  if (result != RESULT_OK && readResult != RESULT_OK) {
    error = writeError;
    return result;
  }

  if (readResult != RESULT_OK)
    return readResult;

  // Success for a part of the request is no success of the request.
  if (result != RESULT_OK && response.status / 100 == 2) {
    response = Response();
    response.wasSent = true;
    error = writeError;
    return result;
  }

  // The response is complete, whatever happens to the connection now.
  std::string ignored;
  stream->close(std::min(deadline, Clock::now() + std::chrono::seconds(1)),
                ignored);
  error.clear();
  return RESULT_OK;
}

Result post(const URL &url, const std::string &contentType,
            const util::Bytes &body, double timeoutSeconds,
            Response &response, std::string &error, Connector *connector) {
  Request request;
  request.method = "POST";
  request.url = url;
  request.headers.push_back(Header());
  request.headers.back().name = "Content-Type";
  request.headers.back().value = contentType;
  request.body = body;
  return send(request, connector,
              Clock::now() + std::chrono::milliseconds(
                                 static_cast<int64_t>(timeoutSeconds * 1000)),
              response, error);
}

} // namespace http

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

// The test of a TLS backend, see probe.h. Prints the version of the library and
// exits with 0, or prints what does not work and exits with 1.

#include "common/tls/probe/probe.h"

#include <algorithm>
#include <cstdio>

#include "common/tls/probe/certificates.h"

namespace tls {
namespace probe {

namespace {

const char *const Host = "probe.example";

// The connection to a server in memory. Without data, it looks closed.
class MemoryTransport : public Transport {
public:
  MemoryTransport(Server *server, std::string &sent)
      : server(server), sent(sent) {}

protected:
  http::Result sendData(const char *data, size_t size,
                        http::Clock::time_point, std::string &) override {
    sent.append(data, size);

    if (server)
      server->input.append(data, size);

    return http::RESULT_OK;
  }

  http::Result receiveData(char *buffer, size_t size, size_t &count,
                           http::Clock::time_point, std::string &) override {
    count = 0;

    if (!server)
      return http::RESULT_OK;

    server->run();
    count = std::min(size, server->output.size());
    std::copy(server->output.begin(),
              server->output.begin() + static_cast<ptrdiff_t>(count), buffer);
    server->output.erase(0, count);
    return http::RESULT_OK;
  }

private:
  Server *const server;
  std::string &sent;
};

struct Client {
  // Connects to the server, or to one that says nothing if it is null.
  Client(Server *server, const std::string &host, const char *roots)
      : deadline(http::Clock::now() + std::chrono::seconds(60)) {
    Trust trust;
    trust.roots = std::string("a comment\n") + roots;
    result = getBackend().connect(
        std::unique_ptr<Transport>(new MemoryTransport(server, sent)), host,
        trust, deadline, stream, error);
  }

  // Reads 'size' bytes.
  std::string read(size_t size) {
    std::string data;

    while (data.size() < size) {
      std::string buffer(size - data.size(), '\0');
      size_t count = 0;
      result = stream->read(&buffer[0], buffer.size(), count, deadline, error);

      if (result != http::RESULT_OK || count == 0)
        break;

      data.append(buffer, 0, count);
    }

    return data;
  }

  const http::Clock::time_point deadline;
  std::string sent;
  std::unique_ptr<http::Stream> stream;
  http::Result result;
  std::string error;
};

// Returns what does not work, or "".
std::string check() {
  std::string error;

  if (!checkLibraryVersion(error))
    return error;

  {
    // Also with a library that has no server: the start of the handshake.
    Client client(nullptr, Host, Root);

    if (client.sent.empty() || client.result != http::RESULT_CUT_OFF)
      return "the handshake does not start: " + client.error;
  }

  std::unique_ptr<Server> server = makeServer();

  if (!server)
    return std::string();

  {
    // More than one record.
    const std::string request(40000, 'q'), answer(50000, 'a');
    Client client(server.get(), Host, Root);

    if (client.result != http::RESULT_OK)
      return "the handshake failed: " + client.error;

    if (client.stream->write(request.data(), request.size(), client.deadline,
                             client.error) != http::RESULT_OK)
      return "cannot send data: " + client.error;

    server->run();
    server->write(answer);

    if (server->received != request || client.read(answer.size()) != answer)
      return "data was changed or lost: " + client.error;

    server->close();

    if (!client.read(1).empty() || client.result != http::RESULT_OK)
      return "the end of the data was not found: " + client.error;

    if (client.stream->close(client.deadline, client.error) !=
        http::RESULT_OK)
      return "cannot end the connection: " + client.error;
  }

  server = makeServer();
  {
    Client client(server.get(), Host, Root);

    if (client.result != http::RESULT_OK || !client.read(1).empty() ||
        client.result != http::RESULT_CUT_OFF)
      return "a connection that was cut off was not noticed";
  }

  server = makeServer();

  if (Client(server.get(), "other.example", Root).result !=
      http::RESULT_UNTRUSTED)
    return "a certificate for another host was accepted";

  server = makeServer();

  if (Client(server.get(), Host, OtherRoot).result != http::RESULT_UNTRUSTED)
    return "a certificate of an unknown root was accepted";

  return std::string();
}

} // unnamed namespace

} // namespace probe
} // namespace tls

int main() {
  const std::string problem = tls::probe::check();
  std::puts(problem.empty()
                ? tls::probe::getBackend().getLibraryVersion().c_str()
                : problem.c_str());
  return problem.empty() ? 0 : 1;
}

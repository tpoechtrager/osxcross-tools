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


#include "common/base/platform/net.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <vector>

#include "test-framework/test.h"

namespace {

// A listening socket on the loopback interface.
struct Listener {
  explicit Listener(int backlog) : fd(::socket(AF_INET, SOCK_STREAM, 0)) {
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    REQUIRE(fd >= 0);
    REQUIRE(!bind(fd, reinterpret_cast<sockaddr *>(&address), size));
    REQUIRE(!listen(fd, backlog));
    REQUIRE(!getsockname(fd, reinterpret_cast<sockaddr *>(&address), &size));
  }

  ~Listener() {
    for (int client : clients)
      close(client);

    close(fd);
  }

  // Connects until the queue is full and no answer comes any more. False if
  // the system does not behave so.
  bool fill() {
    for (int i = 0; i < 8; ++i) {
      const int client = ::socket(AF_INET, SOCK_STREAM, 0);
      REQUIRE(client >= 0);
      clients.push_back(client);
      fcntl(client, F_SETFL, O_NONBLOCK);
      connect(client, reinterpret_cast<sockaddr *>(&address), sizeof(address));
      pollfd entry = {client, POLLOUT, 0};

      if (poll(&entry, 1, 200) == 0)
        return true;
    }

    return false;
  }

  addrinfo entry(addrinfo *next) {
    addrinfo info;
    memset(&info, 0, sizeof(info));
    info.ai_family = AF_INET;
    info.ai_socktype = SOCK_STREAM;
    info.ai_addr = reinterpret_cast<sockaddr *>(&address);
    info.ai_addrlen = sizeof(address);
    info.ai_next = next;
    return info;
  }

  int fd;
  sockaddr_in address;
  std::vector<int> clients;
};

} // unnamed namespace

TEST("an address that does not answer leaves time for the next one") {
  Listener silent(0), answering(4);

  if (!silent.fill())
    SKIP("a full queue does not drop connections here");

  addrinfo second = answering.entry(nullptr);
  const addrinfo first = silent.entry(&second);
  platform::Connection connection;
  std::string error;
  const auto start = std::chrono::steady_clock::now();
  CHECK(platform::connectAddresses("test", &first, 2000, connection, error) ==
        platform::IO_OK);
  CHECK(std::chrono::steady_clock::now() - start <
        std::chrono::milliseconds(1900));

  // Without another address, the time is over.
  const addrinfo alone = silent.entry(nullptr);
  platform::Connection none;
  CHECK(platform::connectAddresses("test", &alone, 300, none, error) ==
        platform::IO_TIMED_OUT);
  CHECK_EQ(error, "test: connection timed out");
}

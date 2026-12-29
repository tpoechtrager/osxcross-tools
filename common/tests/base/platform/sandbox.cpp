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

// Running a program that is not trusted (base/platform/sandbox.h). Each thing
// that the sandbox stops is also tried without it, so that a test cannot pass
// because the attempt itself is wrong.

#include <csignal>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "common/base/platform/process.h"
#include "common/base/platform/sandbox.h"
#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Result {
  int exitCode;
  std::string output;
};

// The directories of a test: 'open' is visible, 'home' is not.
std::string openDir() { return util::getRealPath(ut::tmpDir()) + "/open"; }
std::string homeDir() { return util::getRealPath(ut::tmpDir()) + "/home"; }

void prepare() {
  std::string reason;

  if (!platform::isSandboxAvailable(reason))
    SKIP("no sandbox: " + reason);

  REQUIRE(util::makeDirectories(openDir()));
  REQUIRE(util::makeDirectories(homeDir()));
  REQUIRE(ut::writeFile(homeDir() + "/marker", "marker-text"));
}

platform::Sandbox getSandbox() {
  platform::Sandbox sandbox;
  sandbox.readOnly = {openDir()};
  sandbox.hidden = {homeDir()};
  sandbox.environment = {"PATH=/usr/bin:/bin"};
  sandbox.dir = openDir();
  return sandbox;
}

Result runDirectly(const std::string &script) {
  Result result;
  REQUIRE(platform::captureOutput({"/bin/sh", "-c", script}, result.output,
                                  result.exitCode));
  return result;
}

// The output goes through a descriptor, which is also how SwiftPM gets the
// result of a manifest.
Result runConfined(const std::string &script,
                   platform::Sandbox sandbox = getSandbox()) {
  Result result;
  const std::string path = ut::tmpDir() + "/output";
  const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
  REQUIRE(fd >= 0);
  sandbox.descriptor = fd;
  std::string error;
  const bool ran = platform::runInSandbox(
      {"/bin/sh", "-c",
       "exec >&" + std::to_string(fd) + " 2>/dev/null; " + script},
      sandbox, result.exitCode, error);
  close(fd);
  CHECK_EQ(error, "");
  REQUIRE(ran);
  util::Bytes data;
  REQUIRE(util::readFile(path, data));
  result.output.assign(data.begin(), data.end());
  return result;
}

bool havePerl() { return util::isExecutable("/usr/bin/perl"); }

int listenOn(const sockaddr *address, socklen_t size) {
  const int fd = socket(address->sa_family, SOCK_STREAM, 0);
  REQUIRE(fd >= 0);
  // macOS has no SOCK_CLOEXEC.
  REQUIRE(fcntl(fd, F_SETFD, FD_CLOEXEC) == 0);
  REQUIRE(bind(fd, address, size) == 0);
  REQUIRE(listen(fd, 4) == 0);
  return fd;
}

} // unnamed namespace

TEST("a program in the sandbox sees what it is given") {
  prepare();
  REQUIRE(ut::writeFile(openDir() + "/file", "content"));
  const Result result = runConfined("cat file; pwd; exit 7");
  CHECK_EQ(result.output, "content" + openDir() + "\n");
  CHECK_EQ(result.exitCode, 7);
  CHECK_EQ(runConfined("kill -9 $$").exitCode, 128 + SIGKILL);

  platform::Sandbox sandbox = getSandbox();
  REQUIRE(util::makeDirectories(openDir() + "/out"));
  sandbox.writable = {openDir() + "/out"};
  CHECK_EQ(runConfined("echo x > out/new", sandbox).exitCode, 0);
  CHECK(util::isRegularFile(openDir() + "/out/new"));
}

TEST("files outside cannot be read, also not through a link") {
  prepare();
  const std::string marker = homeDir() + "/marker";
  REQUIRE(util::makeSymlink(marker, openDir() + "/link"));

  for (const std::string &path : {marker, openDir() + "/link"}) {
    CHECK_EQ(runDirectly("cat " + path).output, "marker-text");
    const Result confined = runConfined("cat " + path);
    CHECK_EQ(confined.output, "");
    CHECK(confined.exitCode != 0);
  }

  // Not even their names.
  CHECK_CONTAINS(runDirectly("ls " + homeDir()).output, "marker");
  CHECK_EQ(runConfined("ls " + homeDir()).output, "");
}

TEST("nothing outside can be written") {
  prepare();

  for (const std::string &dir : {homeDir(), openDir(), std::string("/tmp")}) {
    const std::string path = dir + "/written-" + std::to_string(getpid());
    runConfined("echo x > " + path);
    CHECK(!util::pathExists(path));
    CHECK_EQ(runDirectly("echo x > " + path).exitCode, 0);
    CHECK(util::pathExists(path));
    runConfined("rm -f " + path);
    CHECK(util::pathExists(path));
    REQUIRE(unlink(path.c_str()) == 0);
  }

  REQUIRE(ut::writeFile(openDir() + "/mode", "", 0600));
  CHECK(runConfined("chmod 644 mode").exitCode != 0);
  CHECK(runConfined("echo x > /usr/bin/x || echo x > /x").exitCode != 0);
}

TEST("the network and sockets of other programs cannot be reached") {
  prepare();

  if (!havePerl())
    SKIP("needs perl");

  sockaddr_in address;
  memset(&address, 0, sizeof(address));
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int tcp =
      listenOn(reinterpret_cast<sockaddr *>(&address), sizeof(address));
  socklen_t size = sizeof(address);
  REQUIRE(getsockname(tcp, reinterpret_cast<sockaddr *>(&address), &size) ==
          0);

  // In a directory that is not visible, and one with an abstract name. The
  // path of a socket is short, so it is not in the directory of the test.
  sockaddr_un local;
  memset(&local, 0, sizeof(local));
  local.sun_family = AF_UNIX;
  const std::string path =
      "/tmp/sandbox-test-" + std::to_string(getpid()) + ".socket";
  memcpy(local.sun_path, path.c_str(), path.size());
  const int named =
      listenOn(reinterpret_cast<sockaddr *>(&local), sizeof(local));

  memset(&local, 0, sizeof(local));
  local.sun_family = AF_UNIX;
  const std::string name = "sandbox-test-" + std::to_string(getpid());
  memcpy(local.sun_path + 1, name.c_str(), name.size());
  const int abstract =
      listenOn(reinterpret_cast<sockaddr *>(&local), sizeof(local));

  const std::string use = "perl -e 'use Socket; ";
  const std::vector<std::string> attempts = {
      use + "socket(S, PF_INET, SOCK_STREAM, 0) or exit 1; connect(S, "
            "sockaddr_in(" +
          std::to_string(ntohs(address.sin_port)) +
          ", inet_aton(\"127.0.0.1\"))) or exit 2'",
      use + "socket(S, PF_UNIX, SOCK_STREAM, 0) or exit 1; connect(S, "
            "sockaddr_un(\"" + path + "\")) or exit 2'",
      use + "socket(S, PF_UNIX, SOCK_STREAM, 0) or exit 1; connect(S, "
            "pack(\"S a108\", 1, \"\\0" + name + "\")) or exit 2'"};

  for (const std::string &attempt : attempts) {
    CHECK_EQ(runDirectly(attempt).exitCode, 0);
    CHECK_EQ(runConfined(attempt).exitCode, 2);
  }

  // AF_VSOCK, the way to the host of a virtual machine, which a network
  // namespace does not cover.
  CHECK_EQ(runConfined(use + "socket(S, 40, SOCK_STREAM, 0) or exit 1'")
               .exitCode,
           1);
  unlink(path.c_str());
  close(tcp);
  close(named);
  close(abstract);
}

TEST("the environment is not visible, also not that of the caller") {
  prepare();
  ut::ScopedEnv secret("SANDBOX_TEST_SECRET", "secret-value");
  const std::string script =
      "echo \"$SANDBOX_TEST_SECRET\"; cat /proc/[0-9]*/environ";
  CHECK_CONTAINS(runDirectly("echo \"$SANDBOX_TEST_SECRET\"").output,
                 "secret-value");
  const Result result = runConfined(script);
  CHECK_CONTAINS(result.output, "PATH=/usr/bin:/bin");
  CHECK_EQ(result.output.find("secret-value"), std::string::npos);
}

TEST("other processes cannot be seen or signaled") {
  prepare();
  const std::string script =
      "kill -0 " + std::to_string(getpid()) + " 2>/dev/null";
  CHECK_EQ(runDirectly(script).exitCode, 0);
  CHECK(runConfined(script).exitCode != 0);
}

TEST("open descriptors are closed") {
  prepare();
  const int fd = open((homeDir() + "/marker").c_str(), O_RDONLY);
  REQUIRE(fd >= 0);
  const std::string script = "cat <&" + std::to_string(fd);
  CHECK_EQ(runDirectly(script).output, "marker-text");
  REQUIRE(lseek(fd, 0, SEEK_SET) == 0);
  CHECK_EQ(runConfined(script).output, "");
  close(fd);
}

TEST("a background process ends with the program") {
  prepare();
  REQUIRE(util::makeDirectories(openDir() + "/out"));
  platform::Sandbox sandbox = getSandbox();
  sandbox.writable = {openDir() + "/out"};
  const std::string script = "cd " + openDir() +
                             "/out && (trap '' HUP TERM; sleep 1; echo x > "
                             "late) >/dev/null 2>&1 & exit 0";
  CHECK_EQ(runConfined(script, sandbox).exitCode, 0);
  sleep(2);
  CHECK(!util::pathExists(openDir() + "/out/late"));
  CHECK_EQ(runDirectly(script).exitCode, 0);
  sleep(2);
  CHECK(util::pathExists(openDir() + "/out/late"));
}

TEST("no new user namespace can be made") {
  prepare();

  if (!util::isExecutable("/usr/bin/unshare"))
    SKIP("needs unshare");

  CHECK_EQ(runDirectly("unshare -U true").exitCode, 0);
  CHECK(runConfined("unshare -U true").exitCode != 0);
}

TEST("a hidden directory cannot be made visible") {
  prepare();
  platform::Sandbox sandbox = getSandbox();
  int exitCode = 0;
  std::string error;

  for (const std::string &path :
       {homeDir(), util::getDirName(homeDir()), std::string("/")}) {
    sandbox.readOnly = {path};
    CHECK(!platform::runInSandbox({"/bin/true"}, sandbox, exitCode, error));
    CHECK_CONTAINS(error, "a directory that must stay hidden");
  }

  // Through a link.
  REQUIRE(util::makeSymlink(homeDir(), openDir() + "/home"));
  sandbox.readOnly = {openDir() + "/home"};
  CHECK(!platform::runInSandbox({"/bin/true"}, sandbox, exitCode, error));
}

TEST("errors of the sandbox") {
  prepare();
  platform::Sandbox sandbox = getSandbox();
  int exitCode = 0;
  std::string error;
  CHECK(!platform::runInSandbox({"/missing"}, sandbox, exitCode, error));
  CHECK_EQ(error, "cannot run /missing: No such file or directory");
  CHECK(!platform::runInSandbox({"true"}, sandbox, exitCode, error));
  sandbox.readOnly.push_back("/missing");
  CHECK(!platform::runInSandbox({"/bin/true"}, sandbox, exitCode, error));
  CHECK_EQ(error, "cannot find '/missing': No such file or directory");
}

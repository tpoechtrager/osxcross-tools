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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>

#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/package-check.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/timestamps.h"
#include "common/tests/harness/web-server.h"
#include "common/tls/tls.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The messages are those of Apple's pkgbuild on macOS 27 where it has them.

namespace {

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// A directory with a small folder to pack and a scripts folder.
struct Setup {
  Setup() {
    dir = ut::tmpDir() + "/pkgbuild";
    ut::removeAll(dir);
    root = dir + "/root";
    scripts = dir + "/scripts";
    output = dir + "/out.pkg";
    REQUIRE(ut::makeDirs(root + "/opt/tool"));
    REQUIRE(ut::writeFile(root + "/opt/tool/run", "#!/bin/sh\n"));
    REQUIRE(ut::makeSymlink("run", root + "/opt/tool/link"));
    REQUIRE(ut::writeFile(root + "/opt/.DS_Store", "x"));
    REQUIRE(ut::makeDirs(scripts));
    REQUIRE(ut::writeFile(scripts + "/preinstall", "#!/bin/sh\n"));
    REQUIRE(ut::writeFile(scripts + "/.DS_Store", ""));
  }

  // The package that was written, checked for consistency.
  harness::CheckedPackage check() const {
    const std::string bytes = read(output);
    harness::CheckedPackage package;
    CHECK_EQ(harness::checkPackage(
                 std::vector<uint8_t>(bytes.begin(), bytes.end()), "", package),
             "");
    return package;
  }

  std::string dir, root, scripts, output;
};

harness::Result run(std::vector<std::string> args) {
  return harness::runTool(args);
}

std::vector<std::string> names(const harness::CheckedPackage &package) {
  std::vector<std::string> result;

  for (const auto &entry : package.payload)
    result.push_back(entry.first);

  return result;
}

void writeBundle(const std::string &bundle, const std::string &id,
                 const std::string &version) {
  REQUIRE(ut::writeFile(
      bundle + "/Contents/Info.plist",
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>" +
          id + "</string><key>CFBundleShortVersionString</key><string>" +
          version + "</string></dict></plist>\n"));
  REQUIRE(ut::writeFile(bundle + "/Contents/MacOS/x", "x"));
}

std::string readInfo(const harness::CheckedPackage &package) {
  std::string document, error;
  REQUIRE(package::writePackageInfo(package.info, document, error));
  return document;
}

} // unnamed namespace

TEST("--root packs a folder as pkgbuild does") {
  const Setup setup;
  const harness::Result result =
      run({"--root", setup.root, "--identifier", "org.example.t",
           "--scripts", setup.scripts, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out, "pkgbuild: Inferring bundle components from contents "
                       "of " +
                           setup.root +
                           "\npkgbuild: Adding top-level preinstall script\n"
                           "pkgbuild: Wrote package to " +
                           setup.output + "\n");

  const harness::CheckedPackage package = setup.check();
  CHECK(package.members == std::vector<std::string>(
                               {"Bom", "Payload", "Scripts", "PackageInfo"}));
  CHECK(names(package) == std::vector<std::string>(
                              {".", "./opt", "./opt/tool", "./opt/tool/link",
                               "./opt/tool/run"}));
  CHECK_EQ(package.info.identifier, "org.example.t");
  CHECK_EQ(package.info.version, "0");
  CHECK(!package.info.hasInstallLocation);
  CHECK_EQ(package.info.generatorVersion, "osxcross-tools pkgbuild");
  CHECK(package.scripts ==
        std::vector<std::string>({".", "./.DS_Store", "./preinstall"}));
  CHECK_EQ(package.payload.at("./opt/tool/run").uid, 0u);
}

TEST("options of pkgbuild change the PackageInfo, the owner and the filter") {
  const Setup setup;
  const harness::Result result = run(
      {"--root", setup.root, "--identifier=org.example.t", "--version",
       "1.2", "--install-location", "/usr/local", "--ownership", "preserve",
       "--filter", "/link$", "--quiet", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");
  const harness::CheckedPackage package = setup.check();
  CHECK_EQ(package.info.version, "1.2");
  CHECK_EQ(package.info.installLocation, "/usr/local");
  // A filter of one's own replaces the default ones.
  CHECK(names(package) == std::vector<std::string>(
                              {".", "./opt", "./opt/.DS_Store", "./opt/tool",
                               "./opt/tool/run"}));
  CHECK_EQ(package.payload.at("./opt/tool/run").uid,
           static_cast<uint32_t>(getuid()));
}

TEST("--nopayload makes a package of scripts, or of nothing") {
  const Setup setup;
  harness::Result result =
      run({"--nopayload", "--identifier", "org.example.t", "--scripts",
           setup.scripts, setup.output});
  CHECK_EQ(result.status, 0);
  harness::CheckedPackage package = setup.check();
  CHECK(package.members ==
        std::vector<std::string>({"Scripts", "PackageInfo"}));
  CHECK(!package.info.hasPayload);

  result = run({"--nopayload", "--root", "/nowhere", "--identifier", "a",
                setup.output});
  CHECK_EQ(result.status, 0);
  package = setup.check();
  CHECK(package.members == std::vector<std::string>({"PackageInfo"}));
}

TEST("--large-payload makes a LargeSegmentedPayload") {
  const Setup setup;
  const std::string message =
      "pkgbuild: In order to use [--large-payload], you must specify "
      "[--min-os-version] where the version is 12.0 or later.\n";

  for (const std::vector<std::string> &old :
       {std::vector<std::string>(),
        std::vector<std::string>({"--min-os-version", "11.6"})}) {
    std::vector<std::string> args = {"--large-payload", "--root", setup.root,
                                     setup.output};
    args.insert(args.begin(), old.begin(), old.end());
    harness::Result result = run(args);
    CHECK_EQ(result.status, 64);
    CHECK_EQ(result.err, message);
    args.insert(args.begin(), "--analyze");
    result = run(args);
    CHECK_EQ(result.status, 64);
    CHECK_EQ(result.err, message);
  }

  harness::Result result =
      run({"--large-payload", "--min-os-version", "12.0", "--root", setup.root,
           "--identifier", "a", setup.output});
  CHECK_EQ(result.status, 0);
  harness::CheckedPackage package = setup.check();
  CHECK(package.members == std::vector<std::string>(
                               {"Bom", "LargeSegmentedPayload",
                                "PackageInfo"}));
  CHECK(package.info.largeSegmented);
  CHECK(package.info.hasPayload);
  CHECK_EQ(package.info.minimumSystemVersion, "12.0");
  CHECK(package.payload.count("./opt/tool/run") == 1);

  result = run({"--large-payload", "--min-os-version", "12.0", "--nopayload",
                "--identifier", "a", setup.output});
  CHECK_EQ(result.status, 0);
  package = setup.check();
  CHECK(package.members == std::vector<std::string>({"PackageInfo"}));
  CHECK(package.info.largeSegmented);
  CHECK(!package.info.hasPayload);
}

TEST("SOURCE_DATE_EPOCH makes the package reproducible") {
  const Setup setup;
  setenv("SOURCE_DATE_EPOCH", "1000000000", 1);
  const std::vector<std::string> args = {
      "--root", setup.root, "--scripts", setup.scripts, "--identifier", "a",
      "--quiet", setup.output};
  CHECK_EQ(run(args).status, 0);
  const std::string first = read(setup.output);
  const harness::CheckedPackage package = setup.check();
  CHECK_EQ(package.payload.at("./opt/tool/run").mtime, 1000000000u);
  // The times of the files do not matter when they are later.
  REQUIRE(ut::writeFile(setup.root + "/opt/tool/run", "#!/bin/sh\n"));
  CHECK_EQ(run(args).status, 0);
  CHECK(read(setup.output) == first);
  unsetenv("SOURCE_DATE_EPOCH");
}

TEST("real \"._\" files and sockets are left out with a warning") {
  const Setup setup;
  REQUIRE(ut::writeFile(setup.root + "/opt/._tool", "x"));
  const harness::Result result =
      run({"--root", setup.root, "--identifier", "a", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "pkgbuild: warning: 'opt/._tool' is not packed");
  CHECK(setup.check().payload.count("./opt/._tool") == 0);

  REQUIRE(mkfifo((setup.root + "/pipe").c_str(), 0600) == 0);
  const harness::Result fifo =
      run({"--root", setup.root, "--identifier", "a", setup.output});
  CHECK_EQ(fifo.status, 1);
  CHECK_CONTAINS(fifo.err, "'pipe' is a FIFO or device");
}

TEST("usage errors of pkgbuild") {
  const Setup setup;
  harness::Result result = run({});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Usage: pkgbuild");

  result = run({"--identifier", "a", setup.output, "second"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Usage: pkgbuild");

  result = run({"--unknown", setup.output});
  CHECK_EQ(result.err.substr(0, 41),
           "pkgbuild: unrecognized option `--unknown'");

  result = run({"--identifier", "a", setup.output});
  CHECK_EQ(result.err, "pkgbuild: error: One of --root or --component is "
                       "required to specify package contents.\n");

  result = run({"--root", setup.root, setup.output});
  CHECK_EQ(result.err,
           "pkgbuild: error: No package identifier specified and not exactly "
           "one component to derive it from.\n");

  result = run({"--ownership", "bad", setup.output});
  CHECK_CONTAINS(result.err, "value \"bad\" invalid for --ownership");

  result = run({"--root", setup.dir + "/none", "--identifier", "a",
                setup.output});
  CHECK_CONTAINS(result.err, "Specified root path \"" + setup.dir +
                                 "/none\" does not exist.");

  result = run({"--root", setup.root, "--identifier", "a", "--filter", "(",
                setup.output});
  CHECK_CONTAINS(result.err, "Bad --filter expression \"(\".");

  CHECK(access(setup.output.c_str(), F_OK) != 0);
}

TEST("an output that cannot be used is refused") {
  const Setup setup;
  const std::vector<std::string> args = {"--root", setup.root, "--identifier",
                                         "a"};
  const auto to = [&](const std::string &output) {
    std::vector<std::string> all = args;
    all.push_back(output);
    return run(all);
  };

  CHECK_CONTAINS(to(setup.dir).err, "is a directory");
  CHECK_CONTAINS(to(setup.dir + "/no/a.pkg").err,
                 "does not exist for writing \"a.pkg\".");
  CHECK_CONTAINS(to(setup.root + "/opt/a.pkg").err,
                 "cannot be written into the packed root folder");
  REQUIRE(ut::writeFile(setup.output, "old"));
  REQUIRE(ut::makeSymlink(setup.output, setup.dir + "/link.pkg"));
  CHECK_CONTAINS(to(setup.dir + "/link.pkg").err, "is a symbolic link");
  CHECK_EQ(read(setup.output), "old");

  // A failure leaves the old package.
  REQUIRE(chmod((setup.root + "/opt/tool/run").c_str(), 0) == 0);

  if (getuid() != 0) {
    CHECK_EQ(to(setup.output).status, 1);
    CHECK_EQ(read(setup.output), "old");
  }

  REQUIRE(chmod((setup.root + "/opt/tool/run").c_str(), 0644) == 0);
  CHECK_EQ(to(setup.output).status, 0);
  setup.check();
}

TEST("--root lists its bundles, and a component property list changes them") {
  const Setup setup;
  writeBundle(setup.root + "/A.app", "a.app", "2.1");
  writeBundle(setup.root + "/A.app/Contents/PlugIns/P.plugin", "a.plugin",
              "1");
  harness::Result result =
      run({"--root", setup.root, "--identifier", "i", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "pkgbuild: Adding component at A.app\n"
                 "pkgbuild: Adding component at A.app/Contents/PlugIns/"
                 "P.plugin\n");
  std::string info = readInfo(setup.check());
  CHECK_CONTAINS(info, "version=\"0\"");
  CHECK_CONTAINS(info, "<bundle path=\"./A.app\" id=\"a.app\" "
                       "CFBundleShortVersionString=\"2.1\"/>");
  CHECK_CONTAINS(info, "<upgrade-bundle>\n        <bundle id=\"a.app\"/>\n"
                       "    </upgrade-bundle>");

  const std::string list = setup.dir + "/c.plist";
  result = run({"--analyze", "--root", setup.root, list});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Writing new component property list to " + list);
  CHECK_CONTAINS(read(list), "<key>ChildBundles</key>");

  REQUIRE(ut::writeFile(
      list, "<plist version=\"1.0\"><array><dict>"
            "<key>RootRelativeBundlePath</key><string>A.app</string>"
            "<key>BundlePreInstallScriptPath</key><string>preinstall</string>"
            "</dict></array></plist>\n"));
  const std::vector<std::string> args = {
      "--root", setup.root, "--component-plist", list, "--identifier", "i",
      setup.output};
  result = run(args);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "of the component a.app needs a scripts folder");
  std::vector<std::string> withScripts = args;
  withScripts.insert(withScripts.begin(), {"--scripts", setup.scripts});
  result = run(withScripts);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Reading components from " + list);
  info = readInfo(setup.check());
  CHECK_CONTAINS(info, "component-id=\"a.app\" timeout=\"21600\"");
  CHECK_CONTAINS(info, "<upgrade-bundle/>");
}

TEST("--component packs bundles, and one gives identifier and version") {
  const Setup setup;
  const std::string one = setup.dir + "/apps/One.app";
  const std::string two = setup.dir + "/apps/sub/Two.app";
  writeBundle(one, "o.one", "1.2.3.4");
  writeBundle(two, "o.two", "3");
  REQUIRE(ut::writeFile(setup.dir + "/apps/other", "x"));

  harness::Result result = run({"--component", one, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "pkgbuild: Inferred install-location of ");
  harness::CheckedPackage package = setup.check();
  CHECK_EQ(package.info.identifier, "o.one");
  CHECK_EQ(package.info.version, "1.2.3");
  CHECK_EQ(package.info.installLocation.substr(
               package.info.installLocation.size() - 5),
           "/apps");
  CHECK_EQ(package.payload.count("./other"), 0u);
  CHECK_EQ(package.info.numberOfFiles, 5u);

  result = run({"--component", one, "--identifier", "i", setup.output});
  CHECK_EQ(setup.check().info.version, "0");
  // A given version counts, also with the identifier of the bundle.
  result = run({"--component", one, "--version", "7", setup.output});
  CHECK_EQ(setup.check().info.version, "7");

  result = run({"--component", one, "--component", two, setup.output});
  CHECK_CONTAINS(result.err, "No package identifier specified");
  result = run({"--component", two, "--component", one, "--identifier", "i",
                "--install-location", "/Applications", setup.output});
  CHECK_EQ(result.status, 0);
  package = setup.check();
  CHECK_EQ(package.info.installLocation, "/Applications");
  REQUIRE(package.info.bundles.size() == 2);
  CHECK_EQ(package.info.bundles[0].path, "./One.app");
  CHECK_EQ(package.info.bundles[1].path, "./sub/Two.app");
  CHECK_EQ(package.payload.count("./sub/Two.app/Contents/MacOS/x"), 1u);

  result = run({"--component", setup.dir + "/apps", setup.output});
  CHECK_CONTAINS(result.err, "is not a valid bundle component");
  result = run({"--component", setup.dir + "/None.app", setup.output});
  CHECK_CONTAINS(result.err, "does not exist");
  result = run({"--component", one, "--root", setup.root, setup.output});
  CHECK_CONTAINS(result.err, "--root and --component cannot be used together.");
  result = run({"--component", one, one + "/a.pkg"});
  CHECK_CONTAINS(result.err, "cannot be written into a packed component");
}

TEST("--compression latest gives pbzx from 10.10 on") {
  const Setup setup;
  const auto pack = [&](std::vector<std::string> extra) {
    std::vector<std::string> args = {"--root", setup.root, "--identifier",
                                     "i", setup.output};
    args.insert(args.begin(), extra.begin(), extra.end());
    return run(args);
  };
  const auto payloadStart = [&]() {
    const std::string bytes = read(setup.output);
    return bytes.find("pbzx") == std::string::npos ? "gzip" : "pbzx";
  };
  const struct {
    const char *version;
    const char *payload;
  } cases[] = {{"10.9", "gzip"},  {"10.10", "pbzx"}, {"11", "pbzx"},
               {"26.4", "pbzx"},  {" 12.0", "gzip"}};

  for (const auto &test : cases) {
    ut::Context context(test.version);
    CHECK_EQ(pack({"--compression", "latest", "--min-os-version",
                   test.version})
                 .status,
             0);
    CHECK_EQ(payloadStart(), std::string(test.payload));
    CHECK_EQ(setup.check().info.minimumSystemVersion, test.version);
  }

  CHECK_EQ(pack({"--min-os-version", "12.0"}).status, 0);
  CHECK_EQ(payloadStart(), std::string("gzip"));
  CHECK_EQ(pack({"--compression", "legacy"}).status, 0);

  harness::Result result = pack({"--compression", "latest"});
  CHECK_EQ(result.status, 64);
  CHECK_CONTAINS(result.err, "you must specify [--min-os-version]");
  result = pack({"--compression", "max"});
  CHECK_EQ(result.status, 64);
  CHECK_EQ(result.err, "pkgbuild: Unknown argument to --compression.\n");

  for (const char *version : {"9", "0", "abc", "12.x", ""}) {
    ut::Context context(version);
    result = pack({"--min-os-version", version});
    CHECK_EQ(result.status, 64);
    CHECK_CONTAINS(result.err, "--min-os-version is invalid");
  }
}

TEST("--prior gives identifier, location and the next version") {
  const Setup setup;
  const std::string prior = setup.dir + "/prior.pkg";
  const std::string bundle = setup.dir + "/A.app";
  writeBundle(bundle, "o.bundle", "4");
  CHECK_EQ(run({"--root", setup.root, "--identifier", "o.prior", "--version",
                "2.5.0", "--install-location", "/opt/p", prior})
               .status,
           0);

  harness::Result result =
      run({"--component", bundle, "--prior", prior, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "pkgbuild: Set package identifier to o.prior from prior "
                 "package\n"
                 "pkgbuild: Set package version to 3 by incrementing prior "
                 "package version\n"
                 "pkgbuild: Set install location to /opt/p from prior "
                 "package\n");
  harness::CheckedPackage package = setup.check();
  CHECK_EQ(package.info.identifier, "o.prior");
  CHECK_EQ(package.info.version, "3");
  CHECK_EQ(package.info.installLocation, "/opt/p");

  result = run({"--root", setup.root, "--identifier", "i", "--version", "9",
                "--install-location", "/x", "--prior", prior, setup.output});
  package = setup.check();
  CHECK_EQ(package.info.identifier, "i");
  CHECK_EQ(package.info.version, "9");
  CHECK_EQ(package.info.installLocation, "/x");

  const struct {
    const char *version;
    const char *next;
  } cases[] = {{"abc", "1"}, {"10abc", "11"}, {"-3", "-2"},
               {"9999999999", "1410065408"}};

  for (const auto &test : cases) {
    ut::Context context(test.version);
    run({"--root", setup.root, "--identifier", "a", "--version", test.version,
         prior});
    run({"--root", setup.root, "--prior", prior, setup.output});
    CHECK_EQ(setup.check().info.version, test.next);
  }

  result = run({"--root", setup.root, "--prior", setup.root + "/opt/tool/run",
                setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Could not load prior package at \"");
}

TEST("--sign signs the package with an installer identity") {
  const Setup setup;
  const std::string pki = harness::makeApplePKI();
  const std::string keychain = setup.dir + "/keychain";
  REQUIRE(ut::makeDirs(keychain));
  REQUIRE(ut::writeFile(keychain + "/installer.pem",
                        read(pki + "/developer-id-installer-identity.pem")));
  setenv("SOURCE_DATE_EPOCH", "1700000000", 1);
  const std::vector<std::string> args = {
      "--root", setup.root, "--identifier", "a", "--keychain", keychain,
      "--sign", "Installer", "--timestamp=none", setup.output};
  harness::Result result = run(args);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "pkgbuild: Signing package with identity \"Developer ID "
                 "Installer");
  const std::string first = read(setup.output);
  setup.check();
  CHECK_EQ(run(args).status, 0);
  CHECK(read(setup.output) == first);
  unsetenv("SOURCE_DATE_EPOCH");

  const util::Bytes data = util::toBytes(first);
  const archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  x509::KeyFile root;
  REQUIRE(x509::readKeyFile(util::toBytes(read(pki + "/root.pem")), "", root,
                            error) == x509::PKCS12_OK);
  archive::XarSignatureDetail detail;
  const archive::XarTrust trust = archive::getInstallerTrust(
      static_cast<int64_t>(time(nullptr)), {root.certificates.front().der});
  CHECK_EQ(int(archive::inspectXarSignature(reader, trust, detail, error)),
           int(archive::XAR_SIGNATURE_VALID));

  result = run({"--root", setup.root, "--identifier", "a", "--keychain",
                keychain, "--sign", "Nobody", setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Could not find appropriate signing identity");
  result = run({"--root", setup.root, "--identifier", "a", "--keychain",
                keychain, "--sign", "Installer",
                "--timestamp=ftp://example.com/", setup.output});
  CHECK_EQ(result.err,
           "pkgbuild: error: Only HTTP timestamp URLs are supported.\n");
  // Without --sign, the options of the signature are ignored.
  CHECK_EQ(run({"--root", setup.root, "--identifier", "a", "--timestamp",
                "--cert", "x", "--keychain", "/nowhere", setup.output})
               .status,
           0);
}

TEST("a time-stamp service of the user, with http and https") {
  const std::string openssl = harness::requireOpenSSL();
  const Setup setup;
  const std::string pki = harness::makeApplePKI();
  const std::string keychain = setup.dir + "/keychain";
  REQUIRE(ut::makeDirs(keychain));
  REQUIRE(ut::writeFile(keychain + "/installer.pem",
                        read(pki + "/developer-id-installer-identity.pem")));
  const std::string tsa = harness::makeTestTSA();
  const auto sign = [&](const std::string &url) {
    unlink(setup.output.c_str());
    return run({"--root", setup.root, "--identifier", "a", "--keychain",
                keychain, "--sign", "Installer", "--timestamp=" + url,
                setup.output});
  };
  const auto hasTimestamp = [&]() {
    const util::Bytes data = util::toBytes(read(setup.output));
    const archive::MemorySource source(data);
    archive::XarReader reader;
    archive::XarSignatureDetail detail;
    std::string error;
    REQUIRE(reader.open(source, error));
    archive::inspectXarSignature(
        reader,
        archive::getInstallerTrust(static_cast<int64_t>(time(nullptr)), {}),
        detail, error);
    return detail.cmsValid && detail.timestamp != 0;
  };

  {
    harness::TestTSAServer server(tsa, "reply");
    CHECK_EQ(sign(server.getURL()).status, 0);
    CHECK(hasTimestamp());
  }

  if (tls::getBackends().empty())
    SKIP("built without TLS");

  const std::string web = harness::makeWebPKI();
  const std::string mode = "tsa:" + tsa + ":" + openssl;
  ut::ScopedEnv proxy("https_proxy", nullptr);
  ut::ScopedEnv upperProxy("HTTPS_PROXY", nullptr);
  harness::WebServer server(mode, web + "/good.pem");

  {
    ut::ScopedEnv roots("SSL_CERT_FILE", (web + "/other-ca.pem").c_str());
    const harness::Result result = sign(server.getURL("/ts"));
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "the certificate of the server is not valid");
    CHECK(!ut::pathExists(setup.output));
  }

  ut::ScopedEnv roots("SSL_CERT_FILE", (web + "/ca.pem").c_str());
  CHECK_EQ(sign(server.getURL("/ts")).status, 0);
  CHECK(hasTimestamp());
  CHECK_CONTAINS(server.getRequest(), "POST /ts HTTP/1.1\n");
}

TEST("the output must not replace a file that is read, and the signing files "
     "are not packed") {
  const Setup setup;
  const std::string pki = harness::makeApplePKI();
  const std::string keychain = setup.dir + "/keychain";
  const std::string identity = keychain + "/installer.pem";
  REQUIRE(ut::makeDirs(keychain));
  REQUIRE(ut::writeFile(
      identity, read(pki + "/developer-id-installer-identity.pem")));
  const std::string before = read(identity);

  harness::Result result =
      run({"--root", setup.root, "--identifier", "a", "--keychain", keychain,
           "--sign", "Installer", "--timestamp=none", identity});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is the input");
  CHECK(read(identity) == before);

  const std::string prior = setup.dir + "/prior.pkg";
  CHECK_EQ(run({"--nopayload", "--identifier", "a", prior}).status, 0);
  result = run({"--nopayload", "--prior", prior, prior});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is the input");

  // A copy of the identity in the packed folder, and the keychain itself.
  REQUIRE(link(identity.c_str(), (setup.root + "/opt/key.pem").c_str()) == 0);

  for (const std::string &folder : {setup.root, setup.dir}) {
    ut::Context context(folder);
    result = run({"--root", folder, "--identifier", "a", "--keychain",
                  keychain, "--sign", "Installer", "--timestamp=none",
                  ut::tmpDir() + "/signed.pkg"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "is read to sign the package");
  }

  REQUIRE(link(identity.c_str(), (setup.scripts + "/key.pem").c_str()) == 0);
  REQUIRE(unlink((setup.root + "/opt/key.pem").c_str()) == 0);
  result = run({"--root", setup.root, "--scripts", setup.scripts,
                "--identifier", "a", "--keychain", keychain, "--sign",
                "Installer", "--timestamp=none", setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is read to sign the package");

  // The same folder without --sign is packed as usual.
  CHECK_EQ(run({"--root", setup.root, "--scripts", setup.scripts,
                "--identifier", "a", setup.output})
               .status,
           0);
}

TEST("an empty path and a path that XML cannot hold are errors") {
  const Setup setup;
  for (const char *option :
       {"--scripts", "--component-plist", "--prior", "--component"}) {
    ut::Context context(option);
    const harness::Result result =
        run({"--root", setup.root, "--identifier", "a", option, "",
             setup.output});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, std::string(option) + " needs a path.");
  }

  const std::string app = setup.root + "/bad\x01.app/Contents";
  REQUIRE(ut::makeDirs(app));
  REQUIRE(ut::writeFile(app + "/Info.plist",
                        "<plist version=\"1.0\"><dict>"
                        "<key>CFBundleIdentifier</key><string>a</string>"
                        "</dict></plist>\n"));
  const harness::Result result =
      run({"--analyze", "--root", setup.root, setup.dir + "/c.plist"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "cannot be written into a property list");
}

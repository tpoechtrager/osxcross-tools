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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#include <cstdlib>
#include <ctime>

#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
#include "common/formats/package/component-package.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/package-check.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The messages are those of Apple's productbuild on macOS 27 where it has
// them.

namespace {

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

harness::Result run(std::vector<std::string> args) {
  return harness::runTool(args);
}

// Writes a component package with one file.
void writeComponent(const std::string &path, const std::string &identifier,
                    const std::string &version,
                    const std::string &minimum = std::string()) {
  const std::string root = path + "-root";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/a", identifier));
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
  package::ComponentSettings settings;
  settings.info.identifier = identifier;
  settings.info.version = version;
  settings.info.minimumSystemVersion = minimum;
  settings.payload = &tree;
  platform::SignalBlock block;
  package::ComponentPackage component;
  REQUIRE(component.prepare(settings, ut::tmpDir(), block, error));
  archive::XarWriter writer;
  xml::Element toc = archive::makeXarElement("toc");
  uint64_t id = 1;
  component.addTo(writer, toc, id);
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(toc);
  REQUIRE(writer.prepare(xar, "2026-01-02T03:04:05", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  REQUIRE(ut::writeFile(path, std::string(sink.bytes.begin(),
                                          sink.bytes.end())));
}

// A directory with the component packages a.pkg and b.pkg.
struct Setup {
  Setup() {
    dir = ut::tmpDir() + "/productbuild";
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir));
    a = dir + "/a.pkg";
    b = dir + "/b.pkg";
    output = dir + "/product.pkg";
    writeComponent(a, "org.example.a", "1.0");
    writeComponent(b, "org.example.b", "2.5", "12.0");
  }

  std::string dir, a, b, output;
};

// The content of the member 'name' of the archive 'path'.
std::string member(const std::string &path, const std::string &name) {
  const std::string bytes = read(path);
  const archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  const archive::XarFile *file = reader.find(name);
  REQUIRE(file != nullptr);
  compress::MemorySink content;
  REQUIRE(reader.readData(*file, content, error));
  return std::string(content.bytes.begin(), content.bytes.end());
}

// The component 'name' of the product, checked for consistency.
harness::CheckedPackage check(const std::string &path,
                              const std::string &name) {
  const std::string bytes = read(path);
  harness::CheckedPackage package;
  CHECK_EQ(harness::checkPackage(
               std::vector<uint8_t>(bytes.begin(), bytes.end()), name + "/",
               package),
           "");
  return package;
}

} // unnamed namespace

TEST("--package puts packages and their Distribution into a product") {
  const Setup setup;
  const harness::Result result =
      run({"--package", setup.a, "--package", setup.b, "/opt/b",
           "--identifier", "org.example.p", "--version", "3", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out,
           "productbuild: Enforcing a mandated minimum OS version of (12.0) "
           "because a package provided specifies that it requires it.\n"
           "productbuild: Wrote product to " +
               setup.output + "\n");

  CHECK_EQ(check(setup.output, "a.pkg").info.identifier, "org.example.a");
  CHECK_EQ(check(setup.output, "b.pkg").info.identifier, "org.example.b");

  const std::string document = member(setup.output, "Distribution");
  CHECK_CONTAINS(document, "<installer-gui-script minSpecVersion=\"2\">");
  CHECK_CONTAINS(document, "<pkg-ref id=\"org.example.a\">\n"
                           "        <bundle-version/>");
  CHECK_CONTAINS(document, "<os-version min=\"12.0.0\"/>");
  CHECK_CONTAINS(document, "version=\"1.0\" onConclusion=\"none\" "
                           "installKBytes=\"1\" updateKBytes=\"0\">#a.pkg<");
  CHECK_CONTAINS(document, "<choice id=\"org.example.b\" visible=\"false\" "
                           "customLocation=\"/opt/b\">");
  CHECK_CONTAINS(document,
                 "<product id=\"org.example.p\" version=\"3\"/>");
}

TEST("the last operand behind a package is the output") {
  const Setup setup;
  harness::Result result = run({"--package", setup.a, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK(member(setup.output, "Distribution").find("customLocation") ==
        std::string::npos);
  result = run({"--package", setup.a, setup.output, "--quiet"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");
  result = run({"--package", setup.a, "/x", setup.output, "other"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Usage: productbuild");
}

TEST("--synthesize writes a Distribution with the requirements") {
  const Setup setup;
  const std::string requirements = setup.dir + "/requirements.plist";
  REQUIRE(ut::writeFile(
      requirements,
      "<plist version=\"1.0\"><dict><key>os</key><array><string>12</string>"
      "<string>13.0</string></array><key>arch</key><array>"
      "<string>arm64</string></array></dict></plist>\n"));
  const harness::Result result =
      run({"--synthesize", "--product", requirements, "--package", setup.a,
           setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "productbuild: warning: Ignoring invalid minimum OS "
                       "version \"12\"\n");
  CHECK_EQ(result.out, "productbuild: Wrote synthesized distribution to " +
                           setup.output + "\n");
  const std::string document = read(setup.output);
  CHECK_CONTAINS(document, "<pkg-ref id=\"org.example.a\"/>");
  CHECK_CONTAINS(document, "hostArchitectures=\"arm64\"");
  CHECK_CONTAINS(document, "<os-version min=\"13.0\"/>");
  CHECK_CONTAINS(document, "onConclusion=\"none\">a.pkg</pkg-ref>");
}

TEST("inputs and outputs that cannot be used are refused") {
  const Setup setup;
  harness::Result result = run({setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "One of --distribution, --package");

  result = run({"--package", setup.dir + "/none.pkg", setup.output});
  CHECK_CONTAINS(result.err, "Specified package path \"" + setup.dir +
                                 "/none.pkg\" does not exist.");

  REQUIRE(ut::writeFile(setup.dir + "/bad.pkg", "nothing"));
  result = run({"--package", setup.dir + "/bad.pkg", setup.output});
  CHECK_CONTAINS(result.err, "bad.pkg\" is not valid");

  REQUIRE(run({"--package", setup.a, setup.output}).status == 0);
  result = run({"--package", setup.output, setup.dir + "/nested.pkg"});
  CHECK_CONTAINS(result.err,
                 "is a product archive, not a component package.");

  result = run({"--package", setup.a, "--package", setup.a, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "two members of the product have the name");

  result = run({"--package", setup.a, setup.dir});
  CHECK_CONTAINS(result.err, "is a directory");
  const std::string before = read(setup.a);
  result = run({"--package", setup.a, setup.a});
  CHECK_EQ(result.status, 1);
  CHECK(read(setup.a) == before);

  REQUIRE(ut::writeFile(setup.dir + "/bad.plist", "x"));
  result = run({"--product", setup.dir + "/bad.plist", "--package", setup.a,
                setup.output});
  CHECK_CONTAINS(result.err, "Product definition plist \"" + setup.dir +
                                 "/bad.plist\" is not valid.");

  result = run({"--content", setup.dir, setup.output});
  CHECK_CONTAINS(result.err, "--content is not supported yet.");
}

TEST("--sign signs the product with an installer identity") {
  const Setup setup;
  const std::string pki = harness::makeApplePKI();
  const std::string keychain = setup.dir + "/keychain";
  REQUIRE(ut::makeDirs(keychain));
  REQUIRE(ut::writeFile(keychain + "/installer.pem",
                        read(pki + "/developer-id-installer-identity.pem")));
  setenv("SOURCE_DATE_EPOCH", "1700000000", 1);
  const std::vector<std::string> args = {
      "--package", setup.a, "--keychain", keychain, "--sign", "Installer",
      "--timestamp=none", setup.output};
  harness::Result result = run(args);
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "productbuild: Signing product with identity \"Developer ID "
                 "Installer");
  const std::string first = read(setup.output);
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

  result = run({"--package", setup.a, "--keychain", keychain, "--sign",
                "Nobody", setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Could not find appropriate signing identity");
}

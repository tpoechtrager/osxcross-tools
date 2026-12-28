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

#include <unistd.h>

#include <cstdlib>
#include <ctime>

#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
#include "common/formats/package/component-package.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/package-check.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/timestamps.h"
#include "common/tests/harness/web-server.h"
#include "common/tls/tls.h"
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
                    const std::string &minimum = std::string(),
                    bool large = false) {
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
  settings.payloadSettings.largePayload = large;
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

// The folder of an application with a program that is no Mach-O file.
std::string makeApp(const std::string &path, const std::string &identifier,
                    const std::string &minimum = std::string()) {
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path + "/Contents/MacOS"));
  REQUIRE(ut::writeFile(path + "/Contents/MacOS/x", "#!/bin/sh\n"));
  REQUIRE(ut::writeFile(
      path + "/Contents/Info.plist",
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key><string>" +
          identifier +
          "</string><key>CFBundleShortVersionString</key><string>2.5"
          "</string><key>CFBundleName</key><string>Name</string>"
          "<key>CFBundleExecutable</key><string>x</string>" +
          (minimum.empty() ? std::string()
                           : "<key>LSMinimumSystemVersion</key><string>" +
                                 minimum + "</string>") +
          "</dict></plist>\n"));
  return path;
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
               setup.output +
               "\nproductbuild: Supported OS versions: [Min: 12.0.0, Before: "
               "None]\n");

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

  result = run({"--component", setup.dir + "/none.app", setup.output});
  CHECK_CONTAINS(result.err, "none.app\" does not exist or is not a "
                             "directory.");
  result = run({"--component", setup.a + "-root", setup.output});
  CHECK_CONTAINS(result.err, "a.pkg-root\" is not a bundle.");
  result = run({"--root", setup.dir + "/none", setup.output});
  CHECK_CONTAINS(result.err, "Specified root path \"" + setup.dir +
                                 "/none\" does not exist.");
  result = run({"--root", setup.a, setup.output});
  CHECK_CONTAINS(result.err, "a.pkg\" is not a directory.");

  const std::string first = makeApp(setup.dir + "/A.app", "org.example.app");
  const std::string second = makeApp(setup.dir + "/B.app", "org.example.app");
  result = run({"--component", first, "--component", second, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err,
                 "B.app\" has bundle identifier \"org.example.app\", which "
                 "is not unique for this product.");

  result = run({"--component", first, "--component-compression", "latest",
                setup.output});
  CHECK_CONTAINS(result.err, "takes default, legacy, auto or none.");

  result = run({"--plugins", setup.dir, setup.output});
  CHECK_CONTAINS(result.err, "--plugins is not supported yet.");

  result = run({"--content", setup.dir + "/no", setup.output});
  CHECK_CONTAINS(result.err, "Specified root path \"" + setup.dir +
                                 "/no\" does not exist.");
  result = run({"--content", setup.a, setup.output});
  CHECK_CONTAINS(result.err, "\" is not a directory.");
  result = run({"--content", setup.dir, "/x", setup.output});
  CHECK_CONTAINS(result.err, "Usage: productbuild");

  result = run({"--distribution", setup.a, "--large-payload", setup.output});
  CHECK_CONTAINS(result.err,
                 "--distribution cannot be used with --large-payload.");
  result = run({"--synthesize", "--large-payload", "--package", setup.a,
                setup.output});
  CHECK_CONTAINS(result.err,
                 "--synthesize cannot be used with --large-payload.");
}

TEST("--content packs a folder as in-app content, behind packages") {
  const Setup setup;
  const std::string content = setup.dir + "/Data.v2";
  REQUIRE(ut::makeDirs(content));
  makeApp(content + "/R.app", "org.example.r", "12.0");
  REQUIRE(ut::writeFile(content + "/.DS_Store", "x"));
  const std::string root = setup.dir + "/r";
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/f", "x"));
  const harness::Result result =
      run({"--root", root, "/", "--content", content + "/", "--package",
           setup.a, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "productbuild: Wrote product to " + setup.output +
                           "\n");

  const harness::CheckedPackage package = check(setup.output, "Data.v2.pkg");
  CHECK_EQ(package.info.identifier, "Data.v2");
  CHECK_EQ(package.info.version, "0");
  CHECK_EQ(package.info.contentType, "in-app");
  CHECK(!package.info.hasInstallLocation);
  CHECK(package.info.bundles.empty());
  CHECK(package.payload.count("./.DS_Store") == 1);
  CHECK(package.payload.count("./R.app/Contents/MacOS/x") == 1);

  const std::string document = member(setup.output, "Distribution");
  CHECK(document.find("#a.pkg<") < document.find("#Data.v2.pkg<"));
  CHECK(document.find("#Data.v2.pkg<") < document.find("#r.pkg<"));
}

TEST("--large-payload packs with a LargeSegmentedPayload for macOS 12") {
  const Setup setup;
  const std::string root = setup.dir + "/r";
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/f", "x"));
  harness::Result result =
      run({"--large-payload", "--root", root, "/", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out,
           "productbuild: Enforcing a mandated minimum OS version of (12.0) "
           "because large payloads is turned on.\n"
           "productbuild: A minimum system version of macOS 12.0 is being set "
           "on the package in order to support large payloads.\n"
           "productbuild: Wrote product to " +
               setup.output +
               "\nproductbuild: Supported OS versions: [Min: 12.0.0, Before: "
               "None]\n");
  harness::CheckedPackage package = check(setup.output, "r.pkg");
  CHECK(package.info.largeSegmented);
  CHECK_EQ(package.info.minimumSystemVersion, "12.0");
  CHECK_CONTAINS(member(setup.output, "Distribution"),
                 "<os-version min=\"12.0.0\"/>");

  // A package that is provided keeps its payload and minimum.
  const std::string large = setup.dir + "/large.pkg";
  CHECK_EQ(rename(setup.output.c_str(), large.c_str()), 0);
  result = run({"--large-payload", "--package", setup.a, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK(!check(setup.output, "a.pkg").info.largeSegmented);
  CHECK(member(setup.output, "Distribution").find("os-version") ==
        std::string::npos);

  const std::string part = setup.dir + "/part.pkg";
  writeComponent(part, "org.example.large", "1", std::string(), true);
  result = run({"--package", part, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "productbuild: Large payloads is turned on for a package "
                 "that was provided. macOS 12.0 will be required as a "
                 "minimum for installation.\n");
  CHECK_CONTAINS(member(setup.output, "Distribution"),
                 "<os-version min=\"12.0.0\"/>");
}

TEST("--component packs bundles and describes the product by the first") {
  const Setup setup;
  const std::string app = makeApp(setup.dir + "/A.app", "org.example.app",
                                  "12.0");
  const std::string other = makeApp(setup.dir + "/B.app", "org.example.b2");
  harness::Result result =
      run({"--component", app, "--component", other, "/opt/b", "--identifier",
           "org.example.p", "--version", "9", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out,
           "productbuild: Adding component at " + app +
               "\nproductbuild: Inferred install-location of " + setup.dir +
               "\nproductbuild: Adding component at " + other +
               "\nproductbuild: Wrote product to " + setup.output +
               "\nproductbuild: Supported OS versions: [Min: 12.0, Before: "
               "None]\n");

  const harness::CheckedPackage first =
      check(setup.output, "org.example.app.pkg");
  CHECK_EQ(first.info.installLocation, setup.dir);
  CHECK(first.info.minimumSystemVersion.empty());
  CHECK_EQ(check(setup.output, "org.example.b2.pkg").info.installLocation,
           "/opt/b");

  const std::string document = member(setup.output, "Distribution");
  CHECK_CONTAINS(document, "<product id=\"org.example.p\" version=\"9\"/>\n"
                           "    <title>Name</title>");
  CHECK_CONTAINS(document, "<choice id=\"default\" title=\"Name\" "
                           "versStr=\"2.5\"/>");
  CHECK_CONTAINS(document, "hostArchitectures=\"x86_64,arm64\"");
  CHECK_CONTAINS(document, "<os-version min=\"12.0\"/>");
  CHECK_CONTAINS(document, "version=\"2.5.0\"");
  CHECK_CONTAINS(member(setup.output, "org.example.app.pkg/PackageInfo"),
                 "preserve-xattr=\"true\"");

  result = run({"--component", app, "--component", other,
                "--component-compression", "auto", "--quiet", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");
  CHECK_EQ(check(setup.output, "org.example.b2.pkg").info.minimumSystemVersion,
           "12.0");
  CHECK_EQ(member(setup.output, "org.example.b2.pkg/Payload").substr(0, 4),
           "pbzx");

  result = run({"--synthesize", "--component", app, "--identifier", "x",
                setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(read(setup.output),
                 "<product id=\"org.example.app\" version=\"2.5\"/>");
  CHECK_CONTAINS(read(setup.output),
                 "onConclusion=\"none\">org.example.app.pkg</pkg-ref>");
}

TEST("a missing output folder is named, also with a folder to pack") {
  const Setup setup;
  const harness::Result result =
      run({"--root", setup.dir, "/", setup.dir + "/no/a.pkg"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "does not exist for writing \"a.pkg\".");
}

TEST("--root packs a folder under its name") {
  const Setup setup;
  const std::string root = setup.dir + "/root";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/Applications"));
  makeApp(root + "/Applications/R.app", "org.example.r", "12.0");
  REQUIRE(ut::writeFile(root + "/.DS_Store", "x"));
  const harness::Result result = run({"--root", root, "/", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out,
           "productbuild: Adding component at Applications/R.app\n"
           "productbuild: Wrote product to " +
               setup.output + "\n");
  const harness::CheckedPackage package = check(setup.output, "root.pkg");
  CHECK_EQ(package.info.identifier, "root");
  CHECK_EQ(package.info.installLocation, "/");
  const std::string document = member(setup.output, "Distribution");
  CHECK_CONTAINS(document, "path=\"Applications/R.app\"");
  CHECK_CONTAINS(document, "customLocation=\"/\"");
  CHECK(document.find("<product") == std::string::npos);
  CHECK(document.find("os-version") == std::string::npos);
}

TEST("components come before packages, and roots last") {
  const Setup setup;
  const std::string app =
      makeApp(setup.dir + "/A.app", "org.example.a");
  const std::string root = setup.dir + "/r";
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/f", "x"));
  const harness::Result result =
      run({"--root", root, "/", "--package", setup.a, "--component", app, "/A",
           setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "productbuild: warning: multiple packages with "
                       "identifier \"org.example.a\"\n");
  const std::string document = member(setup.output, "Distribution");
  const size_t component = document.find("#org.example.a.pkg<");
  const size_t package = document.find("#a.pkg<");
  CHECK(component != std::string::npos && component < package);
  CHECK(package < document.find("#r.pkg<"));
  CHECK_CONTAINS(document, "packageIdentifier=\"org.example.a\" "
                           "installKBytes=");
}

TEST("--distribution takes its packages, resources and scripts along") {
  const Setup setup;
  const std::string resources = setup.dir + "/resources";
  const std::string scripts = setup.dir + "/scripts";
  const std::string distribution = setup.dir + "/Distribution.xml";
  ut::removeAll(resources);
  ut::removeAll(scripts);
  REQUIRE(ut::makeDirs(resources + "/German.lproj"));
  REQUIRE(ut::makeDirs(resources + "/text"));
  REQUIRE(ut::makeDirs(scripts));
  REQUIRE(ut::writeFile(resources + "/text/welcome.txt", "welcome"));
  REQUIRE(ut::writeFile(resources + "/German.lproj/license.txt", "license"));
  REQUIRE(ut::writeFile(resources + "/unused.txt", "unused"));
  REQUIRE(ut::writeFile(scripts + "/check", "#!/bin/sh\n"));
  REQUIRE(ut::writeFile(
      distribution,
      "<installer-gui-script minSpecVersion=\"1\">\n"
      "    <welcome file=\"text/welcome.txt\"/>\n"
      "    <license file=\"license.txt\"/><!-- kept -->\n"
      "    <choices-outline><line choice=\"c\"/></choices-outline>\n"
      "    <choice id=\"c\"><pkg-ref id=\"org.example.b\"/></choice>\n"
      "    <pkg-ref id=\"org.example.b\">http://host/dir/b.pkg</pkg-ref>\n"
      "</installer-gui-script>\n"));
  harness::Result result =
      run({"--distribution", distribution, "--package-path", setup.dir,
           "--resources", resources, "--scripts", scripts, "--version", "4",
           setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out,
           "productbuild: Wrote product to " + setup.output + "\n");
  CHECK_EQ(check(setup.output, "b.pkg").info.identifier, "org.example.b");

  const std::string document = member(setup.output, "Distribution");
  CHECK_CONTAINS(document, "<welcome file=\"welcome.txt\"/>");
  CHECK_CONTAINS(document, "<!-- kept -->");
  CHECK_CONTAINS(document, ">#b.pkg</pkg-ref>");
  CHECK_CONTAINS(document, "<product version=\"4\"/>");
  CHECK_EQ(member(setup.output, "Resources/welcome.txt"), "welcome");
  CHECK_EQ(member(setup.output, "Resources/de.lproj/license.txt"), "license");
  CHECK(!member(setup.output, "Scripts").empty());
  CHECK(read(setup.output).find("unused") == std::string::npos);

  result = run({"--distribution", distribution, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err,
                 "No package found for distribution URL "
                 "\"http://host/dir/b.pkg\"");

  result = run({"--distribution", distribution, "--package", setup.a,
                setup.output});
  CHECK_CONTAINS(result.err, "--distribution cannot be used with --package");

  result = run({"--distribution", distribution, "--package-path", setup.dir,
                "--resources", setup.dir + "/none", setup.output});
  CHECK_CONTAINS(result.err, "none\" is not a directory.");

  result = run({"--distribution", distribution, "--package-path", setup.dir,
                "--resources", resources, resources + "/unused.txt"});
  CHECK_EQ(result.status, 0);
  result = run({"--distribution", distribution, "--package-path", setup.dir,
                distribution});
  CHECK_EQ(result.status, 1);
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
    return run({"--package", setup.a, "--keychain", keychain,
                "--sign", "Installer", "--timestamp=" + url, setup.output});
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
  const std::string requirements = setup.dir + "/requirements.plist";
  REQUIRE(ut::writeFile(requirements,
                        "<plist version=\"1.0\"><dict/></plist>\n"));
  const std::string component = read(setup.a);

  for (const std::string &input : {setup.a, requirements}) {
    ut::Context context(input);
    const harness::Result result = run({"--synthesize", "--product",
                                        requirements, "--package", setup.a,
                                        input});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "is the input");
  }

  CHECK(read(setup.a) == component);

  const std::string pki = harness::makeApplePKI();
  const std::string keychain = setup.dir + "/keychain";
  const std::string identity = keychain + "/installer.pem";
  REQUIRE(ut::makeDirs(keychain));
  REQUIRE(ut::writeFile(
      identity, read(pki + "/developer-id-installer-identity.pem")));
  const std::string before = read(identity);
  const auto sign = [&](std::vector<std::string> args) {
    args.insert(args.end(), {"--keychain", keychain, "--sign", "Installer",
                             "--timestamp=none"});
    return run(args);
  };

  harness::Result result = sign({"--package", setup.a, identity});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is the input");
  CHECK(read(identity) == before);

  // A link to the identity in a folder that is packed.
  const std::string root = setup.dir + "/root";
  REQUIRE(ut::makeDirs(root));
  REQUIRE(link(identity.c_str(), (root + "/key.pem").c_str()) == 0);
  result = sign({"--root", root, "/opt", setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is read to sign the package");

  result = sign({"--package", setup.a, "--scripts", root, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is read to sign the package");

  const std::string document = setup.dir + "/Distribution";
  REQUIRE(ut::writeFile(
      document, "<installer-gui-script><welcome file=\"key.pem\"/>"
                "<choices-outline><line choice=\"c\"/></choices-outline>"
                "<choice id=\"c\"><pkg-ref id=\"org.example.a\"/></choice>"
                "<pkg-ref id=\"org.example.a\">a.pkg</pkg-ref>"
                "</installer-gui-script>\n"));
  result = sign({"--distribution", document, "--package-path", setup.dir,
                 "--resources", root, setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "is read to sign the product");
}

TEST("two ids of one file refer to the name it is stored under") {
  const Setup setup;
  REQUIRE(link(setup.a.c_str(), (setup.dir + "/same.pkg").c_str()) == 0);
  const std::string document = setup.dir + "/Distribution";
  REQUIRE(ut::writeFile(
      document,
      "<installer-gui-script><choices-outline><line choice=\"c\"/>"
      "</choices-outline><choice id=\"c\"><pkg-ref id=\"x\"/>"
      "<pkg-ref id=\"y\"/></choice><pkg-ref id=\"x\">a.pkg</pkg-ref>"
      "<pkg-ref id=\"y\">same.pkg</pkg-ref></installer-gui-script>\n"));
  const harness::Result result =
      run({"--distribution", document, "--package-path", setup.dir,
           setup.output});
  CHECK_EQ(result.status, 0);
  const std::string written = member(setup.output, "Distribution");
  CHECK(written.find("same.pkg") == std::string::npos);
  const std::string named = ">#a.pkg</pkg-ref>";
  CHECK(written.find(named) != written.rfind(named));
}

TEST("what a folder leaves out is named, and an empty path is an error") {
  const Setup setup;
  const std::string root = setup.dir + "/root";
  REQUIRE(ut::makeDirs(root));
  REQUIRE(ut::writeFile(root + "/._notes", "x"));
  harness::Result result = run({"--root", root, "/opt", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "productbuild: warning: ");
  CHECK_CONTAINS(result.err, "._notes");

  result = run({"--package", setup.a, "--scripts", "", setup.output});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "--scripts needs a path.");
}

TEST("--component-compression none stores a plain cpio archive") {
  const Setup setup;
  const std::string app = makeApp(setup.dir + "/A.app", "org.example.app");
  const harness::Result result =
      run({"--component", app, "--package", setup.b,
           "--component-compression", "none", setup.output});
  CHECK_EQ(result.status, 0);
  const std::string payload =
      member(setup.output, "org.example.app.pkg/Payload");
  CHECK_EQ(payload.substr(0, 6), "070707");
  CHECK_CONTAINS(payload, "TRAILER!!!");
  CHECK_CONTAINS(payload, "./A.app/Contents/Info.plist");
  // A package that is taken in stays as it is.
  CHECK_EQ(member(setup.output, "b.pkg/Payload"),
           member(setup.b, "Payload"));
}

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

#include "common/formats/package/distribution-edit.h"

#include <string>
#include <vector>

#include "test-framework/test.h"

// Where the values and bundles go is what Apple's productbuild of macOS 27
// does with the same documents; unlike it, the text of the document stays.

namespace {

const std::string Head =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<installer-gui-script minSpecVersion=\"1\">\n"
    "    <choices-outline><line choice=\"c1\"/></choices-outline>\n"
    "    <choice id=\"c1\"><pkg-ref id=\"a\"/></choice>\n";
const std::string Tail = "</installer-gui-script>\n";

// The document after the package a.pkg of one bundle version went in.
std::string edit(const std::string &document,
                 const std::string &identifier = "a") {
  package::SuppliedDistribution distribution;
  std::string error, result;
  REQUIRE(distribution.read(document, error));
  const std::vector<std::string> ids = distribution.getPackageIds("");
  REQUIRE(ids == std::vector<std::string>(1, "a"));
  package::DistributionPackage entry;
  entry.identifier = identifier;
  entry.version = "1.0";
  entry.file = "a b.pkg";
  entry.installKBytes = 3;
  REQUIRE(distribution.setPackage("a", entry, error));
  REQUIRE(distribution.write(result, error));
  return result;
}

std::string readError(const std::string &document) {
  package::SuppliedDistribution distribution;
  std::string error;
  CHECK(!distribution.read(document, error));
  return error;
}

const std::string Values =
    " version=\"1.0\" installKBytes=\"3\" updateKBytes=\"0\"";

} // unnamed namespace

TEST("the URL names the member, the last pkg-ref gets the values") {
  const std::string document =
      Head + "    <!-- kept -->\n"
             "    <pkg-ref id=\"a\">a%20b.pkg</pkg-ref>\n"
             "    <pkg-ref id=\"a\" onConclusion=\"none\"/>\n" +
      Tail;
  CHECK_EQ(edit(document),
           Head + "    <!-- kept -->\n"
                  "    <pkg-ref id=\"a\">#a%20b.pkg</pkg-ref>\n"
                  "    <pkg-ref id=\"a\" onConclusion=\"none\"" +
               Values + ">\n        <bundle-version/>\n    </pkg-ref>\n" +
               Tail);
}

TEST("the bundles go into the last pkg-ref without text") {
  const std::string document = Head +
                               "    <pkg-ref id=\"a\" auth=\"A1\"/>\n"
                               "    <pkg-ref id=\"a\" version=\"3\">"
                               "a.pkg</pkg-ref>\n" +
                               Tail;
  CHECK_EQ(edit(document),
           Head + "    <pkg-ref id=\"a\" auth=\"A1\">\n"
                  "        <bundle-version/>\n    </pkg-ref>\n"
                  "    <pkg-ref id=\"a\" version=\"1.0\" installKBytes=\"3\" "
                  "updateKBytes=\"0\">#a%20b.pkg</pkg-ref>\n" +
               Tail);
}

TEST("elements are appended where the document has none to take") {
  // A URL inside the choice stays.
  const std::string inChoice =
      "<installer-gui-script minSpecVersion=\"1\">\n"
      "    <choices-outline><line choice=\"c1\"/></choices-outline>\n"
      "    <choice id=\"c1\"><pkg-ref id=\"a\">a.pkg</pkg-ref></choice>\n";
  CHECK_EQ(edit(inChoice + Tail),
           inChoice + "    <pkg-ref id=\"a\"" + Values +
               ">\n        <bundle-version/>\n    </pkg-ref>\n"
               "    <pkg-ref id=\"a\">#a%20b.pkg</pkg-ref>\n" +
               Tail);
  // Only the URL: the bundles get an element of their own, and a package
  // identifier that differs from the id is named.
  CHECK_EQ(edit(Head + "    <pkg-ref id=\"a\">a.pkg</pkg-ref>\n" + Tail,
                "other"),
           Head + "    <pkg-ref id=\"a\" version=\"1.0\" "
                  "packageIdentifier=\"other\" installKBytes=\"3\" "
                  "updateKBytes=\"0\">#a%20b.pkg</pkg-ref>\n"
                  "    <pkg-ref id=\"a\">\n        <bundle-version/>\n"
                  "    </pkg-ref>\n" +
               Tail);
}

TEST("the outline of the ui and nested lines choose the packages") {
  package::SuppliedDistribution distribution;
  std::string error;
  REQUIRE(distribution.read(
      "<installer-gui-script>"
      "<choices-outline><line choice=\"x\"><line choice=\"y\"/></line>"
      "<line choice=\"x\"/><line choice=\"none\"/></choices-outline>"
      "<choices-outline ui=\"I\"><line choice=\"z\"/></choices-outline>"
      "<choice id=\"x\"><pkg-ref id=\"1\"/></choice>"
      "<choice id=\"y\"><pkg-ref id=\"2\"/><pkg-ref id=\"1\"/></choice>"
      "<choice id=\"z\"><pkg-ref id=\"3\"/></choice>"
      "<choice id=\"unused\"><pkg-ref id=\"4\"/></choice>"
      "</installer-gui-script>",
      error));
  const std::vector<std::string> expected = {"1", "2"};
  CHECK(distribution.getPackageIds("") == expected);
  CHECK(distribution.getPackageIds("I") == std::vector<std::string>(1, "3"));
  std::string url, result;
  CHECK(!distribution.getUrl("1", url));
  distribution.addProduct("p", "2");
  REQUIRE(distribution.write(result, error));
  CHECK_CONTAINS(result, "<installer-gui-script minSpecVersion=\"1\">");
  CHECK_CONTAINS(result, "</choice>\n<product id=\"p\" version=\"2\"/>\n"
                         "</installer-gui-script>");
}

TEST("entities of the document and Latin-1 are read and kept") {
  const std::string document =
      "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
      "<!DOCTYPE installer-gui-script [\n"
      "  <!-- a > b -->\n"
      "  <!ENTITY package-file \"\xe4.pkg\">\n"
      "]>\n"
      "<installer-gui-script>\n"
      "    <welcome file=\"gr\xfc\xdf.txt\"/>\n"
      "    <pkg-ref id=\"a\">&package-file;</pkg-ref>\n"
      "</installer-gui-script>\n";
  package::SuppliedDistribution distribution;
  std::string error, url, result;
  REQUIRE(distribution.read(document, error));
  REQUIRE(distribution.getUrl("a", url));
  CHECK_EQ(url, std::string("\xc3\xa4.pkg"));
  CHECK(distribution.getResourceFiles() ==
        std::vector<std::string>(1, "gr\xc3\xbc\xc3\x9f.txt"));
  distribution.setResourceFile(0, "\xc3\xb6\".txt");
  REQUIRE(distribution.write(result, error));
  CHECK_CONTAINS(result, "<welcome file=\"\xf6&quot;.txt\"/>");
  CHECK_CONTAINS(result, "&package-file;</pkg-ref>");

  // A reference is a character, not two bytes of the encoding.
  const std::string referenced =
      "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
      "<installer-gui-script><welcome file=\"caf&#233;\xe9.txt\"/>"
      "</installer-gui-script>\n";
  REQUIRE(distribution.read(referenced, error));
  CHECK(distribution.getResourceFiles() ==
        std::vector<std::string>(1, "caf\xc3\xa9\xc3\xa9.txt"));
}

TEST("documents that are not taken") {
  CHECK_EQ(readError("<a/>"), std::string("it is not a distribution"));
  CHECK_CONTAINS(readError("<installer-gui-script><a></installer-gui-script>"),
                 "tags do not match");
  CHECK_CONTAINS(readError("<installer-gui-script>"), "ends too early");
  CHECK_CONTAINS(readError("<!DOCTYPE a SYSTEM \"x.dtd\">"
                           "<installer-gui-script/>"),
                 "external DTD");
  CHECK_CONTAINS(readError("<!DOCTYPE a [<!ENTITY e SYSTEM \"/etc/hosts\">]>"
                           "<installer-gui-script/>"),
                 "external or a parameter entity");
  CHECK_CONTAINS(readError("<!DOCTYPE a [<!ENTITY % e \"x\">]>"
                           "<installer-gui-script/>"),
                 "external or a parameter entity");
  CHECK_CONTAINS(readError("<!DOCTYPE a [<!ENTITY a \"&b;\">]>"
                           "<installer-gui-script/>"),
                 "not a short piece of text");
  CHECK_CONTAINS(readError("<?xml version=\"1.0\" encoding=\"koi8-r\"?>"
                           "<installer-gui-script/>"),
                 "not supported");
  CHECK_CONTAINS(readError("<installer-gui-script>\x01</installer-gui-script>"),
                 "no text");

  // Entities that attributes would expand past the limit.
  std::string references;

  for (int i = 0; i < 20000; ++i)
    references += "&e;";

  CHECK_CONTAINS(readError("<!DOCTYPE a [<!ENTITY e \"" +
                           std::string(1000, 'x') +
                           "\">]><installer-gui-script a=\"" + references +
                           "\"/>"),
                 "too much text");
}

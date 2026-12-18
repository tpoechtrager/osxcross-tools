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

#include "common/formats/archive/xml.h"

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

std::string escape(std::string text) {
  std::string out;

  for (char c : text) {
    if (c == '\n')
      out += "\\n";
    else if (c == '\t')
      out += "\\t";
    else
      out += c;
  }

  return out;
}

std::string trim(const std::string &text) {
  size_t start = text.find_first_not_of(" \t\n\r");

  if (start == std::string::npos)
    return std::string();

  return text.substr(start, text.find_last_not_of(" \t\n\r") + 1 - start);
}

// The format of fixtures/xml.py: name, attributes, the text of the element
// (its own character data) trimmed, one line for each element.
void dump(const archive::XmlNode &node, unsigned depth, std::string &out) {
  out += std::string(depth * 2, ' ') + node.name;

  for (const auto &attribute : node.attributes)
    out += " " + attribute.first + "=\"" + escape(attribute.second) + "\"";

  std::string text = escape(trim(node.text));

  if (!text.empty())
    out += ": " + text;

  out += "\n";

  for (const archive::XmlNode &child : node.children)
    dump(child, depth + 1, out);
}

} // unnamed namespace

// The trees are those of Python's ElementTree, and documents that it
// refuses must be refused.
TEST("the XML reader agrees with ElementTree on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("xml");

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    archive::XmlNode root;
    std::string error;
    bool ok = archive::parseXml(entry.input.data(), entry.input.size(), root,
                                error);
    CHECK_EQ(ok, entry.ok);

    if (ok && entry.ok) {
      std::string text;
      dump(root, 0, text);
      CHECK_EQ(text, std::string(entry.expected.begin(), entry.expected.end()));
    }

    if (!ok) {
      CHECK(!error.empty());
      CHECK_EQ(root.name, std::string());
    }
  }
}

TEST("the XML reader keeps text of mixed content and resolves entities") {
  const std::string xml = "<a>one<b/>t&amp;wo<![CDATA[<3>]]></a>";
  archive::XmlNode root;
  std::string error;
  REQUIRE(archive::parseXml(reinterpret_cast<const uint8_t *>(xml.data()),
                            xml.size(), root, error));
  CHECK_EQ(root.text, "onet&wo<3>");
  CHECK_EQ(root.children.size(), 1u);
}

TEST("XmlNode lookups") {
  const std::string xml =
      "<toc><file id=\"1\"><name> x </name></file><file id=\"2\"/></toc>";
  archive::XmlNode root;
  std::string error;
  REQUIRE(archive::parseXml(reinterpret_cast<const uint8_t *>(xml.data()),
                            xml.size(), root, error));

  const archive::XmlNode *file = root.child("file");
  REQUIRE(file != nullptr);
  std::string value;
  CHECK(file->attribute("id", value));
  CHECK_EQ(value, "1");
  CHECK(!file->attribute("other", value));
  REQUIRE(file->child("name") != nullptr);
  CHECK_EQ(file->child("name")->text, " x ");
  CHECK_EQ(file->child("name")->trimmedText(), "x");
  CHECK(file->child("missing") == nullptr);
  CHECK(root.child("name") == nullptr);
}

TEST("the XML reader reports where it failed") {
  const std::string xml = "<a><b></c></a>";
  archive::XmlNode root;
  std::string error;
  CHECK(!archive::parseXml(reinterpret_cast<const uint8_t *>(xml.data()),
                           xml.size(), root, error));
  CHECK_CONTAINS(error, "mismatched end tag");
  CHECK_CONTAINS(error, "offset");
}

TEST("the XML reader refuses documents with too many elements") {
  const std::string xml = "<a><b/><b><c/></b></a>";
  const uint8_t *data = reinterpret_cast<const uint8_t *>(xml.data());
  archive::XmlNode root;
  std::string error;
  CHECK(archive::parseXml(data, xml.size(), root, error, 4));
  CHECK(!archive::parseXml(data, xml.size(), root, error, 3));
  CHECK_CONTAINS(error, "too many");
}

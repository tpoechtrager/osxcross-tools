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

#include "common/base/xml/writer.h"

#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

xml::Element make(const std::string &name, const std::string &text = "") {
  xml::Element element;
  element.name = name;
  element.text = text;
  return element;
}

} // unnamed namespace

TEST("the layout of libxml2: one space per level, empty elements closed") {
  xml::Element root = make("xar");
  xml::Element toc = make("toc", "\n  ");
  toc.children.push_back(make("creation-time", "2026-12-21T22:38:24"));
  xml::Element file = make("file");
  file.attributes.push_back({"id", "1"});
  xml::Element data = make("data");
  xml::Element encoding = make("encoding");
  encoding.attributes.push_back({"style", "application/x-gzip"});
  data.children.push_back(encoding);
  file.children.push_back(data);
  toc.children.push_back(file);
  root.children.push_back(toc);

  std::string out, error;
  REQUIRE(xml::write(root, xml::WriteSettings(), out, error));
  CHECK_EQ(out,
           "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<xar>\n"
           " <toc>\n"
           "  <creation-time>2026-12-21T22:38:24</creation-time>\n"
           "  <file id=\"1\">\n"
           "   <data>\n"
           "    <encoding style=\"application/x-gzip\"/>\n"
           "   </data>\n"
           "  </file>\n"
           " </toc>\n"
           "</xar>\n");

  xml::WriteSettings plain;
  plain.declaration = false;
  plain.indent = "\t";
  out.clear();
  REQUIRE(xml::write(make("a"), plain, out, error));
  CHECK_EQ(out, "<a/>\n");
}

TEST("text and attributes are escaped and read back by Python") {
  harness::requirePython();
  xml::Element root = make("r");
  xml::Element item = make("t", "a < b & c > d \r e \"q\"\n tail");
  item.attributes.push_back({"v", "x\"y<z>&\t\n"});
  root.children.push_back(item);
  std::string out, error;
  REQUIRE(xml::write(root, xml::WriteSettings(), out, error));
  CHECK_CONTAINS(out, "<t v=\"x&quot;y&lt;z&gt;&amp;&#9;&#10;\">a &lt; b &amp; "
                      "c &gt; d &#13; e \"q\"\n tail</t>");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/w.xml", out));
  harness::runPython(
      "import xml.etree.ElementTree as E\n"
      "t = E.parse('w.xml').getroot().find('t')\n"
      "assert t.text == 'a < b & c > d \\r e \"q\"\\n tail', repr(t.text)\n"
      "assert t.get('v') == 'x\"y<z>&\\t\\n', repr(t.get('v'))\n");
}

TEST("chosen elements have their text as CDATA sections") {
  xml::Element root;
  root.name = "a";
  xml::Element child;
  child.name = "b";
  child.text = "x > 1 && ]]> y";
  root.children.push_back(child);
  xml::WriteSettings settings;
  settings.declaration = false;
  settings.cdata.push_back("b");
  std::string out, error;
  REQUIRE(xml::write(root, settings, out, error));
  CHECK_EQ(out, "<a>\n <b><![CDATA[x > 1 && ]]]]><![CDATA[> y]]></b>\n</a>\n");
}

TEST("trees that cannot be written are refused and leave the output alone") {
  std::string out = "kept", error;
  xml::Element bad = make("a b");
  CHECK(!xml::write(bad, xml::WriteSettings(), out, error));
  CHECK_CONTAINS(error, "not a plain name");

  xml::Element attribute = make("a");
  attribute.attributes.push_back({"1x", "v"});
  CHECK(!xml::write(attribute, xml::WriteSettings(), out, error));

  xml::Element mixed = make("a", "text");
  mixed.children.push_back(make("b"));
  CHECK(!xml::write(mixed, xml::WriteSettings(), out, error));
  CHECK_CONTAINS(error, "has children and text");

  CHECK(!xml::write(make("a", std::string("x\x01", 2)), xml::WriteSettings(),
                    out, error));
  CHECK_EQ(out, "kept");

  // White space around children is not text.
  xml::Element spaced = make("a", " \n ");
  spaced.children.push_back(make("b", "1"));
  REQUIRE(xml::write(spaced, xml::WriteSettings(), out, error));
  CHECK_EQ(out, "kept<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<a>\n "
                "<b>1</b>\n</a>\n");
}

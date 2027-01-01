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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Controls: what is refused, and texts that are written in another way.

#include <algorithm>
#include <chrono>
#include <string>

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::change;
using harness::compile;
using harness::readData;

namespace {

const std::vector<std::string> Options = {"--minimum-deployment-target",
                                          "14.0"};

// The NIB of a document with controls, which has to compile.
std::string compileControls(const std::string &document,
                            const char *target = "14.0") {
  const harness::Result result = compile(
      "controls.xib", document, {"--minimum-deployment-target", target});
  CHECK_EQ(result.out, "");
  REQUIRE(result.status == 0);
  std::string nib;
  REQUIRE(ut::readFile(ut::tmpDir() + "/out/menu.nib", nib));
  return nib;
}

void checkRefused(const std::string &document, const char *message) {
  const harness::Result result =
      compile("controls.xib", document, Options);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "document.errors");
  CHECK_CONTAINS(result.out, message);
}

} // unnamed namespace

// Apple's tool gives the same output for all three (measured 2026-12-31).
TEST("a title of a selected item as a string element") {
  const std::string document = readData("windows/controls.xib");
  const std::string from = "<menuItem title=\"One\" state=\"on\" "
                           "id=\"itm-11\">";
  const std::string original = compileControls(document);
  for (const char *title :
       {"<string key=\"title\">One</string>",
        "<string key=\"title\" base64-UTF8=\"YES\">T25l</string>"}) {
    ut::Context context(title);
    const std::string item =
        std::string("<menuItem state=\"on\" id=\"itm-11\">") + title;
    CHECK(compileControls(change(document, from, item)) == original);
  }
}

TEST("a selected item that is not in the menu of its button is refused") {
  checkRefused(change(readData("windows/buttons.xib"),
                      "selectedItem=\"p2-b\"", "selectedItem=\"p1-a\""),
               "selected item is not in its menu");
}

TEST("what Apple's tool does not take from a button is refused") {
  const std::string document = readData("windows/buttons.xib");
  // The size of a circular button with a border.
  checkRefused(change(change(document, "borderStyle=\"bezel\"",
                             "borderStyle=\"border\""),
                      "bezelStyle=\"shadowlessSquare\"",
                      "bezelStyle=\"circular\""),
               "controlSize");
  // The large size of a pop-up button is not measured.
  checkRefused(change(document, "selectedItem=\"p2-b\"",
                      "selectedItem=\"p2-b\" controlSize=\"large\""),
               "controlSize");
  checkRefused(change(document, "bezelStyle=\"shadowlessSquare\"",
                      "bezelStyle=\"inline\""),
               "bezelStyle");
  checkRefused(change(document, "name=\"trash\" catalog=\"system\"",
                      "name=\"trash\""),
               "catalog");
  checkRefused(change(change(document, "image=\"trash\"",
                             "image=\"no.such.symbol\""),
                      "name=\"trash\"", "name=\"no.such.symbol\""),
               "whose size is not known");
}

// The versions on both sides of each border that text fields have.
TEST("the version of the tool and the color of a text") {
  std::string document = readData("windows/first.xib");
  const auto with = [&](const std::string &text, const char *version) {
    return change(text, "toolsVersion=\"23504\"",
                  std::string("toolsVersion=\"") + version + "\"");
  };
  const std::string control = change(document, "name=\"textColor\"",
                                     "name=\"controlTextColor\"");
  const std::string newest = compileControls(document);
  CHECK(compileControls(with(document, "14200")) ==
        compileControls(control));
  CHECK(compileControls(with(document, "14300")) == newest);
  CHECK(compileControls(with(document, "14300.1")) == newest);
  for (const char *version : {"14200.1", "14201", "14299"}) {
    ut::Context context(version);
    checkRefused(with(document, version), "this color and version");
  }
  checkRefused(change(document, " toolsVersion=\"23504\"", ""),
               "version of Xcode");
  for (const char *version :
       {"garbage", "11762.invalid", "-1", "", "1.", ".1", "23504 "}) {
    ut::Context context(version);
    checkRefused(with(document, version), "toolsVersion");
  }
}

TEST("a round field draws its background from macOS 15 on") {
  const std::string document = readData("windows/inputs.xib");
  const std::string drawing =
      change(document, "bezelStyle=\"round\" ",
             "bezelStyle=\"round\" drawsBackground=\"YES\" ");
  CHECK(compileControls(drawing, "14.0") ==
        compileControls(document, "14.0"));
  CHECK(compileControls(drawing, "15.0") !=
        compileControls(document, "15.0"));
}

TEST("a momentary segmented control keeps the selection from macOS 15 on") {
  const std::string document = readData("windows/inputs.xib");
  const std::string selected = change(document, "<segment label=\"b\"/>",
                                      "<segment label=\"b\" "
                                      "selected=\"YES\"/>");
  CHECK(compileControls(selected, "14.0") ==
        compileControls(document, "14.0"));
  CHECK(compileControls(selected, "15.0") !=
        compileControls(document, "15.0"));
}

TEST("rich text of a token field has its bit from macOS 15 on") {
  const std::string document = readData("windows/inputs.xib");
  const std::string plain =
      change(document, " allowsEditingTextAttributes=\"YES\"", "");
  CHECK(compileControls(plain, "14.0") == compileControls(document, "14.0"));
  CHECK(compileControls(plain, "15.0") != compileControls(document, "15.0"));
}

TEST("a token field with tokens is refused") {
  const std::string document = readData("windows/inputs.xib");
  checkRefused(change(document, "tokenStyle=\"rounded\"",
                      "tokenStyle=\"rounded\" title=\"a\""),
               "title");
}

TEST("a combo box with a font of unmeasured height is refused") {
  const std::string document = readData("windows/inputs.xib");
  const std::string::size_type combo = document.find("id=\"c-one-cell\"");
  std::string text = document;
  const std::string system = "metaFont=\"system\"";
  text.replace(text.find(system, combo), system.size(),
               "metaFont=\"smallSystemBold\"");
  checkRefused(text, "combo box with this font");
}

TEST("another input source of a secure field is refused") {
  const std::string document = readData("windows/inputs.xib");
  checkRefused(change(document, "NSAllRomanInputSourcesLocaleIdentifier",
                      "de"),
               "input source");
}

TEST("the preferred width is written with constraints only") {
  const std::string document = readData("windows/inputs.xib");
  const std::string wider = change(document, "preferredMaxLayoutWidth=\"120\"",
                                   "preferredMaxLayoutWidth=\"90\"");
  CHECK(compileControls(wider) == compileControls(document));
  const auto constrained = [](const std::string &text) {
    return change(text, "propertyAccessControl=\"localizable\"",
                  "propertyAccessControl=\"localizable\" "
                  "useAutolayout=\"YES\"");
  };
  CHECK(compileControls(constrained(wider)) !=
        compileControls(constrained(document)));
}

TEST("the version of the tool and the character picker") {
  const std::string document = readData("windows/first.xib");
  const auto with = [&](const char *version) {
    return change(document, "toolsVersion=\"23504\"",
                  std::string("toolsVersion=\"") + version + "\"");
  };
  // Without "textColor", nothing else depends on the version.
  const std::string off = compileControls(document);
  const std::string on = compileControls(
      change(document, "<textField ",
             "<textField allowsCharacterPickerTouchBarItem=\"YES\" "));
  CHECK(on != off);
  const struct {
    const char *version;
    const std::string *expected; // null: refused
  } rows[] = {{"11700", &off}, {"11700.1", nullptr}, {"11760", nullptr},
              {"11761", &on},  {"12100", &on},       {"12100.1", nullptr},
              {"12116", nullptr}, {"12117", &off}};
  for (const auto &row : rows) {
    ut::Context context(row.version);
    std::string text = with(row.version);
    text = change(text, "name=\"textColor\"", "name=\"labelColor\"");
    const std::string reference = change(
        document, "name=\"textColor\"", "name=\"labelColor\"");
    if (!row.expected) {
      checkRefused(text, "version of Xcode");
      continue;
    }
    const std::string expected = compileControls(
        row.expected == &on
            ? change(reference, "<textField ",
                     "<textField "
                     "allowsCharacterPickerTouchBarItem=\"YES\" ")
            : reference);
    CHECK(compileControls(text) == expected);
  }
}

TEST("an image view that uses single line mode is refused") {
  const std::string document = readData("windows/images.xib");
  checkRefused(change(document, "refusesFirstResponder=\"YES\"",
                      "usesSingleLineMode=\"YES\""),
               "usesSingleLineMode");
}

TEST("a check box with an image or a recessed bezel is refused") {
  const std::string document = readData("windows/controls.xib");
  checkRefused(change(document, "title=\"Launch at login\"",
                      "title=\"Login\" image=\"NSGoLeftTemplate\""),
               "of the attribute \"image\"");
  checkRefused(change(document, "bezelStyle=\"regularSquare\"",
                      "bezelStyle=\"recessed\""),
               "of the attribute \"bezelStyle\"");
}

TEST("a view without an autoresizing mask needs Auto Layout") {
  checkRefused(change(readData("windows/controls.xib"),
                      "<autoresizingMask key=\"autoresizingMask\"/>", ""),
               "needs Auto Layout");
}

TEST("an empty custom class and a class of AppKit are refused") {
  const std::string document = readData("windows/controls.xib");
  for (const char *element :
       {"<window title=\"Controls\"", "<button verticalHuggingPriority",
        "<customView id=\"cus-2\""}) {
    ut::Context context(element);
    const std::string from = element;
    const auto with = [&](const char *name) {
      return change(document, from,
                    from.substr(0, from.find(' ')) + " customClass=\"" +
                        name + "\"" + from.substr(from.find(' ')));
    };
    checkRefused(with(""), "of the attribute \"customClass\"");
    checkRefused(with("NSSecureTextField"), "with the class");
  }
}

// The expected values are those of Apple's tool (measured 2026-12-31).
TEST("numbers of a frame have 17 digits, and a tag of 0 is left out") {
  const std::string document = readData("windows/controls.xib");
  const std::string out = compileControls(
      change(document, "<rect key=\"frame\" x=\"20\" y=\"20\"",
             "<rect key=\"frame\" x=\"20.1\" y=\"20\""));
  CHECK_CONTAINS(out, "{{20.100000000000001, 20}, {120, 25}}");
  CHECK(compileControls(change(document, "id=\"btn-1\"",
                               "tag=\"0\" id=\"btn-1\"")) ==
        compileControls(document));
}

TEST("sizes that Apple's tool changes are refused") {
  const std::string document = readData("windows/controls.xib");
  checkRefused(change(document, "width=\"120\" height=\"25\"",
                      "width=\"10001\" height=\"25\""),
               "so large a frame");
  checkRefused(change(document, "width=\"400\" height=\"240\"",
                      "width=\"400.5\" height=\"240\""),
               "fractional size");
  checkRefused(change(document, "<windowStyleMask",
                      "<value key=\"minSize\" type=\"size\" width=\"0\" "
                      "height=\"9\"/><windowStyleMask"),
               "with this size");
}

// The order of the connections for these differs in Apple's tool between
// deployment targets or is not measured (2026-12-31).
TEST("previous bindings that are not a chain of one object are refused") {
  const std::string document = readData("windows/bindings.xib");
  const std::string one = "previousBinding=\"B11\"";
  checkRefused(change(document, one, "previousBinding=\"B23\""),
               "of another object");
  checkRefused(change(document, "previousBinding=\"B12\"", one),
               "two bindings after one");
  checkRefused(change(document, "keyPath=\"values.a\" id=\"B23\"",
                      "keyPath=\"values.a\" previousBinding=\"B21\" "
                      "id=\"B23\""),
               "these previous bindings");
  checkRefused(change(document, "name=\"hidden\"", "name=\"value\""),
               "two bindings of one name");
}

TEST("a segment with a label and a nil label is refused") {
  const std::string document = readData("windows/inputs.xib");
  checkRefused(change(document, "<nil key=\"label\"/>",
                      "<nil key=\"label\"/></segment><segment label=\"A\">"
                      "<nil key=\"label\"/>"),
               "attribute \"label\"");
}

// Only a <button> has the attribute, whatever the element above a cell has.
TEST("imageHugsTitle of a matrix or of a column is refused") {
  const std::string document = readData("windows/matrix.xib");
  checkRefused(change(document, "<matrix ", "<matrix imageHugsTitle=\"YES\" "),
               "attribute \"imageHugsTitle\"");
  checkRefused(change(document, "<column>",
                      "<column imageHugsTitle=\"YES\">"),
               "attribute \"imageHugsTitle\"");
}

// Each chain is followed once: the order of 10,000 followers of a chain of
// 10,000 took gigabytes and many seconds when each one walked the chain.
TEST("many bindings after one are refused quickly") {
  const std::string document = readData("windows/bindings.xib");
  std::string many;
  for (int i = 0; i < 20000; ++i) {
    const std::string number = std::to_string(i);
    many += "<binding destination=\"-2\" name=\"n" + number +
            "\" keyPath=\"x\" id=\"c" + number + "\"";
    if (i)
      many += " previousBinding=\"c" + std::to_string(std::min(i, 10000) - 1) +
              "\"";
    many += "/>";
  }
  const auto start = std::chrono::steady_clock::now();
  checkRefused(change(document, "<binding ", (many + "<binding ").c_str()),
               "two bindings after one");
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
}

namespace {

// A document with 'child', whose id is "b", in a view of <objects> or in the
// content view of a window, and equal to it at both sides.
std::string spanning(const std::string &child, bool window,
                     const std::string &trailing = "") {
  const std::string rect =
      "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"200\" height=\"80\"/>";
  std::string view =
      "<view " + std::string(window ? "key=\"contentView\" " : "") +
      "id=\"v\">" + rect + "<subviews>" + child +
      "</subviews><constraints>"
      "<constraint firstItem=\"b\" firstAttribute=\"leading\" "
      "secondItem=\"v\" secondAttribute=\"leading\" id=\"l\"/>"
      "<constraint firstAttribute=\"trailing\" secondItem=\"b\" "
      "secondAttribute=\"trailing\" " +
      trailing + " id=\"t\"/></constraints></view>";
  if (window)
    view = "<window id=\"w\"><rect key=\"contentRect\" x=\"0\" y=\"0\" "
           "width=\"200\" height=\"80\"/>" +
           view + "</window>";
  return change(readData("windows/first.xib"), "</objects>",
                (view + "</objects>").c_str());
}

const char *const Spanning = "Constraints that tie the width of";

std::string refusal(const std::string &document) {
  return compile("controls.xib", document, Options).out;
}

} // unnamed namespace

// Apple's tool can give such a view the width that the buttons need.
TEST("buttons that the constraints make as wide as a root view are refused") {
  const std::string rect =
      "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"200\" height=\"20\"/>";
  const std::string button = "<button id=\"b\">" + rect + "</button>";
  const std::string popUp = "<popUpButton id=\"b\">" + rect + "</popUpButton>";
  const std::string inside = "<customView id=\"b\">" + rect +
                             "<subviews><button id=\"c\">" + rect +
                             "</button></subviews></customView>";
  for (const bool window : {false, true}) {
    checkRefused(spanning(button, window), "<view");
    for (const std::string &child : {button, popUp, inside})
      checkRefused(spanning(child, window), Spanning);
    CHECK(refusal(spanning(button, window, "relation=\"lessThanOrEqual\""))
              .find(Spanning) == std::string::npos);
    CHECK(refusal(spanning("<customView id=\"b\">" + rect + "</customView>",
                           window))
              .find(Spanning) == std::string::npos);
  }
}

// It leaves the views of items that are not shown where they are.
TEST("a button in an item of a tab view counts only if the item is shown") {
  const std::string rect =
      "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"200\" height=\"20\"/>";
  const std::string tabs =
      "<tabView id=\"b\">" + rect +
      "<tabViewItems><tabViewItem id=\"i1\"><view key=\"view\" id=\"v1\">" +
      rect + "</view></tabViewItem><tabViewItem id=\"i2\"><view key=\"view\" "
             "id=\"v2\">" +
      rect + "<subviews><button id=\"c\">" + rect +
      "</button></subviews></view></tabViewItem></tabViewItems></tabView>";
  CHECK(refusal(spanning(tabs, true)).find(Spanning) == std::string::npos);
  const std::string second =
      change(tabs, "<tabView ", "<tabView initialItem=\"i2\" ");
  checkRefused(spanning(second, true), Spanning);
}

TEST("a matrix that is not one of radio buttons in columns is refused") {
  const std::string document = readData("windows/matrix.xib");
  checkRefused(change(document, "type=\"radio\" title=\"a1\"",
                      "type=\"check\" title=\"a1\""),
               "attribute \"type\"");
  checkRefused(change(document, "title=\"a1\"",
                      "controlSize=\"large\" title=\"a1\""),
               "controlSize");
  // One column is shorter than the other.
  const size_t at = document.find("title=\"a2\"");
  REQUIRE(at != std::string::npos);
  const size_t begin = document.rfind("<buttonCell", at);
  const size_t end = document.find("</buttonCell>", at) + 13;
  std::string uneven = document;
  uneven.erase(begin, end - begin);
  checkRefused(uneven, "columns of the same number");
}

// Where Apple's ibtool writes another number than the document has.
TEST("numbers that Apple's tool changes are refused") {
  const std::string document = readData("windows/inputs.xib");
  for (const char *value : {"-1", "255", "256"})
    checkRefused(change(document, "maximumRecents=\"10\"",
                        ("maximumRecents=\"" + std::string(value) + "\"")
                            .c_str()),
                 "attribute \"maximumRecents\"");
  for (const char *value : {"-1", "1001"}) {
    checkRefused(change(document, "numberOfVisibleItems=\"5\"",
                        ("numberOfVisibleItems=\"" + std::string(value) + "\"")
                            .c_str()),
                 "attribute \"numberOfVisibleItems\"");
  }
  const std::string menu = readData("windows/buttons.xib");
  for (const char *value : {"-1", "16"})
    checkRefused(change(menu, "indentationLevel=\"2\"",
                        ("indentationLevel=\"" + std::string(value) + "\"")
                            .c_str()),
                 "attribute \"indentationLevel\"");
}

TEST("no visible items of a combo box are left out") {
  const std::string document = change(readData("windows/inputs.xib"),
                                      "numberOfVisibleItems=\"5\"",
                                      "numberOfVisibleItems=\"0\"");
  CHECK(compileControls(document).find("NSVisibleItemCount") ==
        std::string::npos);
}

// Apple's tool moves the value to a tick (measured with Xcode 27.3).
TEST("the value of a slider that only takes those of its ticks") {
  const auto with = [](const char *ticks, const char *value) {
    return change(
        change(readData("windows/inputs.xib"), "numberOfTickMarks=\"5\"",
               ("numberOfTickMarks=\"" + std::string(ticks) + "\"").c_str()),
        "doubleValue=\"5\"",
        ("doubleValue=\"" + std::string(value) + "\"").c_str());
  };
  // The range is 1 to 9.
  CHECK_EQ(compileControls(with("5", "8.5")), compileControls(with("5", "9")));
  CHECK_EQ(compileControls(with("5", "3.7")), compileControls(with("5", "3")));
  CHECK_EQ(compileControls(with("1", "2")), compileControls(with("1", "5")));
  checkRefused(with("5", "2"), "between its tick marks");
  checkRefused(with("4", "3"), "between its tick marks");
  // The ends of a range with ticks at places that are not exact stay.
  compileControls(with("4", "1"));
  compileControls(with("4", "9"));
  checkRefused(with("1001", "3"), "attribute \"numberOfTickMarks\"");
}

TEST("appliesImmediately of the shared defaults controller is refused") {
  checkRefused(change(readData("windows/bindings.xib"),
                      "representsSharedInstance=\"YES\"",
                      "representsSharedInstance=\"YES\" "
                      "appliesImmediately=\"YES\""),
               "appliesImmediately");
}

// Measured with Sequel Ace's IndexesView.xib: Apple's tool moves and resizes
// such views, as the content view gets the size that the box gives it.
TEST("views that resize in a content view of another size are refused") {
  const std::string document = readData("windows/boxes.xib");
  checkRefused(
      change(document,
             "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"140\" "
             "height=\"88\"/>",
             "<rect key=\"frame\" x=\"3\" y=\"3\" width=\"134\" "
             "height=\"82\"/>"),
      "views that resize in a content view");
}

// Measured with macOS 26: Apple's tool resizes the views in a content view
// even if it keeps its size, see hasAdjustedSubview().
TEST("views in a box that would get another frame are refused") {
  const std::string document = readData("windows/boxes.xib");
  const char *const inner = "<rect key=\"frame\" x=\"10\" y=\"10\" "
                            "width=\"60\" height=\"40\"/>";
  const char *const message = "views that resize to another frame";
  checkRefused(change(document, inner,
                      "<rect key=\"frame\" x=\"10\" y=\"10.5\" "
                      "width=\"60\" height=\"40\"/>"),
               message);
  // The outer box is off whole points, not the view in it.
  checkRefused(change(document, "x=\"240\" y=\"20\"",
                      "x=\"240\" y=\"20.5\""),
               message);
  // Two flexible margins, none of them at the left.
  checkRefused(
      change(document,
             (std::string(inner) + "<autoresizingMask "
                                   "key=\"autoresizingMask\" ")
                 .c_str(),
             "<rect key=\"frame\" x=\"0\" y=\"10\" width=\"60\" "
             "height=\"40\"/><autoresizingMask key=\"autoresizingMask\" "
             "flexibleMinX=\"YES\" "),
      message);
}

// Apple's tool writes the solved layout, which loads as these frames do.
TEST("a view with constraints off whole points is accepted") {
  compileControls(change(readData("windows/boxes.xib"),
                         "x=\"10\" y=\"10\" width=\"50\"",
                         "x=\"10.5\" y=\"10\" width=\"50\""));
}

// Measured with regular ones: whether they get a layer depends on the values.
TEST("a regular spinning indicator without a layer is refused") {
  checkRefused(change(readData("windows/indicators.xib"),
                      "controlSize=\"mini\"", "controlSize=\"regular\""),
               "spins without wantsLayer");
}

// Apple's ibtool has an auxiliary connector for it, measured on tables only.
TEST("a double action of another view than a table is refused") {
  checkRefused(change(readData("windows/first.xib"), "<action ",
                      "<action trigger=\"doubleAction\" "),
               "trigger");
}

TEST("an action with an empty trigger is refused") {
  checkRefused(change(readData("windows/first.xib"), "<action ",
                      "<action trigger=\"\" "),
               "trigger");
}

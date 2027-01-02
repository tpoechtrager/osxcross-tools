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

// Documents that are refused because not all of them is understood.

#include <utility>
#include <vector>

#include "harness/nib-query.h"
#include "program/compile.h"
#include "test-framework/test.h"

using harness::change;
using harness::readData;

namespace {

struct Refusal {
  const char *document;
  // Changes of the document, one after the other.
  std::vector<std::pair<std::string, std::string>> changes;
  const char *message;
};

void check(const std::vector<Refusal> &rows) {
  for (const Refusal &row : rows) {
    std::string text = readData(row.document);
    for (const auto &entry : row.changes)
      text = change(text, entry.first, entry.second);
    ut::Context context(std::string(row.document) + ": " + row.message +
                        " after " + row.changes[0].second);
    const std::string name(row.document);
    const bool ios = name.compare(0, 7, "launch/") == 0;
    const harness::Result result = harness::compile(
        name.substr(name.find('/') + 1), text,
        {"--target-device", ios ? "iphone" : "mac",
         "--minimum-deployment-target", ios ? "12.0" : "14.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, row.message);
  }
}

const char *const Guides = "launch/guides.storyboard";
const char *const Colors = "launch/colors.storyboard";
const char *const Named = "launch/named.storyboard";
const char *const Safe = "launch/safearea.storyboard";

const char *const Multiplier = "multiplier=\"0.75\" id=\"con-00-003\"";

std::pair<std::string, std::string> setMultiplier(const std::string &value) {
  return {Multiplier, "multiplier=\"" + value + "\" id=\"con-00-003\""};
}

} // unnamed namespace

TEST("numbers that are not what they seem") {
  check({
      {Guides, {setMultiplier("1e-100")}, "\"multiplier\""},
      {Guides, {setMultiplier("1:1e-100")}, "\"multiplier\""},
      // Apple's ibtool ignores a multiplier with an exponent.
      {Guides, {setMultiplier("1e2")}, "\"multiplier\""},
      {Guides, {setMultiplier("1000000")}, "\"multiplier\""},
      {Guides, {setMultiplier("0.00001")}, "\"multiplier\""},
      {Guides,
       {{"constant=\"72\"", "constant=\"1e-400\""}},
       "\"constant\""},
      // A frame whose centre is not a number.
      {Colors,
       {{"x=\"10\" y=\"20\" width=\"50\"",
         "x=\"1.7e308\" y=\"20\" width=\"1.7e308\""}},
       "frame this large"},
      {Colors,
       {{"y=\"20\" width=\"50\" height=\"60\"",
         "y=\"1.7e308\" width=\"50\" height=\"1.7e308\""}},
       "frame this large"},
      // Above 1 before the rounding to ten digits.
      {Colors,
       {{"green=\"0.5\"", "green=\"1.00000000001\""}},
       "\"green\""},
      // A gray that Apple's ibtool takes for black.
      {Guides,
       {{"white=\"0.14728124936421713\"", "white=\"1e-11\""}},
       "\"white\""},
      {Guides,
       {{"white=\"0.14728124936421713\"", "white=\"0.9999999999\""},
        {"colorSpace=\"calibratedWhite\"",
         "colorSpace=\"custom\" "
         "customColorSpace=\"genericGamma22GrayColorSpace\""}},
       "\"white\""},
  });
}

TEST("colors that Apple's ibtool converts, other than black and white") {
  const char *const spaces = "windows/colorspaces.xib";
  const char *const white = "red=\"1\" green=\"1\" blue=\"1\" alpha=\"0.85\"";
  const auto with = [&](const std::string &color) {
    return std::make_pair(std::string(white), color);
  };
  check({
      {spaces,
       {with("red=\"1\" green=\"0\" blue=\"0\" alpha=\"1\"")},
       "\"green\""},
      {spaces,
       {with("red=\"0.5\" green=\"0.5\" blue=\"0.5\" alpha=\"1\"")},
       "\"red\""},
      {spaces,
       {with("red=\"1\" green=\"1\" blue=\"1\" alpha=\"0.1234\"")},
       "\"alpha\""},
      {spaces, {with("red=\"1\" green=\"1\" blue=\"1\"")}, "without alpha"},
      // It loads in another space than with Apple's NIB.
      {spaces,
       {{"customColorSpace=\"sRGB\"",
         "customColorSpace=\"genericGamma22GrayColorSpace\""}},
       "\"customColorSpace\""},
  });
}

TEST("a table whose scroll view the views beside it size") {
  // The top and bottom of the second scroll view at those of the first and
  // third, below macOS 15.0.
  const std::pair<std::string, std::string> tied = {
      "</subviews>\n            </view>",
      "</subviews>\n<constraints>"
      "<constraint firstItem=\"scr-2\" firstAttribute=\"top\" "
      "secondItem=\"scr-1\" secondAttribute=\"bottom\" id=\"con-1\"/>"
      "<constraint firstItem=\"scr-3\" firstAttribute=\"top\" "
      "secondItem=\"scr-2\" secondAttribute=\"bottom\" id=\"con-2\"/>"
      "<constraint firstItem=\"scr-2\" firstAttribute=\"bottom\" "
      "secondItem=\"scr-4\" secondAttribute=\"top\" id=\"con-3\"/>"
      "</constraints>\n            </view>"};
  // A height that does not have to be the one of the document.
  const auto with = [](const std::string &height) {
    return std::make_pair(
        std::string("id=\"scr-2\">"),
        "id=\"scr-2\"><constraints><constraint firstAttribute=\"height\" " +
            height + " id=\"con-9\"/></constraints>");
  };
  const char *const message = "that the views beside it give";
  check({
      {"windows/tables.xib", {tied}, message},
      {"windows/tables.xib",
       {tied, with("relation=\"greaterThanOrEqual\" constant=\"1\"")},
       message},
      {"windows/tables.xib",
       {tied, with("constant=\"90\" placeholder=\"YES\"")},
       message},
      {"windows/tables.xib",
       {tied, with("constant=\"90\" priority=\"250\"")},
       message},
  });
}

TEST("runtime attributes and accessibility that were not measured") {
  const char *const inspector = "windows/inspector.xib";
  const char *const href = "type=\"string\" keyPath=\"href\" "
                           "value=\"https://example.org/a\"";
  check({
      {inspector, {{href, "type=\"number\" keyPath=\"href\""}},
       "of this type is not supported"},
      {inspector, {{href, "type=\"string\" keyPath=\"href\" value=\"\""}},
       "without a text"},
      {inspector, {{"keyPath=\"other\"", "keyPath=\"flag\""}},
       "that no other one has"},
      {inspector, {{"identifier=\"go-button\"", "title=\"T\""}},
       "\"title\""},
      {inspector,
       {{"keyPath=\"flag\" value=\"YES\"", "keyPath=\"flag\""}},
       "without a value"},
      // Notes of the author hold text only.
      {inspector,
       {{"<accessibility identifier=\"go-button\"",
         "<attributedString key=\"userComments\"><connections/>"
         "</attributedString><accessibility identifier=\"go-button\""}},
       "<attributedString key=\"userComments\">"},
      {"windows/prototypes.xib",
       {{"<connections><outlet property=\"textField\"",
         "<accessibility identifier=\"a\"/>"
         "<connections><outlet property=\"textField\""}},
       "in a view of a table"},
      {"menus/main.storyboard",
       {{"<menuItem title=\"App\" id=\"itm-1\">",
         "<menuItem title=\"App\" id=\"itm-1\">"
         "<accessibility identifier=\"a\"/>"}},
       "in storyboards of macOS"},
  });
}

TEST("names and kinds of resources") {
  check({
      {Named,
       {{"name=\"Background\"/>", "name=\"\"/>"},
        {"<namedColor name=\"Background\">", "<namedColor name=\"\">"}},
       "\"name\""},
      // Apple's ibtool converts the components then.
      {Named, {{" colorMatched=\"YES\"", ""}}, "\"name\""},
      {Safe,
       {{"<image name=\"Logo\" width=\"130\" height=\"130\"/>",
         "<image name=\"Logo\" width=\"130\" height=\"130\"/>"
         "<image name=\"Logo\" width=\"5\" height=\"5\"/>"}},
       "two resources \"Logo\""},
  });
}

TEST("connections of macOS need an id") {
  check({
      {"menus/menu.xib", {{" id=\"con-1\"", ""}}, "<outlet> without an id"},
      {"menus/main.storyboard",
       {{" id=\"con-1\"", ""}},
       "<action> without an id"},
      {"menus/main.storyboard",
       {{" id=\"con-3\"", ""}},
       "<outlet> without an id"},
  });
}

TEST("layout guides are two, each with its type") {
  check({
      {Guides,
       {{"<viewControllerLayoutGuide type=\"top\" id=\"top-00-001\"/>", ""},
        {"type=\"bottom\"", "type=\"top bottom\""}},
       "the top and the bottom guide"},
      {Guides,
       {{"type=\"bottom\"", "type=\"top\""}},
       "\"type\""},
  });
}

TEST("objects need an id") {
  check({
      {Guides, {{" id=\"con-00-001\"", ""}}, "<constraint> without an id"},
      {Guides,
       {{" id=\"top-00-001\"", ""}},
       "<viewControllerLayoutGuide> without an id"},
      {Guides,
       {{" id=\"bot-00-001\"", ""}},
       "<viewControllerLayoutGuide> without an id"},
      {Guides,
       {{" id=\"fr0-00-001\"", ""}},
       "<placeholder> without an id"},
      // No constraint names this safe area.
      {Named, {{" id=\"saf-00-001\"", ""}}, "without an id"},
  });
}

TEST("design names count only where they were measured") {
  check({
      {"menus/menu.xib",
       {{"<document ", "<document launchScreen=\"YES\" "}},
       "\"launchScreen\""},
      {Named,
       {{"launchScreen=\"YES\"", "launchScreen=\"anything\""}},
       "\"launchScreen\""},
  });
}

TEST("references between a controller and the views of its view") {
  check({
      {Safe,
       {{"secondItem=\"saf-00-001\" secondAttribute=\"centerY\"",
         "secondItem=\"vc0-00-001\" secondAttribute=\"centerY\""}},
       "<constraint> is not of a supported kind"},
  });
}

// Apple's tool crashes on the first ones.
TEST("split views that were not measured are refused") {
  const char *const splits = "windows/splits.xib";
  check({
      {splits,
       {{"<real value=\"200.5\"/>", ""}},
       "one holding priority for each view"},
      {splits,
       {{"<real value=\"200.5\"/>", "<real value=\"1001\"/>"}},
       "<real> is not supported"},
      {splits,
       {{"<real value=\"200.5\"/>", "<real value=\"1e-60\"/>"}},
       "<real> is not supported"},
      {splits,
       {{"<real value=\"200.5\"/>", "<real value=\"1000.0001\"/>"}},
       "<real> is not supported"},
      {splits,
       {{"<real value=\"200.5\"/>", "<real value=\"1e39\"/>"}},
       "<real> is not supported"},
      {splits,
       {{"<real value=\"200.5\"/>", "<real/>"}},
       "<real> is not supported"},
      {splits,
       {{"<customView  id=\"pan-3\">",
         "<customView  id=\"pan-3\" hidden=\"YES\">"}},
       "with a hidden view"},
  });
}

TEST("text views that were not measured are refused") {
  const char *const texts = "windows/texts.xib";
  const char *const minimum =
      "<size key=\"minSize\" width=\"180\" height=\"60\"/>";
  // The first view, of a fixed height instead of a resizable width.
  const char *const horizontal = "horizontallyResizable=\"YES\"";
  const char *const fixed =
      "horizontallyResizable=\"NO\" verticallyResizable=\"NO\"";
  check({
      {texts,
       {{minimum, "<size key=\"minSize\" width=\"-1\" height=\"60\"/>"}},
       "with this size"},
      {texts,
       {{minimum, "<size key=\"minSize\" width=\"180\"/>"}},
       "with this size"},
      {texts, {{" height=\"10000\"/>", "/>"}}, "with this size"},
      {texts,
       {{horizontal, fixed},
        {minimum, "<size key=\"minSize\" width=\"180\" height=\"61\"/>"}},
       "a minimum height above its own"},
      {texts,
       {{horizontal, "horizontallyResizable=\"NO\""},
        {"height=\"60\"/>\n                                    "
         "<autoresizingMask key=\"autoresizingMask\" widthSizable=\"YES\"",
         "height=\"60\"/>\n                                    "
         "<autoresizingMask key=\"autoresizingMask\" widthSizable=\"YES\" "
         "flexibleMaxX=\"YES\""}},
       "this autoresizing mask"},
  });
  // Another height than the scroll view gives, or a maximum below it: a view
  // of a fixed height, the latter from macOS 15.0 on.
  const std::string view = change(
      change(readData(texts), horizontal, fixed), "<document ",
      "<document useAutolayout=\"YES\" ");
  const struct {
    const char *old, *changed, *deployment, *message;
  } rows[] = {
      {"y=\"0.0\" width=\"180\" height=\"60\"/>",
       "y=\"0.0\" width=\"180\" height=\"61\"/>", "14.0",
       "of another height"},
      {"y=\"0.0\" width=\"180\" height=\"60\"/>",
       "y=\"0.0\" width=\"180\" height=\"59\"/>", "15.0",
       "of another height"},
      {"height=\"10000\"", "height=\"59\"", "15.0",
       "a maximum height below its own"},
  };
  for (const auto &row : rows) {
    const harness::Result result = harness::compile(
        "texts.xib", change(view, row.old, row.changed),
        {"--target-device", "mac", "--minimum-deployment-target",
         row.deployment});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, row.message);
  }
}

TEST("tab views that were not measured are refused") {
  const char *const tabs = "windows/tabs.xib";
  check({
      // The loop of the keyboard through the views is not known.
      {tabs,
       {{"id=\"tvv-1\"><rect key=\"frame\" x=\"10\" y=\"33\" width=\"160\" "
         "height=\"54\"/>",
         "id=\"tvv-1\"><rect key=\"frame\" x=\"10\" y=\"33\" width=\"160\" "
         "height=\"54\"/><subviews><customView id=\"sub-9\"><rect "
         "key=\"frame\" x=\"0\" y=\"0\" width=\"10\" "
         "height=\"10\"/></customView></subviews>"}},
       "with views in the view"},
      {tabs,
       {{"initialItem=\"itm-1\"", "initialItem=\"tvv-1\""}},
       "\"initialItem\""},
      {tabs,
       {{"width=\"160\" height=\"54\"", "width=\"161\" height=\"54\""}},
       "of another frame"},
  });
}

TEST("views in scroll views that were not measured are refused") {
  const char *const white = "<color key=\"backgroundColor\" white=\"1\" "
                            "alpha=\"1\" colorSpace=\"calibratedWhite\"/>";
  // Between the versions of Xcode that drop the white content view and those
  // that keep it.
  check({{"windows/scrolls.xib",
          {{"toolsVersion=\"11762\"", "toolsVersion=\"14250\""},
           {"<color key=\"backgroundColor\" name=\"textBackgroundColor\" "
            "catalog=\"System\" colorSpace=\"catalog\"/>",
            white},
           {"</subviews>", std::string("</subviews>") + white}},
          "both have a white background"}});
  const char *const views = "windows/scrollviews.xib";
  check({
      // One that is larger than its content view, one in a scroll view with
      // scrollers, and one in a content view that Apple's ibtool moves.
      {views,
       {{"width=\"300\" height=\"200\"/><autoresizingMask",
         "width=\"301\" height=\"200\"/><autoresizingMask"}},
       "with this view in it"},
      {views,
       {{"hasVerticalScroller=\"NO\"", "hasVerticalScroller=\"YES\""}},
       "with this view in it"},
      {views,
       {{"x=\"1\" y=\"1\" width=\"300\"", "x=\"1\" y=\"1\" width=\"299\""}},
       "with this view in it"},
  });
}

TEST("tables that were not measured are refused") {
  const char *const tables = "windows/tables.xib";
  check({
      // Apple's ibtool changes the widths of columns that do not fit, and of
      // stretched ones.
      {tables,
       {{"width=\"94\" minWidth", "width=\"95\" minWidth"}},
       "Apple's ibtool would resize"},
      // A last column that does not follow its table is not made narrower.
      {"windows/tablewidths.xib",
       {{"<tableColumnResizingMask key=\"resizingMask\" "
         "resizeWithTable=\"YES\"/>",
         "<tableColumnResizingMask key=\"resizingMask\" "
         "userResizable=\"YES\"/>"}},
       "Apple's ibtool would resize"},
      // Without its frame, the content view leaves the fit unknown.
      {"windows/tableexact.xib",
       {{"<rect key=\"frame\" x=\"1\" y=\"24\" width=\"400\" height=\"177\"/>",
         ""}},
       "content view without a frame"},
      // Columns that are just as wide as a content view which is narrower than
      // the table of the document.
      {"windows/tableexact.xib",
       {{"x=\"1\" y=\"24\" width=\"400\"", "x=\"1\" y=\"24\" width=\"390\""},
        {"width=\"197\" minWidth=\"10\"", "width=\"190\" minWidth=\"10\""}},
       "Apple's ibtool would resize"},
      // A column that reaches its smallest width before it is fitted again.
      {"windows/tableexact.xib",
       {{"x=\"1\" y=\"24\" width=\"400\"", "x=\"1\" y=\"24\" width=\"390\""},
        {"x=\"0\" y=\"0\" width=\"400\"", "x=\"0\" y=\"0\" width=\"390\""},
        {"tableStyle=\"plain\" columnResizing=\"NO\"",
         "tableStyle=\"fullWidth\""},
        {"width=\"197\" minWidth=\"0\"", "width=\"192\" minWidth=\"188\""},
        {"width=\"197\" minWidth=\"10\"", "width=\"192\" minWidth=\"10\""},
        {"userResizable=\"YES\"", "resizeWithTable=\"YES\""},
        {"userResizable=\"YES\"", "resizeWithTable=\"YES\""}},
       "Apple's ibtool would resize"},
      // A spacing that leaves a prototype view less than no width.
      {"windows/prototypecommon.xib",
       {{"tableStyle=\"plain\"", "tableStyle=\"inset\""},
        {"width=\"3\" height=\"2\"", "width=\"60\" height=\"2\""},
        {"width=\"100\" minWidth=\"40\"", "width=\"10\" minWidth=\"0\""}},
       "with such a size"},
      // Of the buttons, only check boxes were measured as cells of a column.
      {"windows/tablecheckboxes.xib",
       {{"type=\"check\"", "type=\"radio\""}},
       "\"type\""},
      {tables,
       {{"width=\"94\" minWidth=\"40\"", "width=\"94\" minWidth=\"95\""}},
       "\"minWidth\""},
      {tables, {{"maxWidth=\"1000\"", "maxWidth=\"50\""}}, "\"maxWidth\""},
      {tables, {{" maxWidth=\"1000\"", ""}}, "\"maxWidth\""},
      // Columns that Apple's ibtool narrows in a table that the document
      // gives another width than its content view.
      {"windows/tableresize.xib",
       {{"<rect key=\"frame\" x=\"0\" y=\"0\" width=\"200\" "
         "height=\"77\"/>",
         "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"190\" "
         "height=\"77\"/>"}},
       "Apple's ibtool would resize"},
      // A column with a fraction in its width or smallest width that reaches
      // that width.
      {"windows/tableresize.xib",
       {{"width=\"45\" minWidth=\"40\"", "width=\"44.5\" minWidth=\"40\""}},
       "Apple's ibtool would resize"},
      {"windows/tableresize.xib",
       {{"width=\"45\" minWidth=\"40\"", "width=\"45\" minWidth=\"40.5\""}},
       "Apple's ibtool would resize"},
      // A number that no float holds.
      {tables, {{"width=\"94\" minWidth", "width=\"1e100\" minWidth"}},
       "\"width\""},
      // Rounded, a width can leave its range.
      {tables,
       {{"width=\"60\" minWidth=\"40\"",
         "width=\"60.4\" minWidth=\"60.4\""}},
       "\"minWidth\""},
      // The highlight of a source list gives its style.
      {tables,
       {{"selectionHighlightStyle=\"regular\"",
         "selectionHighlightStyle=\"sourceList\""}},
       "\"selectionHighlightStyle\""},
      {tables,
       {{"rowSizeStyle=\"medium\"", "rowSizeStyle=\"automatic\""}},
       "\"rowSizeStyle\""},
      // A clip view without a list of its content.
      {tables,
       {{"id=\"clp-1\"><rect key=\"frame\" x=\"1\" y=\"24\" width=\"200\" "
         "height=\"77\"/><autoresizingMask key=\"autoresizingMask\" "
         "widthSizable=\"YES\" heightSizable=\"YES\"/><subviews>",
         "id=\"clp-1\"><rect key=\"frame\" x=\"1\" y=\"24\" width=\"200\" "
         "height=\"77\"/><autoresizingMask key=\"autoresizingMask\" "
         "widthSizable=\"YES\" heightSizable=\"YES\"/><subviews key=\"x\">"}},
       "another content than one text view, table or view"},
      {tables,
       {{"id=\"clp-1\"><rect key=\"frame\" x=\"1\" y=\"24\" width=\"200\" "
         "height=\"77\"/><autoresizingMask key=\"autoresizingMask\" "
         "widthSizable=\"YES\" heightSizable=\"YES\"/><subviews>",
         "id=\"clp-1\"><rect key=\"frame\" x=\"1\" y=\"24\" width=\"200\" "
         "height=\"77\"/><autoresizingMask key=\"autoresizingMask\" "
         "widthSizable=\"YES\" heightSizable=\"YES\"/><subviews/>"
         "<subviews key=\"x\">"}},
       "another content than one text view, table or view"},
      // Numbers that no integer holds.
      {tables,
       {{"width=\"202\" height=\"102\"", "width=\"1e20\" height=\"102\""}},
       "fractional or very large size"},
      {tables,
       {{"width=\"200\" height=\"23\"", "width=\"200\" height=\"1e20\""}},
       "of this height"},
      // The line amounts of the document have no effect, and are checked.
      {tables,
       {{"id=\"scr-1\"", "horizontalLineScroll=\"-1\" id=\"scr-1\""}},
       "\"horizontalLineScroll\""},
      {tables,
       {{"rowHeight=\"17\" headerView=\"hdr-1\"",
         "rowHeight=\"0\" headerView=\"hdr-1\""}},
       "\"rowHeight\""},
      {tables,
       {{" headerView=\"hdr-1\"", ""}},
       "that its table does not refer to"},
      {tables,
       {{"<color key=\"textColor\" name=\"headerTextColor\" "
         "catalog=\"System\" colorSpace=\"catalog\"/>",
         ""}},
       "without its two colors"},
  });
}

// Apple's ibtool leaves the scroll amounts out if rows and spacing give the
// usual ones, as other scroll views do.
TEST("a table with usual scroll amounts") {
  const harness::Result result = harness::compile(
      "tables.xib",
      harness::change(readData("windows/tables.xib"),
                      "rowHeight=\"17\" headerView=\"hdr-1\"",
                      "rowHeight=\"8\" headerView=\"hdr-1\""),
      {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
  CHECK_EQ(result.status, 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  const std::vector<std::string> objects = harness::getObjects(archive);
  for (size_t i = 0; i < objects.size(); ++i)
    if (objects[i].compare(0, 12, "NSScrollView") == 0) {
      CHECK_EQ(harness::get(archive, i, "NSScrollAmts"), "-");
      return;
    }
  FAIL("no scroll view");
}

TEST("prototype views that were not measured are refused") {
  const char *const views = "windows/prototypes.xib";
  check({
      // A second object with a connection of one kind.
      {views,
       {{"id=\"lbl-1-c\"><font key=\"font\" metaFont=\"system\"/>",
         "id=\"lbl-1-c\"><connections><outlet property=\"other\" "
         "destination=\"img-1\" id=\"con-9\"/></connections>"
         "<font key=\"font\" metaFont=\"system\"/>"}},
       "starts at another object"},
      {views,
       {{"destination=\"lbl-1\" id=\"con-1\"",
         "destination=\"-2\" id=\"con-1\""}},
       "leaves a prototype view"},
      {views, {{"type=\"push\"", "type=\"check\""}}, "of this type"},
      {views,
       {{"title=\"Cell\" id=\"lbl-1-c\"",
         "title=\"Cell\" editable=\"YES\" id=\"lbl-1-c\""}},
       "only supported as a label"},
      {views,
       {{"identifier=\"Third\"", "identifier=\"Name\""}},
       "identifier of another prototype"},
      // The view gets another width, so its subviews need both.
      {views,
       {{"fixedFrame=\"YES\" translatesAutoresizingMaskIntoConstraints="
         "\"NO\" id=\"lbl-2\"",
         "translatesAutoresizingMaskIntoConstraints=\"NO\" "
         "id=\"lbl-2\""}},
       "needs a fixed frame"},
      {views, {{"viewBased=\"YES\" ", ""}}, "needs to be view based"},
      // The views of the second column are higher than the table.
      {views,
       {{"width=\"80\" height=\"30\"", "width=\"80\" height=\"400\""}},
       "with this many prototype views"},
      // The NIB of a prototype view has the image view animate.
      {views,
       {{"image=\"NSActionTemplate\" id=\"img-1-c\"",
         "image=\"NSActionTemplate\" animates=\"NO\" id=\"img-1-c\""}},
       "\"animates\""},
      {views,
       {{"id=\"img-1\">", "id=\"img-1\" animates=\"YES\">"}},
       "\"animates\""},
      // A table in a prototype view; its own prototypes are not compiled.
      {views,
       {{"id=\"lbl-1-c\"><font key=\"font\" metaFont=\"system\"/>",
         "id=\"lbl-1-c\"><font key=\"font\" metaFont=\"system\"/>"
         "<tableView id=\"nst\"><tableColumns><tableColumn id=\"nsc\">"
         "<prototypeCellViews><tableCellView id=\"nsv\"/>"
         "</prototypeCellViews></tableColumn></tableColumns></tableView>"}},
       "in a prototype view is not supported"},
  });
}

// Below macOS 11.0, Apple's ibtool writes a second NIB for other styles.
TEST("outline views that were not measured are refused") {
  const char *const outlines = "windows/outlines.xib";
  check({
      // Apple's ibtool writes the key of the outline column in some runs only.
      {outlines,
       {{"outlineTableColumn=\"col-2-1\" ", ""}},
       "without an outline column"},
      {outlines,
       {{"outlineTableColumn=\"col-2-1\"", "outlineTableColumn=\"hdr-1\""}},
       "\"outlineTableColumn\""},
      // Above the minimum width of the outline column.
      {outlines,
       {{"indentationPerLevel=\"16\"", "indentationPerLevel=\"41\""}},
       "\"indentationPerLevel\""},
      // A source list with rows of the default size drops their spacing.
      {outlines,
       {{"rowSizeStyle=\"large\"", "rowSizeStyle=\"systemDefault\""}},
       "\"rowSizeStyle\""},
      {outlines,
       {{"rowSizeStyle=\"automatic\"", "rowSizeStyle=\"x\""}},
       "\"rowSizeStyle\""},
  });
}

// Apple's ibtool can make such a table higher than its scroll view.
TEST("too many prototype views in a column are refused") {
  std::string text = readData("windows/outlines.xib");
  const size_t start = text.find("<tableCellView identifier=\"I1\"");
  const std::string end = "</tableCellView>";
  const size_t stop = text.find(end, start) + end.size();
  REQUIRE(start != std::string::npos);
  std::string cells;
  for (int i = 0; i < 8; ++i) {
    std::string cell = text.substr(start, stop - start);
    for (size_t at = 0; (at = cell.find("id", at)) != std::string::npos;
         at += 2)
      if (cell.compare(at, 4, "id=\"") == 0 ||
          cell.compare(at, 11, "identifier=") == 0)
        cell.insert(cell.find('"', at) + 1, std::to_string(i));
    cells += cell;
  }
  text.insert(stop, cells);
  const harness::Result result = harness::compile(
      "outlines.xib", text,
      {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "with this many prototype views");
}

TEST("table styles are refused below macOS 11.0") {
  const harness::Result result = harness::compile(
      "tablestyles.xib", readData("windows/tablestyles.xib"),
      {"--target-device", "mac", "--minimum-deployment-target", "10.13"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "not supported below macOS 11.0");
}

TEST("a compiler that fails without a reason") {
  document::Problems problems;
  CHECK(!program::takeOutcome(false, problems));
  CHECK(!problems.empty());
  document::Problems none;
  CHECK(program::takeOutcome(true, none));
  CHECK(none.empty());
}

TEST("placeholder constraints that the frames do not meet, before 15.0") {
  const std::string xib =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<document type=\"com.apple.InterfaceBuilder3.Cocoa.XIB\" "
      "version=\"3.0\" targetRuntime=\"MacOSX.Cocoa\" "
      "propertyAccessControl=\"none\" useAutolayout=\"YES\">\n<objects>"
      "<customObject id=\"-2\" userLabel=\"File's Owner\" "
      "customClass=\"NSViewController\"/>"
      "<customObject id=\"-1\" userLabel=\"First Responder\" "
      "customClass=\"FirstResponder\"/>"
      "<customObject id=\"-3\" userLabel=\"Application\" "
      "customClass=\"NSObject\"/>"
      "<customView id=\"v\"><rect key=\"frame\" x=\"0.0\" y=\"0.0\" "
      "width=\"480\" height=\"270\"/><constraints><constraint "
      "firstAttribute=\"width\" constant=\"480\" placeholder=\"YES\" "
      "id=\"c\"/></constraints></customView></objects>\n</document>\n";
  const auto compile = [](const std::string &text, const char *target) {
    return harness::compile(
        "x.xib", text,
        {"--target-device", "mac", "--minimum-deployment-target", target});
  };
  CHECK_EQ(compile(xib, "14.0").status, 0);
  const std::string narrow =
      change(xib, "constant=\"480\"", "constant=\"300\"");
  const harness::Result result = compile(narrow, "14.0");
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is not supported before macOS 15.0");
  CHECK_EQ(compile(narrow, "15.0").status, 0);
  // A smaller view meets "at least", and not "at most".
  CHECK_EQ(compile(change(narrow, "constant=",
                          "relation=\"greaterThanOrEqual\" constant="),
                   "14.0")
               .status,
           0);
  CHECK_EQ(compile(change(narrow, "constant=",
                          "relation=\"lessThanOrEqual\" constant="),
                   "14.0")
               .status,
           1);
  // A ratio or a constraint of a lower priority gives no size.
  for (const char *other :
       {"<constraint firstAttribute=\"width\" secondItem=\"v\" "
        "secondAttribute=\"height\" multiplier=\"16:9\" id=\"o\"/>",
        "<constraint firstAttribute=\"width\" constant=\"480\" "
        "priority=\"250\" id=\"o\"/>"})
    CHECK_EQ(compile(change(narrow, "</constraints>",
                            std::string(other) + "</constraints>"),
                     "14.0")
                 .status,
             1);
  // Apple's ibtool rounds 300 away from such a frame.
  CHECK_EQ(compile(change(narrow, "width=\"480\"", "width=\"300.4\""), "14.0")
               .status,
           1);
  CHECK_EQ(compile(change(change(narrow, "width=\"480\"", "width=\"301\""),
                          "constant=\"300\"", "constant=\"300.5\""),
                   "14.0")
               .status,
           0);
}

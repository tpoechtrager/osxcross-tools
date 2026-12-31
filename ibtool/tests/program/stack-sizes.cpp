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

// Which views of a macOS stack view need a size of their own, on short
// documents.

#include <string>

#include "harness/nib-query.h"
#include "test-framework/test.h"

namespace {

const char *const Translates =
    "translatesAutoresizingMaskIntoConstraints=\"NO\" ";
const char *const Rect =
    "<rect key=\"frame\" x=\"0\" y=\"0\" width=\"40\" height=\"30\"/>";
const char *const Width =
    "<constraint firstAttribute=\"width\" constant=\"40\" id=\"own-w\"/>";
const char *const Height =
    "<constraint firstAttribute=\"height\" constant=\"30\" id=\"own-h\"/>";

std::string makeView(const std::string &element, const std::string &constraints,
                     const std::string &content = "",
                     const std::string &translates = Translates) {
  return "<" + element + " " + translates + "id=\"own\">" + Rect + content +
         "<constraints>" + constraints + "</constraints></" +
         element.substr(0, element.find(' ')) + ">";
}

// A window with a stack view that has 'view'; 'attribute' is its distribution.
std::string makeDocument(const std::string &view,
                         const std::string &attribute =
                             "distribution=\"fill\" ") {
  const std::string list = attribute.empty() ? "beginningViews" : "subviews";
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<document type=\"com.apple.InterfaceBuilder3.Cocoa.XIB\" "
         "version=\"3.0\" toolsVersion=\"23000\" "
         "targetRuntime=\"MacOSX.Cocoa\" propertyAccessControl=\"none\" "
         "useAutolayout=\"YES\"><objects>"
         "<customObject id=\"-2\" userLabel=\"File's Owner\" "
         "customClass=\"Controller\"/>"
         "<customObject id=\"-1\" userLabel=\"First Responder\" "
         "customClass=\"FirstResponder\"/>"
         "<customObject id=\"-3\" userLabel=\"Application\" "
         "customClass=\"NSObject\"/>"
         "<window title=\"W\" id=\"win-1\"><windowStyleMask "
         "key=\"styleMask\" titled=\"YES\" resizable=\"YES\"/>"
         "<rect key=\"contentRect\" x=\"283\" y=\"311\" width=\"300\" "
         "height=\"200\"/><rect key=\"screenRect\" x=\"0\" y=\"0\" "
         "width=\"1440\" height=\"877\"/><view key=\"contentView\" "
         "id=\"vie-1\"><rect key=\"frame\" x=\"0\" y=\"0\" width=\"300\" "
         "height=\"200\"/><autoresizingMask key=\"autoresizingMask\" "
         "widthSizable=\"YES\" heightSizable=\"YES\"/>"
         "<subviews><stackView " +
         attribute +
         "orientation=\"horizontal\" alignment=\"top\" "
         "horizontalStackHuggingPriority=\"250\" "
         "verticalStackHuggingPriority=\"250\" "
         "translatesAutoresizingMaskIntoConstraints=\"NO\" id=\"stk-1\">"
         "<rect key=\"frame\" x=\"20\" y=\"70\" width=\"40\" height=\"30\"/>"
         "<" +
         list + ">" + view + "</" + list +
         "><visibilityPriorities><integer value=\"1000\"/>"
         "</visibilityPriorities><customSpacing>"
         "<real value=\"3.4028234663852886e+38\"/></customSpacing>"
         "</stackView></subviews><constraints>"
         "<constraint firstItem=\"stk-1\" firstAttribute=\"leading\" "
         "secondItem=\"vie-1\" secondAttribute=\"leading\" constant=\"20\" "
         "id=\"c-1\"/><constraint firstItem=\"stk-1\" "
         "firstAttribute=\"top\" secondItem=\"vie-1\" secondAttribute=\"top\" "
         "constant=\"100\" id=\"c-2\"/></constraints></view></window>"
         "</objects></document>";
}

harness::Result compile(const std::string &document) {
  return harness::compile(
      "stack.xib", document,
      {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
}

void checkAccepted(const std::string &document) {
  const harness::Result result = compile(document);
  CHECK_EQ(result.status, 0);
}

void checkRefused(const std::string &document, const char *message) {
  const harness::Result result = compile(document);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, message);
}

const char *const Unsized = "without a width and height constraint of its own";
const char *const Unfitting = "of another size than its constraints";

const char *const NoImage =
    "<imageCell key=\"cell\" refusesFirstResponder=\"YES\" "
    "alignment=\"left\" imageScaling=\"proportionallyDown\" id=\"cel-1\"/>";
const char *const Button =
    "<buttonCell key=\"cell\" type=\"push\" title=\"B\" "
    "bezelStyle=\"rounded\" alignment=\"center\" id=\"cel-1\">"
    "<font key=\"font\" metaFont=\"system\"/></buttonCell>";
const char *const Label =
    "<textFieldCell key=\"cell\" lineBreakMode=\"clipping\" title=\"L\" "
    "id=\"cel-1\"><font key=\"font\" metaFont=\"system\"/></textFieldCell>";

// 'attribute' of the view itself with these further attributes.
std::string makeConstraint(const std::string &attribute, int constant,
                           const std::string &id,
                           const std::string &further = "") {
  return "<constraint firstAttribute=\"" + attribute + "\" constant=\"" +
         std::to_string(constant) + "\" " + further + "id=\"" + id + "\"/>";
}

} // unnamed namespace

TEST("a view of a stack view needs a width and height constraint") {
  const std::string both = std::string(Width) + Height;
  for (const char *element : {"customView", "visualEffectView"}) {
    ut::Context context(element);
    checkAccepted(makeDocument(makeView(element, both)));
    checkRefused(makeDocument(makeView(element, "")), Unsized);
    checkRefused(makeDocument(makeView(element, Width)), Unsized);
    checkRefused(makeDocument(makeView(element, Height)), Unsized);
  }
  checkAccepted(makeDocument(makeView("imageView", both, NoImage)));
  checkRefused(makeDocument(makeView("imageView", "", NoImage)), Unsized);
}

TEST("the constraints of the subviews of a view do not give it a size") {
  const std::string content =
      "<subviews><customView id=\"sub-1\">" + std::string(Rect) +
      "</customView></subviews>";
  checkRefused(
      makeDocument(makeView(
          "customView",
          makeConstraint("width", 40, "own-w", "firstItem=\"sub-1\" ") +
              makeConstraint("height", 30, "own-h", "firstItem=\"sub-1\" "),
          content)),
      Unsized);
  checkAccepted(makeDocument(makeView(
      "customView",
      makeConstraint("width", 40, "own-w", "firstItem=\"own\" ") + Height,
      content)));
}

TEST("the constraints of a view of a stack view are required equalities") {
  const std::string view = makeView("customView", std::string(Width) + Height);
  for (const char *attribute :
       {"priority=\"999\" ", "priority=\"0999\" ", "placeholder=\"NO\" "}) {
    ut::Context context(attribute);
    checkAccepted(makeDocument(harness::change(
        view, "id=\"own-w\"", std::string(attribute) + "id=\"own-w\"")));
  }
  for (const char *attribute :
       {"priority=\"998\" ", "relation=\"lessThanOrEqual\" ",
        "relation=\"greaterThanOrEqual\" ", "placeholder=\"YES\" "}) {
    ut::Context context(attribute);
    checkRefused(makeDocument(harness::change(
                     view, "id=\"own-w\"",
                     std::string(attribute) + "id=\"own-w\"")),
                 Unsized);
  }
}

TEST("every constraint of a view of a stack view has to fit its frame") {
  // In either order.
  const auto check = [](const std::string &further, int constant, bool fits) {
    const std::string other =
        makeConstraint("width", constant, "own-x", further);
    for (const std::string &widths : {Width + other, other + Width}) {
      ut::Context context(further + std::to_string(constant));
      const std::string document =
          makeDocument(makeView("customView", widths + Height));
      if (fits)
        checkAccepted(document);
      else
        checkRefused(document, Unfitting);
    }
  };
  check("priority=\"999\" ", 40, true);
  check("priority=\"999\" ", 47, false);
  check("placeholder=\"YES\" ", 47, false);
  // Beside a required one these change nothing.
  check("priority=\"750\" ", 47, true);
  check("relation=\"greaterThanOrEqual\" ", 30, true);

  const auto ratio = [](const char *multiplier) {
    return makeDocument(makeView(
        "customView",
        std::string(Width) + Height +
            "<constraint firstAttribute=\"width\" secondItem=\"own\" "
            "secondAttribute=\"height\" multiplier=\"" +
            multiplier + "\" id=\"own-r\"/>"));
  };
  checkAccepted(ratio("4:3"));
  checkRefused(ratio("2:1"), Unfitting);
}

TEST("a control with a constraint has the size of it in a stack view") {
  checkAccepted(makeDocument(makeView("button", Width, Button)));
  checkRefused(makeDocument(makeView(
                   "button", makeConstraint("width", 100, "own-w"), Button)),
               Unfitting);
  // Nothing else gives the width.
  checkRefused(makeDocument(makeView("button",
                                     makeConstraint("width", 100, "own-w",
                                                    "priority=\"750\" "),
                                     Button)),
               Unfitting);
  // The frame of a text field is 4 points wider.
  checkAccepted(makeDocument(
      makeView("textField", makeConstraint("width", 36, "own-w"), Label)));
  checkRefused(makeDocument(makeView("textField", Width, Label)), Unfitting);
  // Without a distribution the stack view has the size of the constraint.
  checkRefused(makeDocument(makeView("customView",
                                     makeConstraint("width", 47, "own-w")),
                            ""),
               Unfitting);
}

TEST("a nested stack view without a distribution needs a size") {
  const std::string content =
      "<beginningViews><customView id=\"sub-1\">" + std::string(Rect) +
      "</customView></beginningViews>";
  const char *const attributes =
      "stackView orientation=\"horizontal\" alignment=\"top\" "
      "horizontalStackHuggingPriority=\"250\" "
      "verticalStackHuggingPriority=\"250\"";
  checkRefused(makeDocument(makeView(attributes, "", content)), Unsized);
  checkAccepted(makeDocument(
      makeView(attributes, std::string(Width) + Height, content)));
}

TEST("some views of a stack view have a size without constraints") {
  // Controls, and views that keep their frame by their autoresizing mask.
  checkAccepted(makeDocument(makeView("button", "", Button)));
  checkAccepted(makeDocument(makeView("customView", "", "", "")));
  // Without a distribution the views are not laid out.
  checkAccepted(makeDocument(makeView("customView", ""), ""));
  checkRefused(makeDocument(makeView("imageView", "", NoImage), ""), Unsized);
}

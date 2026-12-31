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

#include "uikit/text-input.h"

#include <string>

namespace uikit {

namespace {

const document::Choice Alignments[] = {{"left", 0},      {"center", 1},
                                       {"right", 2},     {"justified", 3},
                                       {"natural", 4},   {nullptr, 0}};

const document::Choice Capitalizations[] = {{"none", 0},
                                            {"words", 1},
                                            {"sentences", 2},
                                            {"allCharacters", 3},
                                            {nullptr, 0}};

// "default", "no" and "yes", which UIKit counts like this.
const document::Choice YesNo[] = {
    {"default", 0}, {"no", 1}, {"yes", 2}, {nullptr, 0}};

const document::Choice KeyboardTypes[] = {{"default", 0},
                                          {"alphabet", 1},
                                          {"numbersAndPunctuation", 2},
                                          {"URL", 3},
                                          {"numberPad", 4},
                                          {"phonePad", 5},
                                          {"namePhonePad", 6},
                                          {"emailAddress", 7},
                                          {"decimalPad", 8},
                                          {"twitter", 9},
                                          {"webSearch", 10},
                                          {nullptr, 0}};

// Apple's ibtool writes the same for dark and alert.
const document::Choice Appearances[] = {
    {"default", 0}, {"alert", 1}, {"dark", 1}, {"light", 2}, {nullptr, 0}};

const document::Choice ReturnKeys[] = {
    {"default", 0}, {"go", 1},   {"google", 2}, {"join", 3},
    {"next", 4},    {"route", 5}, {"search", 6}, {"send", 7},
    {"yahoo", 8},   {"done", 9},  {"emergencyCall", 10},
    {"continue", 11}, {nullptr, 0}};

// The measured content types. The NIB has the text of the document.
const char *const ContentTypes[] = {
    "email",       "emailAddress",  "name",     "new-password", "newPassword",
    "oneTimeCode", "one-time-code", "password", "tel",          "url",
    "username"};

} // unnamed namespace

int64_t readTextAlignment(document::Reader &reader) {
  return reader.choice("textAlignment", Alignments, 0);
}

void setTextInputTraits(document::Reader &reader, resources::Object &view,
                        int64_t usual, bool takesSecure,
                        nib::Builder &builder) {
  const document::Node *node =
      reader.child("textInputTraits", "textInputTraits");
  if (!node) {
    if (usual != 0)
      view.setInteger("UIAutocapitalizationType", 0);
    return;
  }
  document::Reader traits(*node, builder.getPass().problems);
  const auto set = [&](const char *attribute, const document::Choice *choices,
                       const char *key) {
    if (const int64_t value = traits.choice(attribute, choices, 0))
      view.setInteger(key, value);
  };

  const int64_t capitalization =
      traits.choice("autocapitalizationType", Capitalizations, 0);
  if (capitalization != usual)
    view.setInteger("UIAutocapitalizationType", capitalization);
  int64_t correction = traits.choice("autocorrectionType", YesNo, 0);
  // A secure field does not correct, whatever the document says.
  if (takesSecure && traits.flag("secureTextEntry", false)) {
    correction = 1;
    view.setBoolean("UISecureTextEntry", true);
    view.setInteger("UITextInlinePredictionType", 1);
  }
  if (correction)
    view.setInteger("UIAutocorrectionType", correction);
  set("spellCheckingType", YesNo, "UISpellCheckingType");
  set("keyboardType", KeyboardTypes, "UIKeyboardType");
  set("keyboardAppearance", Appearances, "UIKeyboardAppearance");
  set("returnKeyType", ReturnKeys, "UIReturnKeyType");
  if (traits.flag("enablesReturnKeyAutomatically", false))
    view.setBoolean("UIEnablesReturnKeyAutomatically", true);
  set("smartDashesType", YesNo, "UITextSmartDashesType");
  set("smartQuotesType", YesNo, "UITextSmartQuotesType");
  set("smartInsertDeleteType", YesNo, "UITextSmartInsertDeleteType");
  if (traits.has("textContentType")) {
    const std::string type = traits.text("textContentType", "");
    bool measured = false;
    for (const char *known : ContentTypes)
      measured |= type == known;
    if (!measured)
      traits.refuse("textContentType");
    view.setObject("UITextContentType",
                   builder.getGraph().text("NSString", type));
  }
}

} // namespace uikit

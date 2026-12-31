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

#ifndef OSXCROSS_IBTOOL_APPKIT_ELEMENTS_H
#define OSXCROSS_IBTOOL_APPKIT_ELEMENTS_H

// The elements of macOS documents that become objects, and their functions.

#include <cstddef>
#include <map>
#include <string>

#include "nib/builder.h"

namespace appkit {

extern const nib::Element Elements[];
extern const size_t ElementCount;

// objects.cpp
resources::Object *createApplication(document::Reader &reader,
                                     const nib::Element &element,
                                     nib::Builder &builder);
void fillApplication(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);
resources::Object *createCustomObject(document::Reader &reader,
                                      const nib::Element &element,
                                      nib::Builder &builder);
resources::Object *createUserDefaultsController(document::Reader &reader,
                                                const nib::Element &element,
                                                nib::Builder &builder);

// windows.cpp
resources::Object *createWindow(document::Reader &reader,
                                const nib::Element &element,
                                nib::Builder &builder);
void fillWindow(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);

// views.cpp
void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder);
resources::Object *createCustomView(document::Reader &reader,
                                    const nib::Element &element,
                                    nib::Builder &builder);
void fillCustomView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);

// buttons.cpp
void fillButton(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);
void fillButtonCell(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);

// text-fields.cpp
void fillTextField(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);
void fillTextFieldCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

// sliders.cpp
void fillSlider(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);
void fillSliderCell(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);
void fillStepper(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder);
void fillStepperCell(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

void fillSecureTextField(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);
void fillSecureTextFieldCell(document::Reader &reader,
                             resources::Object &object, nib::Builder &builder);

void fillComboBox(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder);
void fillComboBoxCell(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder);

void fillSearchField(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);
void fillSearchFieldCell(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);

// matrices.cpp
void fillMatrix(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);

// segments.cpp
void fillSegmentedControl(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder);
void fillSegmentedCell(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

// text-fields.cpp
void fillTokenField(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);
void fillTokenFieldCell(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder);

// images.cpp
void fillImageView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);
void fillImageCell(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);

// scroll-views.cpp
void fillScrollView(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);
void fillClipView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder);
void fillScroller(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder);

// tables.cpp
void fillTableView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);
void fillTableHeaderView(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);

// table-columns.cpp
void fillTableColumn(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

// split-views.cpp
void fillSplitView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);

// tab-views.cpp
void fillTabView(document::Reader &reader, resources::Object &object,
                 nib::Builder &builder);
void fillTabViewItem(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);

// text-views.cpp
void fillTextView(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder);

// menus.cpp: a pop-up button shows the title of its selected item.
std::string readItemTitle(document::Reader &reader);

// What the element around a <menu> says to its items.
struct MenuNote : nib::Note {
  // What a pop-up button gives an item instead of what the item says.
  struct Item {
    int64_t state; // NSState
    bool hidden;
  };
  resources::Object *popUpCell = nullptr; // null for other menus
  std::map<const document::Node *, Item> items; // of a pop-up button
  bool disabled = false;                        // the menu of a separator
};

// pop-up-buttons.cpp
void fillPopUpButton(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder);
void fillPopUpButtonCell(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);

// stack-views.cpp: only a stack view without views in it.
void fillStackView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);

// progress-indicators.cpp
void fillProgressIndicator(document::Reader &reader, resources::Object &object,
                           nib::Builder &builder);

// visual-effect-views.cpp
void fillVisualEffectView(document::Reader &reader, resources::Object &object,
                          nib::Builder &builder);

// boxes.cpp
void fillBox(document::Reader &reader, resources::Object &object,
             nib::Builder &builder);

// menus.cpp
void fillMenu(document::Reader &reader, resources::Object &object,
              nib::Builder &builder);
void fillMenuItem(document::Reader &reader, resources::Object &object,
                  nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_ELEMENTS_H

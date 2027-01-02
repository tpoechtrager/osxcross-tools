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

#ifndef OSXCROSS_IBTOOL_UIKIT_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_VIEWS_H

// What all views have, and UIView.

#include <initializer_list>
#include <vector>

#include "nib/builder.h"
#include "uikit/colors.h"

namespace uikit {

// Without the element, the right and the bottom margin are flexible. A view
// that says that it does not translate its mask ('untranslated') gets those
// whatever it says, at the top and in a storyboard.
void setAutoresizingMask(document::Reader &reader, resources::Object &view,
                         nib::Builder &builder, bool untranslated);

// The content modes of views.
extern const document::Choice ContentModes[];

// The bounds and the center of a view with this frame.
void setGeometry(document::Reader &reader, resources::Object &view,
                 const nib::Rect &rect);

// What a view draws with, which generated views have too, and hidden ones.
void setDrawing(resources::Object &view, bool hidden = false);

// The last values of a view that has no other ones of its own.
void setClosing(resources::Object &view);

// The name for nib::Builder::getNamed() of UINibTraitStorageListsKey, which is
// made before the views are compiled.
extern const char *const TraitStoragesName;

// Where a class of view differs from others.
struct Usual {
  // The hugging priorities of the class, which are not written. Without the
  // attribute, a view of the document has 250 whatever its class has.
  int64_t horizontalHugging = 250;
  int64_t verticalHugging = 250;
  double minimumHeight = 0; // Apple's ibtool makes a lower frame this high
  bool writesHidden = true;
  bool clips = true; // whether clipsSubviews is written
  bool opaque = true; // whether an opaque view says so
  bool margins = true; // whether layout margins of the document are supported
  const char *tintKey = nullptr; // gets the tint color, too
  Background background = Background::VIEW;
};

// Gives 'view' its place, as the table of frames has it, and what every view
// has. False, with a problem, without a frame.
bool setViewValues(document::Reader &reader, resources::Object &view,
                   nib::Builder &builder, const Usual &usual);

resources::Object *makeList(nib::Builder &builder,
                            const std::vector<resources::Object *> &items);

// The data of a point, a size or four margins: a 7 and the doubles.
util::Bytes packDoubles(std::initializer_list<double> values);

// The objects of the <subviews> of 'reader'.
std::vector<resources::Object *> compileSubviews(document::Reader &reader,
                                                nib::Builder &builder);

// What a view has in it.
struct Content {
  std::vector<resources::Object *> children, constraints;
  // The element that lists the constraints, if it is not the view itself: the
  // cell of an anonymous content view.
  const document::Node *constraintOwner = nullptr;
  // The items of the constraints.
  std::vector<const document::Node *> named;
};

// Compiles the subviews and the constraints of 'reader', in this order.
Content compileContent(document::Reader &reader, nib::Builder &builder);

// What some views have in addition: the guides that are listed without a view,
// and the old layout guides of a controller's view with their constraints.
struct Additions {
  std::vector<resources::Object *> guides, supports, supportConstraints;
};

// The <viewLayoutGuide key="safeArea"> of 'reader', or null. A document has to
// use safe areas to have one.
const document::Node *readSafeArea(document::Reader &reader,
                                   nib::Builder &builder);

// Lists 'guide', from readSafeArea() and possibly null, for 'view': as a guide
// without a view, and the view has it if one of its own constraints uses it.
void addSafeArea(const document::Node *guide, resources::Object &view,
                 const Content &content, Additions &additions,
                 nib::Builder &builder);

// addSafeArea() for a view other than a <view>.
void addUnusedSafeArea(const document::Node &node, resources::Object &view,
                       const Content &content, Additions &additions,
                       nib::Builder &builder);

// Puts 'content' into 'view', the object of 'node', and lists its objects.
void setContent(const document::Node &node, resources::Object &view,
                const Content &content, const Additions &additions,
                nib::Builder &builder);

// The safe area and the constraints of a view without subviews, such as a
// table view.
void setSafeAreaContent(document::Reader &reader, resources::Object &view,
                        nib::Builder &builder);

// An <inset> of this name.
struct Inset {
  double left = 0, top = 0, right = 0, bottom = 0;
};

// False without one.
bool readInset(document::Reader &reader, const char *key,
               nib::Builder &builder, Inset &inset);

// The <inset key="separatorInset"> of a cell or a table view, which is written
// whenever it is there, also if it is all zero. Returns the left side.
double setSeparatorInset(document::Reader &reader, resources::Object &view,
                         nib::Builder &builder);

// The constraints of a view without subviews.
void setOwnConstraints(const document::Node &node, resources::Object &view,
                       nib::Builder &builder);

// The create function of views: the class of the element, or a class swapper
// that makes the custom class in its place.
resources::Object *makeViewObject(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder);

// The create function of <view>, which as the content view of a visual effect
// view has a class of its own.
resources::Object *makeView(document::Reader &reader,
                            const nib::Element &element,
                            nib::Builder &builder);

// A <containerView>, which is a plain view.
void fillContainerView(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);
// The fill function of <view>.
void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_VIEWS_H

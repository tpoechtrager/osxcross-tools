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

#ifndef OSXCROSS_IBTOOL_UIKIT_COLLECTION_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_COLLECTION_VIEWS_H

// UICollectionView without prototypes, and its layouts.

#include "nib/builder.h"

namespace uikit {

// The fill functions of <collectionView>, of <collectionViewFlowLayout> and of
// a <collectionViewLayout> of a custom class.
void fillCollectionView(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder);
void fillFlowLayout(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);
void fillCustomLayout(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_COLLECTION_VIEWS_H

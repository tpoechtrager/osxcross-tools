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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_COMPILE_SYMBOL_NAMES_H
#define OSXCROSS_ACTOOL_COMPILE_SYMBOL_NAMES_H

// The names that Apple's actool 27.3 gives to the generated symbols of an
// asset, as measured. Letters outside of Latin, Greek and Cyrillic count as
// letters without case.

#include <string>

namespace compile {

// The Swift symbol of an asset: "Brand Color 2" is "brandColor2". Empty if
// the name has no letter and no digit.
std::string getSwiftAssetSymbol(const std::string &name);

// The Swift enum of a namespace.
std::string getSwiftNamespaceSymbol(const std::string &name);

// The Objective-C form of a component of a name, without the prefix:
// "brand-color" is "BrandColor". Empty if nothing is left.
std::string getObjcSymbol(const std::string &name);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_SYMBOL_NAMES_H

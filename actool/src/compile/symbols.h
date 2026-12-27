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

#ifndef OSXCROSS_ACTOOL_COMPILE_SYMBOLS_H
#define OSXCROSS_ACTOOL_COMPILE_SYMBOLS_H

// The files with generated asset symbols, as Apple's actool 27.3 writes them.

#include <string>
#include <vector>

namespace compile {

enum SymbolKind { COLOR_SYMBOL, IMAGE_SYMBOL, SYMBOL_SET_SYMBOL };

// An asset that the app can name in its code.
struct SymbolAsset {
  SymbolKind kind;
  std::string name;    // with the namespaces: "Icons/Gear"
  std::string catalog; // the path of the catalog
  std::string path;    // in the catalog: "Icons/Gear.imageset"
};

// The UI frameworks that get accessors.
struct SymbolFrameworks {
  bool appKit;
  bool uiKit;
  bool swiftUI;
};

// Without 'extensions' only the resources are declared. With 'backDeploy',
// for systems before macOS 14 and iOS 17, the file declares the resource types
// itself. Assets that get no Swift symbol, because a namespace beside them has
// their name, are added to 'dropped'.
std::string makeSwiftSymbols(const std::vector<SymbolAsset> &assets,
                             bool extensions, SymbolFrameworks frameworks,
                             bool backDeploy,
                             std::vector<std::string> *dropped);

std::string makeObjcSymbols(const std::vector<SymbolAsset> &assets,
                            const std::string &bundleId);

// A property list. Assets whose path XML cannot hold are left out and added
// to 'skipped'.
std::string makeSymbolIndex(const std::vector<SymbolAsset> &assets,
                            std::vector<std::string> *skipped);

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_SYMBOLS_H

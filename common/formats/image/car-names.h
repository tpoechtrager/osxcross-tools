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

#ifndef OSXCROSS_COMMON_FORMATS_IMAGE_CAR_NAMES_H
#define OSXCROSS_COMMON_FORMATS_IMAGE_CAR_NAMES_H

// The names in a compiled asset catalog (car.h). Each name of an asset has an
// identifier of 16 bits, which is a hash of the name unless another name has
// it. Names that differ only in the normalization of Unicode are the same.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace image {

// Not empty, valid UTF-8 and without NUL. The other functions take only such
// names.
bool checkCarName(const std::string &name, std::string &error);

// The name in NFC, with the tables of Unicode 17. The hash of our files is
// that of this form; actool hashes the form that the name has on disk.
std::string composeCarName(const std::string &name);

// The name in NFD, as actool writes the names of assets.
std::string decomposeCarName(const std::string &name);

// The identifier of a name that shares it with no other one, never 0.
uint16_t hashCarName(const std::string &name);

// The number of a locale. actool hashes it as it is written, so the composed
// and the decomposed form of a name have different numbers.
uint16_t hashCarLocale(const std::string &locale);

// Gives each name its identifier; the keys of the map are the names in NFC.
// Of the names with the same hash, the first one in the order of their bytes
// gets it. The other names then get, in the same order, the next number that
// is free. actool also gives the hash to the first name, but it is not known
// how it chooses the other numbers; a lookup goes through the facets, so the
// number does not matter. The result does not depend on the order of 'names'.
// Fails for more than 65535 names.
bool assignCarIdentifiers(const std::vector<std::string> &names,
                          std::map<std::string, uint16_t> &identifiers,
                          std::string &error);

} // namespace image

#endif // OSXCROSS_COMMON_FORMATS_IMAGE_CAR_NAMES_H

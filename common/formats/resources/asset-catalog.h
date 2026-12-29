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

#ifndef OSXCROSS_COMMON_FORMATS_RESOURCES_ASSET_CATALOG_H
#define OSXCROSS_COMMON_FORMATS_RESOURCES_ASSET_CATALOG_H

// Reads asset catalogs (.xcassets) into their sets. The reader chooses no
// images for a platform and reads no image data.
//
// Nothing is skipped silently: every folder, file, key and value is either
// in the result or in a problem. The exceptions are design-time entries:
// .DS_Store and "._" files, and "author" and "version" of "info".
//
// Catalogs are input from strangers. Symbolic links below a catalog and names
// with a backslash are refused, and a set can refer only to regular files in
// its own folder. The path of a catalog itself may be a link. A catalog that
// another process changes while it is read is not defended against.
//
// A folder is a set, or is refused as a set of an unsupported type, if the
// text after its last dot consists of ASCII letters and either ends in "set" or
// names another type of set, such as "icon". All other folders, such as
// "My.Icons", are groups.

#include <cstddef>
#include <string>
#include <vector>

namespace resources {

enum CatalogSetType {
  SET_COLOR,         // .colorset
  SET_IMAGE,         // .imageset
  SET_APP_ICON,      // .appiconset
  SET_DATA,          // .dataset
  SET_ICONSET,       // .iconset, which has no Contents.json
  SET_STICKERS_ICON, // .stickersiconset, the icon of an iMessage app
  SET_UNSUPPORTED    // anything else; it has no entries
};

enum CatalogProblemClass {
  PROBLEM_UNSUPPORTED_TYPE,  // a set of a type that is not handled
  PROBLEM_UNSUPPORTED_VALUE, // a key or a value that is not handled
  PROBLEM_DAMAGED,           // input that cannot be read or makes no sense
  PROBLEM_UNASSIGNED_CHILD,  // a file or an entry that belongs to nothing
  PROBLEM_MISSING_FILE,      // a file that a set refers to
  PROBLEM_MISSING_INPUT,     // a catalog that cannot be read
  PROBLEM_UNSAFE_PATH,       // a symbolic link or a name outside the set
  PROBLEM_DUPLICATE_NAME,    // two sets of one type with the same name
  PROBLEM_LIMIT,             // more or larger input than is read
  PROBLEM_FILTERED           // for callers: left out by their selection
};

struct CatalogProblem {
  CatalogProblemClass type;
  std::string location; // as actool writes it: "<catalog>:./<set>..."
  std::string message;  // one sentence
  std::string set;      // the name of the set; empty for none
  std::string file;     // the file concerned; empty for none
  std::string key;      // such as "images[1].idiom"; empty for none
  std::string value;    // the value of the key; empty for none. The number
                        // of the children for unassigned children.
};

// How a number is written, which decides what it means: in a color, "1" is
// 1/255, "1.0" is 1 and "0x01" is 1/255.
enum CatalogNumberForm {
  NUMBER_ABSENT,
  NUMBER_INTEGER, // "18"
  NUMBER_DECIMAL, // "1.000"
  NUMBER_HEX,     // "0xFF"
  NUMBER_JSON     // a number of JSON, not a string
};

struct CatalogNumber {
  std::string text;
  CatalogNumberForm form = NUMBER_ABSENT;
};

// A color of a color set: components in a color space, or the name of a
// system color.
struct CatalogColor {
  std::string colorSpace; // "srgb", "display-p3", ...
  std::string platform;   // of a system color: "ios", "universal", ...
  std::string reference;  // "systemBlueColor"; empty for components
  CatalogNumber red, green, blue, white, alpha;
};

struct CatalogAppearance {
  std::string appearance; // "luminosity" or "contrast"
  std::string value;      // "light", "dark", "tinted" or "high"
};

// The "resizing" of an image (slicing).
struct CatalogResizing {
  std::string mode;       // "9-part", "3-part-horizontal", "3-part-vertical"
  std::string centerMode; // "tile" or "stretch"; empty if not given
  CatalogNumber centerWidth, centerHeight;
  CatalogNumber top, left, bottom, right; // the cap insets
};

enum CatalogFileStatus {
  ENTRY_NO_FILE,      // the entry has no "filename"
  ENTRY_FILE_FOUND,   // 'filename' is the file
  ENTRY_FILE_MISSING, // the set has no such file
  ENTRY_FILE_REFUSED  // empty, unsafe, a link or not a regular file
};

// One element of "images", "colors" or "data". The strings are as written and
// empty if the key is absent.
struct CatalogEntry {
  // In the array of the Contents.json, which may differ from the one in
  // CatalogSet::entries; in a .iconset the number of the file.
  size_t index = 0;
  // A regular file in the folder of the set if fileStatus is ENTRY_FILE_FOUND,
  // else empty.
  std::string filename;
  std::string requestedFile; // "filename" as written
  CatalogFileStatus fileStatus = ENTRY_NO_FILE;
  std::string idiom;    // "universal", "mac", "iphone", "ipad", ...
  std::string platform; // "ios" or "watchos" (app icons)
  int scale = 0;        // 1, 2 or 3; 0 if not given
  std::string size;     // "16x16" (app icons)
  std::string subtype;
  std::string role;
  std::string screenWidth;
  std::vector<CatalogAppearance> appearances;
  std::string displayGamut;      // "sRGB" or "display-P3"
  std::string languageDirection; // "left-to-right" or "right-to-left"
  std::string widthClass;        // "compact" or "regular"
  std::string heightClass;
  std::string graphicsFeatureSet;
  std::string memory;
  std::string locale;
  std::string dataType; // "universal-type-identifier" (data sets)
  bool unassigned = false;
  bool hasColor = false;
  CatalogColor color;
  bool hasResizing = false;
  CatalogResizing resizing;
};

struct CatalogSet {
  CatalogSetType type = SET_UNSUPPORTED;
  std::string suffix; // of the folder, without the dot: "imageset"
  std::string name;   // with the namespaces: "Icons/Gear"
  size_t catalog = 0; // the index of the catalog
  std::string path;   // in the catalog: "Icons/Gear.imageset"
  std::string folder; // the path of the folder, to open the files
  std::vector<CatalogEntry> entries;

  // The "properties". templateIntent is "template", "original" or empty; it
  // is also taken from "info", which actool honors. That of the properties
  // wins, with a problem, if the two differ.
  std::string templateIntent;
  std::string compressionType;
  bool preservesVector = false;
  bool localizable = false;
  bool preRendered = false;
  // Those of the set only; see getOnDemandTags().
  std::vector<std::string> onDemandTags;
  size_t group = 0; // the index in CatalogContents::groups
};

// A catalog or a folder below it that is not a set.
struct CatalogGroup {
  size_t parent; // the index of the group around it; its own for a catalog
  std::vector<std::string> onDemandTags;
};

struct CatalogContents {
  // In the order of the catalogs, then in the byte order of CatalogSet::path,
  // so that the order does not depend on the file system.
  std::vector<CatalogSet> sets;
  std::vector<CatalogGroup> groups;
  std::vector<CatalogProblem> problems;
  // Every folder and regular file that was found, for the dependencies of a
  // build.
  std::vector<std::string> inputs;
};

// What one call reads and keeps. Reading stops with a PROBLEM_LIMIT at the
// first of these limits, and the contents are incomplete then.
struct CatalogLimits {
  size_t files = 200000;    // names in all folders
  size_t entries = 200000;  // of all sets
  size_t problems = 10000;  // not counting the one of the limit
  size_t bytes = 256u << 20; // memory of what is kept
};

void readAssetCatalogs(const std::vector<std::string> &catalogs,
                       CatalogContents &contents,
                       const CatalogLimits &limits = CatalogLimits());

// The tags of the set and of the groups around it.
std::vector<std::string> getOnDemandTags(const CatalogContents &contents,
                                         const CatalogSet &set);

// Reads the Contents.json of one set into set.entries and its properties; the
// caller sets set.type, set.name and set.path. Returns false, after adding a
// problem, if the text is not a JSON object. The files that the entries name
// are not checked: filename and fileStatus say what is written. location
// is the "<catalog>" of the problems.
bool parseCatalogSet(const std::string &text, const std::string &location,
                     CatalogSet &set, std::vector<CatalogProblem> &problems);

} // namespace resources

#endif // OSXCROSS_COMMON_FORMATS_RESOURCES_ASSET_CATALOG_H

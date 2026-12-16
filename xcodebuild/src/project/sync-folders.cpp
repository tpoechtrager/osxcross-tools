/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "project/sync-folders.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/util/file.h"

namespace project {
namespace {

// ---------------------------------------------------------------------
// File types

struct TypeEntry {
  const char *extension;
  const char *type;
};

// The types that Xcode 26.6 gave to files of synchronized folders. Other
// extensions are "text".
const TypeEntry Types[] = {
    {"c", "sourcecode.c.c"},
    {"m", "sourcecode.c.objc"},
    {"mm", "sourcecode.cpp.objcpp"},
    {"cpp", "sourcecode.cpp.cpp"},
    {"cc", "sourcecode.cpp.cpp"},
    {"cxx", "sourcecode.cpp.cpp"},
    {"c++", "sourcecode.cpp.cpp"},
    {"s", "sourcecode.asm"},
    {"asm", "sourcecode.asm.asm"},
    {"h", "sourcecode.c.h"},
    {"hpp", "sourcecode.cpp.h"},
    {"hh", "sourcecode.cpp.h"},
    {"hxx", "sourcecode.cpp.h"},
    {"pch", "sourcecode.c.h"},
    {"modulemap", "sourcecode.module-map"},
    {"defs", "sourcecode.mig"},
    {"mig", "sourcecode.mig"},
    {"l", "sourcecode.lex"},
    {"lm", "sourcecode.lex"},
    {"y", "sourcecode.yacc"},
    {"ym", "sourcecode.yacc"},
    {"metal", "sourcecode.metal"},
    {"swift", "sourcecode.swift"},
    {"cl", "sourcecode.opencl"},
    {"f90", "sourcecode.fortran.f90"},
    {"java", "sourcecode.java"},
    {"js", "sourcecode.javascript"},
    {"ts", "sourcecode.typescript"},
    {"vsh", "sourcecode.glsl"},
    {"plist", "text.plist"},
    {"strings", "text.plist.strings"},
    {"stringsdict", "text.plist.stringsdict"},
    {"entitlements", "text.plist.entitlements"},
    {"xcstrings", "text.json.xcstrings"},
    {"json", "text.json"},
    {"xcconfig", "text.xcconfig"},
    {"xcfilelist", "text.xcfilelist"},
    {"css", "text.css"},
    {"xml", "text.xml"},
    {"yaml", "text.yaml"},
    {"yml", "text.yaml"},
    {"html", "text.html"},
    {"rtf", "text.rtf"},
    {"md", "net.daringfireball.markdown"},
    {"sh", "text.script.sh"},
    {"py", "text.script.python"},
    {"png", "image.png"},
    {"jpg", "image.jpeg"},
    {"gif", "image.gif"},
    {"tiff", "image.tiff"},
    {"pdf", "image.pdf"},
    {"icns", "image.icns"},
    {"mp3", "audio.mp3"},
    {"mov", "video.quicktime"},
    {"zip", "archive.zip"},
    {"gz", "archive.gzip"},
    {"xib", "file.xib"},
    {"storyboard", "file.storyboard"},
    {"mlmodel", "file.mlmodel"},
    {"intentdefinition", "file.intentdefinition"},
    {"a", "archive.ar"},
    {"dylib", "compiled.mach-o.dylib"},
    {"tbd", "sourcecode.text-based-dylib-definition"},
    {"o", "compiled.object-library"},
    {"xcmappingmodel", "wrapper.xcmappingmodel"},
    // Folders that are one file.
    {"xcassets", "folder.assetcatalog"},
    {"docc", "folder.documentationcatalog"},
    {"bundle", "wrapper.plug-in"},
    {"framework", "wrapper.framework"},
    {"xcframework", "wrapper.xcframework"},
    {"xcdatamodeld", "wrapper.xcdatamodeld"},
    {"xcdatamodel", "wrapper.xcdatamodel"},
    {"app", "wrapper.application"},
    {"rtfd", "wrapper.rtfd"},
    {"scnassets", "wrapper.scnassets"},
    {"playground", "file.playground"},
    {"xcodeproj", "wrapper.pb-project"},
    {"xcworkspace", "wrapper.workspace"},
};

std::string toLower(const std::string &text) {
  std::string lower = text;

  for (char &c : lower) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return lower;
}

// The extension after the last dot, or "" if the name has none. A dot at
// the start does not start an extension (".gitignore").
size_t findExtension(const std::string &name) {
  const size_t dot = name.rfind('.');

  if (dot == std::string::npos || dot == 0 || dot + 1 == name.size())
    return std::string::npos;

  return dot;
}

std::string getExtension(const std::string &name) {
  const size_t dot = findExtension(name);
  return dot == std::string::npos ? std::string() : name.substr(dot + 1);
}

// The folders of these types are one file. xcdatamodeld and lproj are
// handled on their own.
bool isPackageExtension(const std::string &extension) {
  static const char *const Packages[] = {
      "xcassets", "bundle", "framework", "xcframework", "docc",
      "app",      "rtfd",   "scnassets", "playground",  "xcodeproj",
      "xcworkspace",
  };

  for (const char *package : Packages) {
    if (extension == package)
      return true;
  }

  return false;
}

bool isHeaderType(const std::string &type) {
  return type == "sourcecode.c.h" || type == "sourcecode.cpp.h";
}

// ---------------------------------------------------------------------
// Sorting

// A letter, digit or punctuation mark of a name, reduced to what the order
// looks at.
struct Element {
  int cls;                       // the class, in the order of sorting
  unsigned value;                // the letter, the symbol or the position
  std::string digits;            // a run of digits without leading zeros
  unsigned zeros;                // the leading zeros of a run of digits
  std::vector<unsigned> marks;   // the ranks of the diacritics
};

enum {
  CLASS_SPACE,
  CLASS_PUNCTUATION,
  CLASS_SYMBOL,
  CLASS_DIGIT,
  CLASS_LATIN,
  CLASS_OTHER
};

// Pseudo marks of letters that Xcode sorts as another letter with a
// diacritic: the stroke of o (measured: o < ø < oa) and of the like.
const unsigned MarkStroke = 0x338;
const unsigned MarkSharpS = 0x1000;

struct Decomposition {
  unsigned code;
  char base;
  unsigned mark;
};

// The Latin letters of Latin-1 Supplement and Latin Extended-A that
// decompose into an ASCII letter and a combining mark. Written from the
// Unicode data; names may be NFC or NFD.
const Decomposition Decompositions[] = {
  {0x00C0, 'a', 0x300}, {0x00C1, 'a', 0x301}, {0x00C2, 'a', 0x302},
  {0x00C3, 'a', 0x303}, {0x00C4, 'a', 0x308}, {0x00C5, 'a', 0x30A},
  {0x00C7, 'c', 0x327}, {0x00C8, 'e', 0x300}, {0x00C9, 'e', 0x301},
  {0x00CA, 'e', 0x302}, {0x00CB, 'e', 0x308}, {0x00CC, 'i', 0x300},
  {0x00CD, 'i', 0x301}, {0x00CE, 'i', 0x302}, {0x00CF, 'i', 0x308},
  {0x00D1, 'n', 0x303}, {0x00D2, 'o', 0x300}, {0x00D3, 'o', 0x301},
  {0x00D4, 'o', 0x302}, {0x00D5, 'o', 0x303}, {0x00D6, 'o', 0x308},
  {0x00D9, 'u', 0x300}, {0x00DA, 'u', 0x301}, {0x00DB, 'u', 0x302},
  {0x00DC, 'u', 0x308}, {0x00DD, 'y', 0x301}, {0x00E0, 'a', 0x300},
  {0x00E1, 'a', 0x301}, {0x00E2, 'a', 0x302}, {0x00E3, 'a', 0x303},
  {0x00E4, 'a', 0x308}, {0x00E5, 'a', 0x30A}, {0x00E7, 'c', 0x327},
  {0x00E8, 'e', 0x300}, {0x00E9, 'e', 0x301}, {0x00EA, 'e', 0x302},
  {0x00EB, 'e', 0x308}, {0x00EC, 'i', 0x300}, {0x00ED, 'i', 0x301},
  {0x00EE, 'i', 0x302}, {0x00EF, 'i', 0x308}, {0x00F1, 'n', 0x303},
  {0x00F2, 'o', 0x300}, {0x00F3, 'o', 0x301}, {0x00F4, 'o', 0x302},
  {0x00F5, 'o', 0x303}, {0x00F6, 'o', 0x308}, {0x00F9, 'u', 0x300},
  {0x00FA, 'u', 0x301}, {0x00FB, 'u', 0x302}, {0x00FC, 'u', 0x308},
  {0x00FD, 'y', 0x301}, {0x00FF, 'y', 0x308}, {0x0100, 'a', 0x304},
  {0x0101, 'a', 0x304}, {0x0102, 'a', 0x306}, {0x0103, 'a', 0x306},
  {0x0104, 'a', 0x328}, {0x0105, 'a', 0x328}, {0x0106, 'c', 0x301},
  {0x0107, 'c', 0x301}, {0x0108, 'c', 0x302}, {0x0109, 'c', 0x302},
  {0x010A, 'c', 0x307}, {0x010B, 'c', 0x307}, {0x010C, 'c', 0x30C},
  {0x010D, 'c', 0x30C}, {0x010E, 'd', 0x30C}, {0x010F, 'd', 0x30C},
  {0x0112, 'e', 0x304}, {0x0113, 'e', 0x304}, {0x0114, 'e', 0x306},
  {0x0115, 'e', 0x306}, {0x0116, 'e', 0x307}, {0x0117, 'e', 0x307},
  {0x0118, 'e', 0x328}, {0x0119, 'e', 0x328}, {0x011A, 'e', 0x30C},
  {0x011B, 'e', 0x30C}, {0x011C, 'g', 0x302}, {0x011D, 'g', 0x302},
  {0x011E, 'g', 0x306}, {0x011F, 'g', 0x306}, {0x0120, 'g', 0x307},
  {0x0121, 'g', 0x307}, {0x0122, 'g', 0x327}, {0x0123, 'g', 0x327},
  {0x0124, 'h', 0x302}, {0x0125, 'h', 0x302}, {0x0128, 'i', 0x303},
  {0x0129, 'i', 0x303}, {0x012A, 'i', 0x304}, {0x012B, 'i', 0x304},
  {0x012C, 'i', 0x306}, {0x012D, 'i', 0x306}, {0x012E, 'i', 0x328},
  {0x012F, 'i', 0x328}, {0x0130, 'i', 0x307}, {0x0134, 'j', 0x302},
  {0x0135, 'j', 0x302}, {0x0136, 'k', 0x327}, {0x0137, 'k', 0x327},
  {0x0139, 'l', 0x301}, {0x013A, 'l', 0x301}, {0x013B, 'l', 0x327},
  {0x013C, 'l', 0x327}, {0x013D, 'l', 0x30C}, {0x013E, 'l', 0x30C},
  {0x0143, 'n', 0x301}, {0x0144, 'n', 0x301}, {0x0145, 'n', 0x327},
  {0x0146, 'n', 0x327}, {0x0147, 'n', 0x30C}, {0x0148, 'n', 0x30C},
  {0x014C, 'o', 0x304}, {0x014D, 'o', 0x304}, {0x014E, 'o', 0x306},
  {0x014F, 'o', 0x306}, {0x0150, 'o', 0x30B}, {0x0151, 'o', 0x30B},
  {0x0154, 'r', 0x301}, {0x0155, 'r', 0x301}, {0x0156, 'r', 0x327},
  {0x0157, 'r', 0x327}, {0x0158, 'r', 0x30C}, {0x0159, 'r', 0x30C},
  {0x015A, 's', 0x301}, {0x015B, 's', 0x301}, {0x015C, 's', 0x302},
  {0x015D, 's', 0x302}, {0x015E, 's', 0x327}, {0x015F, 's', 0x327},
  {0x0160, 's', 0x30C}, {0x0161, 's', 0x30C}, {0x0162, 't', 0x327},
  {0x0163, 't', 0x327}, {0x0164, 't', 0x30C}, {0x0165, 't', 0x30C},
  {0x0168, 'u', 0x303}, {0x0169, 'u', 0x303}, {0x016A, 'u', 0x304},
  {0x016B, 'u', 0x304}, {0x016C, 'u', 0x306}, {0x016D, 'u', 0x306},
  {0x016E, 'u', 0x30A}, {0x016F, 'u', 0x30A}, {0x0170, 'u', 0x30B},
  {0x0171, 'u', 0x30B}, {0x0172, 'u', 0x328}, {0x0173, 'u', 0x328},
  {0x0174, 'w', 0x302}, {0x0175, 'w', 0x302}, {0x0176, 'y', 0x302},
  {0x0177, 'y', 0x302}, {0x0178, 'y', 0x308}, {0x0179, 'z', 0x301},
  {0x017A, 'z', 0x301}, {0x017B, 'z', 0x307}, {0x017C, 'z', 0x307},
  {0x017D, 'z', 0x30C}, {0x017E, 'z', 0x30C},
};

// Acute sorts before grave (measured). The order of the other diacritics
// was not measured; they follow the order of the list.
unsigned getMarkRank(unsigned mark) {
  static const unsigned Order[] = {0x301, 0x300, 0x302, 0x308, 0x303,
                                   0x30A, 0x327, 0x328, 0x304, 0x306,
                                   0x30C, 0x307, 0x30B, MarkStroke,
                                   MarkSharpS};

  for (size_t i = 0; i < sizeof(Order) / sizeof(Order[0]); ++i) {
    if (Order[i] == mark)
      return static_cast<unsigned>(i + 1);
  }

  return 100 + mark;
}

// The order of ASCII punctuation: the measured part (space _ - , ; ! . '
// ( @ # + ~) with the rest placed as in the Unicode root collation.
int getPunctuationRank(char c) {
  static const char Order[] = " _-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$";
  const char *found = c ? strchr(Order, c) : nullptr;
  return found ? static_cast<int>(found - Order) : -1;
}

// Decodes UTF-8; a byte that is not valid is taken as its own code point.
std::vector<unsigned> decode(const std::string &text) {
  std::vector<unsigned> codes;

  for (size_t i = 0; i < text.size();) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    unsigned length = 1;
    unsigned code = c;

    if (c >= 0xF0 && c < 0xF8) {
      length = 4;
      code = c & 0x07;
    } else if (c >= 0xE0) {
      length = 3;
      code = c & 0x0F;
    } else if (c >= 0xC0) {
      length = 2;
      code = c & 0x1F;
    }

    if (c >= 0x80 && c < 0xC0)
      length = 1;

    if (length > 1 && i + length <= text.size()) {
      bool valid = true;

      for (unsigned k = 1; k < length; ++k) {
        const unsigned char next = static_cast<unsigned char>(text[i + k]);

        if ((next & 0xC0) != 0x80)
          valid = false;

        code = (code << 6) | (next & 0x3F);
      }

      if (!valid) {
        length = 1;
        code = c;
      }
    } else if (length > 1) {
      length = 1;
      code = c;
    }

    codes.push_back(code);
    i += length;
  }

  return codes;
}

Element makeLetter(char letter) {
  Element element;
  element.cls = CLASS_LATIN;
  element.value = static_cast<unsigned>(letter);
  element.zeros = 0;
  return element;
}

// Adds the letters of an ASCII letter or digit, a decomposed letter or
// another character.
void addElements(unsigned code, std::vector<Element> &elements) {
  if (code >= 0x300 && code <= 0x36F) {
    if (!elements.empty())
      elements.back().marks.push_back(getMarkRank(code));

    return;
  }

  if (code < 0x80) {
    const char c = static_cast<char>(code);
    Element element;
    element.zeros = 0;
    element.value = code;

    if (c >= '0' && c <= '9') {
      // A run of digits is one element: compared by value.
      if (!elements.empty() && elements.back().cls == CLASS_DIGIT) {
        Element &run = elements.back();

        if (run.digits.empty() && c == '0')
          ++run.zeros;
        else
          run.digits += c;

        return;
      }

      element.cls = CLASS_DIGIT;

      if (c == '0')
        element.zeros = 1;
      else
        element.digits = std::string(1, c);
    } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
      element = makeLetter(static_cast<char>(c | 0x20));
    } else if (c == ' ') {
      element.cls = CLASS_SPACE;
    } else if (getPunctuationRank(c) >= 0) {
      element.cls = CLASS_PUNCTUATION;
      element.value = static_cast<unsigned>(getPunctuationRank(c));
    } else {
      element.cls = CLASS_SYMBOL;
    }

    elements.push_back(element);
    return;
  }

  for (const Decomposition &entry : Decompositions) {
    if (entry.code == code) {
      elements.push_back(makeLetter(entry.base));
      elements.back().marks.push_back(getMarkRank(entry.mark));
      return;
    }
  }

  // Letters that Xcode sorts like a letter, or two, with a mark.
  struct Special {
    unsigned code;
    const char *letters;
    unsigned mark;
  };
  static const Special Specials[] = {
      {0xDF, "ss", MarkSharpS}, {0xF8, "o", MarkStroke},
      {0xD8, "o", MarkStroke},  {0xE6, "ae", MarkSharpS},
      {0xC6, "ae", MarkSharpS}, {0x153, "oe", MarkSharpS},
      {0x152, "oe", MarkSharpS}, {0x111, "d", MarkStroke},
      {0x110, "d", MarkStroke}, {0xF0, "d", MarkStroke},
      {0xD0, "d", MarkStroke},  {0x142, "l", MarkStroke},
      {0x141, "l", MarkStroke}, {0x127, "h", MarkStroke},
      {0x126, "h", MarkStroke}, {0x167, "t", MarkStroke},
      {0x166, "t", MarkStroke}, {0x131, "i", MarkStroke},
  };

  for (const Special &special : Specials) {
    if (special.code != code)
      continue;

    for (const char *p = special.letters; *p; ++p)
      elements.push_back(makeLetter(*p));

    elements.back().marks.push_back(getMarkRank(special.mark));
    return;
  }

  Element element;
  element.zeros = 0;
  element.value = code;

  // Symbols and emoji sort before digits; scripts other than Latin after
  // the Latin letters, by code point (the CJK name and the emoji of the
  // measurement).
  if (code < 0x250)
    element.cls = (code >= 0xC0) ? CLASS_LATIN : CLASS_SYMBOL;
  else if ((code >= 0x2000 && code < 0x2C00) || code >= 0x1F000 ||
           (code >= 0xFE00 && code < 0xFE10))
    element.cls = CLASS_SYMBOL;
  else
    element.cls = CLASS_OTHER;

  elements.push_back(element);
}

std::vector<Element> makeElements(const std::string &base) {
  std::vector<Element> elements;

  for (unsigned code : decode(base))
    addElements(code, elements);

  return elements;
}

int compareValues(unsigned a, unsigned b) {
  return a < b ? -1 : (a > b ? 1 : 0);
}

int comparePrimary(const Element &a, const Element &b) {
  if (a.cls != b.cls)
    return compareValues(static_cast<unsigned>(a.cls),
                         static_cast<unsigned>(b.cls));

  if (a.cls == CLASS_DIGIT) {
    if (a.digits.size() != b.digits.size())
      return compareValues(static_cast<unsigned>(a.digits.size()),
                           static_cast<unsigned>(b.digits.size()));

    const int result = a.digits.compare(b.digits);
    return result < 0 ? -1 : (result > 0 ? 1 : 0);
  }

  return compareValues(a.value, b.value);
}

int compareStrings(const std::string &a, const std::string &b) {
  const int result = a.compare(b);
  return result < 0 ? -1 : (result > 0 ? 1 : 0);
}

} // unnamed namespace

std::string getFileTypeByName(const std::string &name) {
  if (name == "Makefile")
    return "sourcecode.make";

  const std::string extension = getExtension(name);

  if (extension.empty())
    return "text";

  // The only extensions whose case matters (measured).
  if (extension == "C")
    return "sourcecode.cpp.cpp";

  if (extension == "H")
    return "sourcecode.cpp.h";

  const std::string lower = toLower(extension);

  for (const TypeEntry &entry : Types) {
    if (lower == entry.extension)
      return entry.type;
  }

  return "text";
}

// The order of the children of a folder (derived from the measured orders
// of Sort, SortDirs, Sort2 and Sort3):
//  1. The name is split at the last dot into a base and an extension, for
//     folders as well.
//  2. The bases are compared element by element: space, punctuation,
//     symbols, digits, Latin letters, other scripts. Letters ignore the
//     case and the diacritics; digit runs compare by value.
//  3. If they are equal: the diacritics, then fewer leading zeros.
//  4. Then header extensions come before the others, then the extensions
//     in alphabetical order, then the bytes of the names.
int compareSyncNames(const std::string &a, const std::string &b) {
  const size_t dotA = findExtension(a);
  const size_t dotB = findExtension(b);
  const std::string baseA = dotA == std::string::npos ? a : a.substr(0, dotA);
  const std::string baseB = dotB == std::string::npos ? b : b.substr(0, dotB);
  const std::vector<Element> elementsA = makeElements(baseA);
  const std::vector<Element> elementsB = makeElements(baseB);
  const size_t common = std::min(elementsA.size(), elementsB.size());

  for (size_t i = 0; i < common; ++i) {
    const int result = comparePrimary(elementsA[i], elementsB[i]);

    if (result)
      return result;
  }

  if (elementsA.size() != elementsB.size())
    return elementsA.size() < elementsB.size() ? -1 : 1;

  for (size_t i = 0; i < common; ++i) {
    const std::vector<unsigned> &marksA = elementsA[i].marks;
    const std::vector<unsigned> &marksB = elementsB[i].marks;

    if (marksA != marksB)
      return std::lexicographical_compare(marksA.begin(), marksA.end(),
                                          marksB.begin(), marksB.end())
                 ? -1
                 : 1;
  }

  for (size_t i = 0; i < common; ++i) {
    if (elementsA[i].zeros != elementsB[i].zeros)
      return compareValues(elementsA[i].zeros, elementsB[i].zeros);
  }

  const std::string extensionA = toLower(getExtension(a));
  const std::string extensionB = toLower(getExtension(b));
  const bool headerA = isHeaderType(getFileTypeByName(a));
  const bool headerB = isHeaderType(getFileTypeByName(b));

  if (headerA != headerB)
    return headerA ? -1 : 1;

  if (extensionA != extensionB)
    return compareStrings(extensionA, extensionB);

  return compareStrings(a, b);
}

namespace {

// ---------------------------------------------------------------------
// The group tree

struct Resolver {
  Project &project;
  std::string rootID;
  std::string rootDir;
  const FileReference *root;
  std::set<std::string> explicitFolders;

  explicit Resolver(Project &p) : project(p), root(nullptr) {}

  // The kinds of children, to sort the folders before the files.
  struct Child {
    std::string name;
    std::string id;
    bool folder;
  };

  FileReference &add(const std::string &id, const std::string &isa,
                     const std::string &parent) {
    FileReference &ref = project.fileReferences[id];
    ref.id = id;
    ref.isa = isa;
    ref.sourceTree = "<group>";
    ref.parent = parent;
    return ref;
  }

  FileReference &addFile(const std::string &id, const std::string &path,
                         const std::string &type, const std::string &parent) {
    FileReference &ref = add(id, "PBXFileReference", parent);
    ref.path = path;
    ref.lastKnownFileType = type;
    return ref;
  }

  static std::string join(const std::string &dir, const std::string &name) {
    return dir.empty() ? name : dir + "/" + name;
  }

  // Xcode types a property list that starts with an XML declaration as
  // text.plist.xml (measured for Info.plist; other plists were not XML).
  static bool isXMLFile(const std::string &path) {
    util::Bytes data;
    return util::readFile(path, data) && data.size() >= 5 &&
           std::string(data.begin(), data.begin() + 5) == "<?xml";
  }

  // Names that Xcode leaves out of the group tree (measured): editor
  // backups, version control directories and .DS_Store.
  static bool isSkipped(const std::string &name, bool folder) {
    if (name == ".DS_Store" || name.back() == '~' ||
        name.compare(0, 2, ".#") == 0)
      return true;

    return folder && (name == ".git" || name == ".svn" || name == ".hg" ||
                      name == "CVS");
  }

  // The files of a localization folder, by name; a name that is a folder
  // (other than a package) does not count.
  std::vector<std::string> listLocalized(const std::string &dir) {
    std::vector<std::string> names, files;

    if (!util::listDirectory(dir, names))
      return files;

    for (const std::string &name : names) {
      const std::string path = util::joinPath(dir, name);
      const bool folder = !util::isSymlink(path) && util::isDirectory(path);

      if (isSkipped(name, folder))
        continue;

      if (folder && !isPackageExtension(toLower(getExtension(name))))
        continue;

      files.push_back(name);
    }

    return files;
  }

  // The localization folders of one folder become variant groups, one
  // for each file name. The strings file of a storyboard or xib is part
  // of its group; with a storyboard it replaces the storyboard in a
  // region that has both, with a xib it is dropped there (measured for one
  // storyboard and two xib cases, see REPORT-1 section 2).
  void addVariantGroups(const std::string &dir, const std::string &relDir,
                        const std::string &parentID,
                        const std::vector<std::string> &lprojs,
                        std::vector<Child> &children) {
    // The regions: Base first, then the development region, then the
    // others. This order fits the measured cases (Base, en; en, de).
    std::vector<std::string> regions;

    for (const std::string &lproj : lprojs)
      regions.push_back(lproj.substr(0, lproj.size() - 6));

    const std::string development = project.developmentRegion;
    std::vector<std::pair<std::string, std::string>> order;

    for (size_t i = 0; i < regions.size(); ++i) {
      const int rank = regions[i] == "Base" ? 0
                       : regions[i] == development ? 1 : 2;
      order.push_back(std::make_pair(
          std::string(1, static_cast<char>('0' + rank)) + regions[i],
          lprojs[i]));
    }

    std::sort(order.begin(), order.end(),
              [](const std::pair<std::string, std::string> &a,
                 const std::pair<std::string, std::string> &b) {
                if (a.first[0] != b.first[0])
                  return a.first[0] < b.first[0];

                return compareSyncNames(a.first.substr(1),
                                        b.first.substr(1)) < 0;
              });

    // region folder -> its files
    std::map<std::string, std::set<std::string>> files;
    std::set<std::string> names;

    for (const auto &entry : order) {
      for (const std::string &name :
           listLocalized(util::joinPath(dir, entry.second))) {
        files[entry.second].insert(name);
        names.insert(name);
      }
    }

    // group name -> the file of each region (a lproj folder)
    std::map<std::string, std::vector<std::pair<std::string, std::string>>>
        groups;
    std::set<std::string> consumed;

    for (const std::string &name : names) {
      const std::string extension = toLower(getExtension(name));

      if (extension != "storyboard" && extension != "xib")
        continue;

      const bool storyboard = extension == "storyboard";
      const std::string strings =
          name.substr(0, findExtension(name)) + ".strings";
      consumed.insert(strings);

      for (const auto &entry : order) {
        const std::set<std::string> &have = files[entry.second];
        const bool hasInterface = have.count(name) != 0;
        const bool hasStrings = have.count(strings) != 0;

        if (hasInterface && hasStrings)
          groups[name].push_back(
              std::make_pair(entry.second, storyboard ? strings : name));
        else if (hasInterface)
          groups[name].push_back(std::make_pair(entry.second, name));
        else if (hasStrings)
          groups[name].push_back(std::make_pair(entry.second, strings));
      }
    }

    for (const std::string &name : names) {
      if (groups.count(name) || consumed.count(name))
        continue;

      for (const auto &entry : order) {
        if (files[entry.second].count(name))
          groups[name].push_back(std::make_pair(entry.second, name));
      }
    }

    for (const auto &group : groups) {
      const std::string id = rootID + "/" + join(relDir, group.first);
      FileReference &variant = add(id, "PBXVariantGroup", parentID);
      variant.name = group.first;

      for (const auto &member : group.second) {
        const std::string region =
            member.first.substr(0, member.first.size() - 6);
        const std::string path = member.first + "/" + member.second;
        FileReference &file =
            addFile(rootID + "/" + join(relDir, path), path,
                    getFileTypeByName(member.second), id);
        file.name = region;
        variant.children.push_back(file.id);
      }

      children.push_back(Child{group.first, id, false});
    }
  }

  void addDataModel(const std::string &dir, const std::string &relDir,
                    const std::string &name, const std::string &parentID,
                    std::vector<Child> &children) {
    const std::string id = rootID + "/" + join(relDir, name);
    FileReference &group = add(id, "XCVersionGroup", parentID);
    group.path = name;
    group.lastKnownFileType = "wrapper.xcdatamodeld";
    std::vector<std::string> names;
    std::vector<std::string> versions;
    util::listDirectory(util::joinPath(dir, name), names);

    for (const std::string &version : names) {
      if (toLower(getExtension(version)) == "xcdatamodel" &&
          util::isDirectory(util::joinPath(util::joinPath(dir, name), version)))
        versions.push_back(version);
    }

    std::sort(versions.begin(), versions.end(),
              [](const std::string &a, const std::string &b) {
                return compareSyncNames(a, b) < 0;
              });

    for (const std::string &version : versions) {
      FileReference &model =
          addFile(id + "/" + version, version, "wrapper.xcdatamodel", id);
      group.children.push_back(model.id);
    }

    children.push_back(Child{name, id, false});
  }

  // Adds the children of a directory to the group 'parentID'.
  void readFolder(const std::string &dir, const std::string &relDir,
                  const std::string &parentID) {
    std::vector<std::string> names;
    std::vector<Child> folders, files;
    std::vector<std::string> lprojs;

    if (!util::listDirectory(dir, names)) {
      project.warnings.push_back("cannot read the synchronized folder " + dir);
      return;
    }

    for (const std::string &name : names) {
      const std::string path = util::joinPath(dir, name);
      const std::string rel = join(relDir, name);
      const std::string id = rootID + "/" + rel;
      const bool folder = !util::isSymlink(path) && util::isDirectory(path);

      if (isSkipped(name, folder))
        continue;

      if (!folder) {
        std::string type = getFileTypeByName(name);
        auto typed = root->explicitFileTypes.find(rel);

        if (typed != root->explicitFileTypes.end())
          type = typed->second;
        else if (type == "text.plist" && isXMLFile(path))
          type = "text.plist.xml";

        addFile(id, name, type, parentID);
        files.push_back(Child{name, id, false});
        continue;
      }

      const std::string extension = toLower(getExtension(name));

      if (extension == "lproj") {
        lprojs.push_back(name);
      } else if (explicitFolders.count(rel)) {
        addFile(id, name, "folder", parentID);
        files.push_back(Child{name, id, false});
      } else if (extension == "xcdatamodeld") {
        addDataModel(dir, relDir, name, parentID, files);
      } else if (isPackageExtension(extension)) {
        addFile(id, name, getFileTypeByName(name), parentID);
        files.push_back(Child{name, id, false});
      } else {
        FileReference &group = add(id, "PBXGroup", parentID);
        group.path = name;
        folders.push_back(Child{name, id, true});

        // A folder that starts with a tilde stays empty (measured).
        if (name[0] != '~')
          readFolder(path, rel, id);
      }
    }

    if (!lprojs.empty())
      addVariantGroups(dir, relDir, parentID, lprojs, files);

    auto less = [](const Child &a, const Child &b) {
      return compareSyncNames(a.name, b.name) < 0;
    };
    std::sort(folders.begin(), folders.end(), less);
    std::sort(files.begin(), files.end(), less);

    std::vector<std::string> &children =
        project.fileReferences[parentID].children;

    for (const Child &child : folders)
      children.push_back(child.id);

    for (const Child &child : files)
      children.push_back(child.id);
  }
};

// ---------------------------------------------------------------------
// The membership in the build phases

bool hasPhaseKind(const Project &project, const Target &target,
                  PhaseType type, std::string &phaseID) {
  for (const std::string &id : target.buildPhases) {
    auto phase = project.buildPhases.find(id);

    if (phase != project.buildPhases.end() && phase->second.type == type) {
      phaseID = id;
      return true;
    }
  }

  return false;
}

// The kind of build phase for a file type; false for a type that is in no
// phase (measured).
bool getPhaseKind(const FileReference &ref, PhaseType &type) {
  static const char *const Sources[] = {
      "sourcecode.c.c", "sourcecode.c.objc", "sourcecode.cpp.cpp",
      "sourcecode.cpp.objcpp", "sourcecode.asm", "sourcecode.asm.asm",
      "sourcecode.mig", "sourcecode.lex", "sourcecode.yacc",
      "sourcecode.metal", "sourcecode.swift", "sourcecode.make",
      "sourcecode.opencl", "sourcecode.fortran.f90", "sourcecode.java",
      "file.mlmodel", "file.intentdefinition", "wrapper.xcmappingmodel",
      "wrapper.xcdatamodeld", "folder.documentationcatalog",
  };
  static const char *const Frameworks[] = {
      "archive.ar", "compiled.mach-o.dylib",
      "sourcecode.text-based-dylib-definition", "wrapper.framework",
      "wrapper.xcframework",
  };
  static const char *const None[] = {
      "sourcecode.module-map", "text.plist.entitlements",
      "sourcecode.typescript", "file.playground", "wrapper.pb-project",
  };
  const std::string &fileType = ref.fileType();

  for (const char *entry : None) {
    if (fileType == entry)
      return false;
  }

  type = RESOURCES;

  if (isHeaderType(fileType)) {
    type = HEADERS;
    return true;
  }

  for (const char *entry : Sources) {
    if (fileType == entry)
      type = SOURCES;
  }

  for (const char *entry : Frameworks) {
    if (fileType == entry)
      type = FRAMEWORKS;
  }

  return true;
}

// The files of a group tree, in the order of the tree, with their paths
// relative to the root group.
void collectMembers(const Project &project, const std::string &id,
                    const std::string &rel,
                    std::vector<std::pair<std::string, std::string>> &out) {
  auto it = project.fileReferences.find(id);

  if (it == project.fileReferences.end())
    return;

  for (const std::string &child : it->second.children) {
    auto ref = project.fileReferences.find(child);

    if (ref == project.fileReferences.end())
      continue;

    const std::string name = ref->second.isa == "PBXVariantGroup"
                                 ? ref->second.name
                                 : ref->second.path;
    const std::string path = Resolver::join(rel, name);

    if (ref->second.isa == "PBXGroup")
      collectMembers(project, child, path, out);
    else
      out.push_back(std::make_pair(child, path));
  }
}

bool contains(const std::vector<std::string> &list, const std::string &item) {
  return std::find(list.begin(), list.end(), item) != list.end();
}

void addMembers(Project &project, const Target &target,
                const std::string &rootID) {
  const FileReference &root = project.fileReferences[rootID];
  std::vector<std::pair<std::string, std::string>> members;
  collectMembers(project, rootID, "", members);

  std::vector<const SyncExceptionSet *> targetSets, phaseSets;

  for (const std::string &id : root.exceptions) {
    auto set = project.syncExceptionSets.find(id);

    if (set == project.syncExceptionSets.end())
      continue;

    if (set->second.kind == SYNC_TARGET_EXCEPTIONS) {
      if (set->second.target == target.id)
        targetSets.push_back(&set->second);
    } else if (contains(target.buildPhases, set->second.buildPhase)) {
      phaseSets.push_back(&set->second);
    }
  }

  for (const auto &member : members) {
    const std::string &path = member.second;
    const FileReference &ref = project.fileReferences[member.first];
    std::string phaseID;
    bool found = false;

    // A phase exception also applies to a file that the target excludes
    // (measured: extra.txt is in both lists of FwSrc).
    for (const SyncExceptionSet *set : phaseSets) {
      if (contains(set->membershipExceptions, path)) {
        phaseID = set->buildPhase;
        found = true;
      }
    }

    bool excluded = false;

    for (const SyncExceptionSet *set : targetSets)
      excluded |= contains(set->membershipExceptions, path);

    if (excluded && !found)
      continue;

    PhaseType kind = RESOURCES;

    if (!found) {
      if (!getPhaseKind(ref, kind) ||
          !hasPhaseKind(project, target, kind, phaseID))
        continue;
    } else {
      getPhaseKind(ref, kind);
    }

    BuildFile file;
    file.id = target.id + "/" + rootID + "/" + path;
    file.fileRef = member.first;

    for (const SyncExceptionSet *set : targetSets) {
      auto flags = set->additionalCompilerFlagsByRelativePath.find(path);
      auto attributes = set->attributesByRelativePath.find(path);
      auto filters = set->platformFiltersByRelativePath.find(path);

      if (flags != set->additionalCompilerFlagsByRelativePath.end())
        file.compilerFlags = flags->second;

      if (attributes != set->attributesByRelativePath.end())
        file.attributes = attributes->second;

      if (filters != set->platformFiltersByRelativePath.end())
        file.platformFilters = filters->second;
    }

    // Public wins if a header is in both lists, as in the PIF (measured).
    // The other attributes stay.
    if (isHeaderType(ref.fileType())) {
      std::string visibility;

      for (const SyncExceptionSet *set : targetSets) {
        if (contains(set->privateHeaders, path))
          visibility = "Private";
      }

      for (const SyncExceptionSet *set : targetSets) {
        if (contains(set->publicHeaders, path))
          visibility = "Public";
      }

      if (!visibility.empty()) {
        file.attributes.erase(
            std::remove(file.attributes.begin(), file.attributes.end(),
                        std::string("Public")),
            file.attributes.end());
        file.attributes.erase(
            std::remove(file.attributes.begin(), file.attributes.end(),
                        std::string("Private")),
            file.attributes.end());
        file.attributes.push_back(visibility);
      }
    }

    project.buildFiles[file.id] = file;
    project.buildPhases[phaseID].files.push_back(file.id);
  }
}

} // unnamed namespace

void resolveSyncFolders(Project &project) {
  std::vector<std::string> roots;

  for (const auto &entry : project.fileReferences) {
    if (entry.second.isa == "PBXFileSystemSynchronizedRootGroup")
      roots.push_back(entry.first);
  }

  for (const std::string &id : roots) {
    Location location;

    if (!locate(project, id, location) ||
        (!location.base.empty() && location.base != "SOURCE_ROOT")) {
      project.warnings.push_back("cannot locate the synchronized folder " +
                                 id);
      continue;
    }

    std::string dir = location.path;

    if (location.base == "SOURCE_ROOT" && (dir.empty() || dir[0] != '/'))
      dir = util::joinPath(project.sourceRoot(), dir);

    if (!util::isDirectory(dir)) {
      project.warnings.push_back("the synchronized folder " + dir +
                                 " does not exist");
      continue;
    }

    Resolver resolver(project);
    resolver.rootID = id;
    resolver.rootDir = dir;
    resolver.root = &project.fileReferences[id];
    const std::vector<std::string> explicitFolders =
        project.fileReferences[id].explicitFolders;
    resolver.explicitFolders.insert(explicitFolders.begin(),
                                    explicitFolders.end());
    project.fileReferences[id].children.clear();
    resolver.readFolder(dir, "", id);
  }

  for (const auto &entry : project.targetObjects) {
    for (const std::string &id : entry.second.fileSystemSynchronizedGroups) {
      auto root = project.fileReferences.find(id);

      if (root != project.fileReferences.end() &&
          root->second.isa == "PBXFileSystemSynchronizedRootGroup")
        addMembers(project, entry.second, id);
    }
  }
}

} // namespace project

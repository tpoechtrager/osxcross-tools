/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// DynLoader: the definition of an import, as dyld finds it: by the ordinal of a
// dylib, flat or weak, through re-exports and interposing.
#include "macho/loader.h"

bool DynLoader::search(Image *k, const std::string &name, uint64_t &addr,
                       bool &weak, std::unordered_set<Image *> *seen) {
  if (!k)
    return false;

  if (k == Standin) {
    auto it = syms.find(name);

    if (it == syms.end())
      return false;

    addr = it->second;
    weak = false;
    return true;
  }

  Image::Reexport rx;
  std::unordered_set<Image *> local;
  if (!seen)
    seen = &local;

  if (k->findExport(name, addr, weak, &rx)) {
    if (!rx.found)
      return true;

    // A re-export entry of the trie: the symbol (under its name there) of the
    // dependency ORDINAL.
    if (rx.ordinal < 1 || rx.ordinal > k->depImages.size())
      return false;

    seen->insert(k);
    return search(k->depImages[rx.ordinal - 1],
                  rx.name.empty() ? name : rx.name, addr, weak, seen);
  }

  seen->insert(k);

  for (size_t i = 0; i < k->deps.size() && i < k->depImages.size(); i++) {
    Image *di = k->depImages[i];

    if (k->deps[i].kind == DEP_REEXPORT && di && !seen->count(di) &&
        search(di, name, addr, weak, seen)) {
      return true;
    }
  }

  return false;
}

// The definition of the import, or the replacement that a dylib with
// __DATA,__interpose gives for it. The binds of that dylib itself keep the
// definition.
bool DynLoader::lookup(Image *img, int64_t ordinal, const std::string &name,
                       uint64_t &out) {
  if (!lookupDefinition(img, ordinal, name, out))
    return false;

  if (interposers.count(img) || img == interposing) {
    out = realDefinition(out);
  } else if (!interposed.empty()) {
    auto it = interposed.find(realDefinition(out));

    if (it != interposed.end())
      out = it->second;
  }

  return true;
}

// For a function of dyld/interposable.c of the C library: the definition that
// its pointer holds before interposing. An interposer binds to it, so that its
// own calls do not reach its replacement.
uint64_t DynLoader::realDefinition(uint64_t addr) {
  for (auto &f : libcInterposable)
    if (f.fn == addr)
      return f.real;

  return addr;
}

// ADDR, or its replacement when a dylib of the launch interposes it.
uint64_t DynLoader::interposedAddress(uint64_t addr) {
  auto it = interposed.find(realDefinition(addr));
  return it == interposed.end() ? addr : it->second;
}

// Flat lookup stops at the first definition. Weak lookup keeps searching
// for a strong definition, falling back to the first weak one in load order.
bool DynLoader::lookupDefinition(Image *img, int64_t ordinal,
                                 const std::string &name, uint64_t &out) {
  uint64_t a;
  bool weak;

  if (ordinal == SpecialOrdinal::FLAT_LOOKUP) {
    for (size_t i = 0; i <= images.size(); i++) {
      if (i < images.size() && !images[i]->global && images[i] != img)
        continue; // RTLD_LOCAL

      if (search(i < images.size() ? images[i] : Standin, name, a, weak)) {
        out = a;
        return true;
      }
    }

    return false;
  }

  if (ordinal == SpecialOrdinal::WEAK_LOOKUP) {
    bool first = false;

    for (size_t i = 0; i <= images.size(); i++) {
      if (search(i < images.size() ? images[i] : Standin, name, a, weak)) {
        if (!weak) {
          out = a;
          return true;
        }

        if (!first) {
          out = a;
          first = true;
        }
      }
    }

    return first;
  }

  Image *k;
  if (ordinal == SpecialOrdinal::SELF) {
    k = img;
  } else if (ordinal == SpecialOrdinal::MAIN_EXECUTABLE) {
    k = images[0];
  } else if (ordinal > 0 && (uint64_t)ordinal <= img->depImages.size()) {
    k = img->depImages[ordinal - 1];
  } else {
    throw Fail(EXIT_BAD_IMAGE, fmt("%s: import of %s from dylib ordinal %lld, "
                                   "but the image has %zu dependencies",
                                   img->path.c_str(), name.c_str(),
                                   (long long)ordinal, img->depImages.size()));
  }

  if (!search(k, name, a, weak))
    return false;

  out = a;
  return true;
}

// A weak dependency that was not found: its imports are bound to 0.
bool DynLoader::missingDylib(Image *img, int64_t ordinal) {
  return ordinal > 0 && (uint64_t)ordinal <= img->depImages.size() &&
         img->depImages[ordinal - 1] == nullptr;
}

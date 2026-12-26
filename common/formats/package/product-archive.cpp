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

#include "common/formats/package/product-archive.h"

#include <set>

namespace package {

namespace {

// The directory of a component, as productbuild describes it: owned by root,
// with no access for others and the times of 1970.
xml::Element makeDirectory(uint64_t id, const std::string &name) {
  static const std::pair<const char *, const char *> Fields[] = {
      {"ctime", "1970-01-01T00:00:00Z"},
      {"mtime", "1970-01-01T00:00:00Z"},
      {"atime", "1970-01-01T00:00:00Z"},
      {"group", "wheel"},
      {"gid", "0"},
      {"user", "root"},
      {"uid", "0"},
      {"mode", "0700"},
      {"deviceno", "0"},
      {"inode", "0"},
      {"type", "directory"}};
  xml::Element directory = archive::makeXarElement("file");
  directory.attributes.push_back({"id", std::to_string(id)});

  for (const auto &field : Fields)
    directory.children.push_back(
        archive::makeXarElement(field.first, field.second));

  directory.children.push_back(archive::makeXarElement("name", name));
  return directory;
}

} // unnamed namespace

bool addProduct(archive::XarWriter &writer, xml::Element &toc,
                const std::string &distribution,
                const std::vector<ProductComponent> &components,
                std::string &error) {
  std::set<std::string> names;

  for (const ProductComponent &component : components) {
    if (component.name == "Distribution" || component.name == "Resources" ||
        component.name == "Scripts" || !names.insert(component.name).second) {
      error = "two members of the product have the name \"" + component.name +
              "\"";
      return false;
    }
  }

  uint64_t nextId = 1;
  std::vector<xml::Element> directories;

  for (const ProductComponent &component : components) {
    directories.push_back(makeDirectory(nextId++, component.name));
    component.component->addTo(writer, directories.back(), nextId);
  }

  std::vector<uint8_t> packed;
  archive::XarStored stored;

  if (!archive::packXarData(
          std::vector<uint8_t>(distribution.begin(), distribution.end()),
          packed, stored, error))
    return false;

  toc.children.push_back(archive::makeXarFile(
      nextId, "Distribution", stored, writer.addData(std::move(packed))));

  for (size_t i = directories.size(); i-- > 0;)
    toc.children.push_back(std::move(directories[i]));

  return true;
}

} // namespace package

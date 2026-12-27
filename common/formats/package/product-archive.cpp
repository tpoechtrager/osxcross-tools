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

#include "common/base/util/file.h"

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

bool addCompressed(archive::XarWriter &writer, xml::Element &parent,
                   uint64_t id, const std::string &name,
                   const std::vector<uint8_t> &data, std::string &error) {
  std::vector<uint8_t> packed;
  archive::XarStored stored;

  if (!archive::packXarData(data, packed, stored, error))
    return false;

  parent.children.push_back(archive::makeXarFile(
      id, name, stored, writer.addData(std::move(packed))));
  return true;
}

// The content of the file that was found in the resource folder, not of one
// that has its name by now.
bool readResource(const Resource &resource, std::vector<uint8_t> &data,
                  std::string &error) {
  platform::FileReader reader;
  uint64_t device, file;

  if (!reader.open(resource.path) || !reader.getIdentity(device, file)) {
    error = "cannot read \"" + resource.path + "\"";
    return false;
  }

  if (device != resource.device || file != resource.file) {
    error = "\"" + resource.path + "\" changed while it was packed";
    return false;
  }

  data.resize(static_cast<size_t>(reader.size));
  size_t count = 0;

  if (!reader.read(0, data.data(), data.size(), count) ||
      count != data.size()) {
    error = "cannot read \"" + resource.path + "\"";
    return false;
  }

  return true;
}

// The Resources directory with a directory for each language. 'resources' is
// sorted, so the files of one folder follow each other.
bool addResources(archive::XarWriter &writer, xml::Element &toc,
                  const std::vector<Resource> &resources, uint64_t &nextId,
                  std::string &error) {
  xml::Element top = makeDirectory(nextId++, "Resources");
  std::string folder;
  xml::Element language;

  for (const Resource &resource : resources) {
    const size_t slash = resource.name.find('/');
    const std::string parent =
        slash == std::string::npos ? std::string()
                                   : resource.name.substr(0, slash);

    if (parent != folder) {
      if (!folder.empty())
        top.children.push_back(std::move(language));

      folder = parent;

      if (!folder.empty())
        language = makeDirectory(nextId++, folder);
    }

    std::vector<uint8_t> data;

    if (!readResource(resource, data, error))
      return false;

    if (!addCompressed(writer, folder.empty() ? top : language, nextId++,
                       resource.name.substr(slash + 1), data, error))
      return false;
  }

  if (!folder.empty())
    top.children.push_back(std::move(language));

  toc.children.push_back(std::move(top));
  return true;
}

} // unnamed namespace

bool addProduct(archive::XarWriter &writer, xml::Element &toc,
                const std::string &distribution,
                const std::vector<ProductComponent> &components,
                const ProductFiles &files, std::string &error) {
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

  // Its element comes first, its data behind that of the components.
  xml::Element list;

  if (!addCompressed(
          writer, list, nextId++, "Distribution",
          std::vector<uint8_t>(distribution.begin(), distribution.end()),
          error))
    return false;

  toc.children.push_back(std::move(list.children.front()));

  for (size_t i = directories.size(); i-- > 0;)
    toc.children.push_back(std::move(directories[i]));

  if (!files.resources.empty() &&
      !addResources(writer, toc, files.resources, nextId, error))
    return false;

  if (!files.scripts.empty()) {
    std::vector<uint8_t> scripts = files.scripts;
    const archive::XarStored stored = archive::describeXarData(scripts);
    toc.children.push_back(archive::makeXarFile(
        nextId, "Scripts", stored, writer.addData(std::move(scripts))));
  }

  return true;
}

} // namespace package

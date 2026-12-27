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

#include "common/formats/package/component-import.h"

#include <map>
#include <set>

#include "common/formats/archive/xar-data.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/compress/sink.h"
#include "common/formats/package/tree.h"

namespace package {

namespace {

bool readInfo(const archive::XarReader &reader, PackageInfo &info,
              std::string &error) {
  const archive::XarFile *member = reader.find("PackageInfo");

  if (!member || member->type != "file" || member->size > MaxPackageInfoSize) {
    error = "it is not a component package";
    return false;
  }

  compress::MemorySink document;
  return reader.readData(*member, document, error) &&
         readPackageInfo(document.bytes, info, error);
}

// Gives the <file> elements below 'element' the numbers from 'nextId' on, in
// document order.
void renumber(xml::Element &element, uint64_t &nextId,
              std::map<std::string, std::string> &numbers) {
  for (xml::Element &child : element.children) {
    if (child.name != "file")
      continue;

    for (auto &attribute : child.attributes) {
      if (attribute.first == "id") {
        numbers[attribute.second] = std::to_string(nextId);
        attribute.second = std::to_string(nextId++);
      }
    }

    renumber(child, nextId, numbers);
  }
}

// Points the hard links at the new numbers of their originals.
void relink(xml::Element &element,
            const std::map<std::string, std::string> &numbers) {
  for (xml::Element &child : element.children) {
    if (child.name == "type") {
      for (auto &attribute : child.attributes) {
        const auto number = numbers.find(attribute.second);

        if (attribute.first == "link" && number != numbers.end())
          attribute.second = number->second;
      }
    }

    relink(child, numbers);
  }
}

// Whether the member 'name' is a file with data, as such or as a hard link to
// one.
bool isFile(const archive::XarReader &reader, const std::string &name) {
  const archive::XarFile *file = reader.find(name);
  std::string ignored;

  if (file && file->type == "hardlink")
    file = archive::findStrictLinkData(reader, *file, ignored);

  return file && (file->type == "file" || file->type == "hardlink") &&
         file->hasData;
}

} // unnamed namespace

bool readComponentPackageInfo(const std::string &path, PackageInfo &info,
                              std::string &error) {
  archive::FileSource source;
  archive::XarReader reader;

  return source.open(path, error) && reader.open(source, error) &&
         readInfo(reader, info, error);
}

ImportResult ImportedComponent::open(const std::string &path,
                                     std::string &error) {
  error.clear();
  reader.setKeepTable(true);

  if (!source.open(path, error) || !reader.open(source, error))
    return IMPORT_FAILED;

  if (reader.find("Distribution"))
    return IMPORT_PRODUCT_ARCHIVE;

  if (!readInfo(reader, info, error) || !checkMembers(error))
    return IMPORT_FAILED;

  if (info.identifier.empty()) {
    error = "its PackageInfo has no identifier";
    return IMPORT_FAILED;
  }

  files = archive::makeXarElement("toc");

  if (const xml::Element *toc = reader.getTable().findChild("toc")) {
    for (const xml::Element &child : toc->children) {
      if (child.name == "file")
        files.children.push_back(child);
    }
  }

  heapStart = reader.heapOffset();
  return archive::checkXarData(files, source, heapStart, error)
             ? IMPORT_OK
             : IMPORT_FAILED;
}

bool ImportedComponent::checkMembers(std::string &error) const {
  std::set<std::string> paths, ids;
  const archive::MemberChecks checks;

  for (const archive::XarFile &file : reader.files()) {
    // The name goes into the product as it is, below the folder of the
    // component.
    if (file.name == "." || file.name == ".." ||
        file.name.find('/') != std::string::npos) {
      error = "it has a member with the name '" + printablePath(file.name) +
              "'";
      return false;
    }

    if (!paths.insert(file.path).second) {
      error = "it has the member '" + file.path + "' twice";
      return false;
    }

    if (file.id.empty() || !ids.insert(file.id).second) {
      error = "its members are not numbered";
      return false;
    }

    if (file.type == "hardlink" &&
        !archive::findStrictLinkData(reader, file, error))
      return false;

    if (file.hasData &&
        !archive::checkMember(reader, source, file, checks, error))
      return false;

    for (const archive::XarAttribute &attribute : reader.attributes(file)) {
      if (attribute.data.hasData &&
          !archive::checkMember(reader, source, attribute.data, checks,
                                error))
        return false;
    }
  }

  const char *payload =
      info.largeSegmented ? "LargeSegmentedPayload" : "Payload";

  if (info.hasPayload && (!isFile(reader, "Bom") || !isFile(reader, payload))) {
    error = "it names a payload but has no Bom or Payload";
    return false;
  }

  return true;
}

void ImportedComponent::addTo(archive::XarWriter &writer, xml::Element &parent,
                              uint64_t &nextId) const {
  xml::Element added = files;
  std::map<std::string, std::string> numbers;
  renumber(added, nextId, numbers);
  relink(added, numbers);
  archive::moveXarData(added, source, heapStart, writer);

  for (xml::Element &file : added.children)
    parent.children.push_back(std::move(file));
}

} // namespace package

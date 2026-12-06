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


#include "graph/header-maps.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "graph/graph.h"
#include "util/file.h"

namespace graph {
namespace {

struct Header {
  std::string name; // the file name
  std::string dir;  // the directory, with a slash at the end
  bool exported;    // public or private
  std::string productName;
};

bool hasAttribute(const project::BuildFile &file, const char *attribute) {
  for (const std::string &value : file.attributes) {
    if (value == attribute)
      return true;
  }

  return false;
}

// The absolute directory of a file reference with a slash at the end;
// empty if it is not relative to the source root or absolute.
std::string getDir(const project::Project &project, const std::string &id) {
  project::Location location;

  if (!project::locate(project, id, location))
    return std::string();

  std::string path;

  if (location.base.empty())
    path = location.path;
  else if (location.base == "SOURCE_ROOT")
    path = util::joinPath(project.sourceRoot(), location.path);
  else
    return std::string();

  return util::getDirName(path) + "/";
}

// The headers of the Headers phases of a target, in their order.
std::vector<Header>
getTargetHeaders(const project::Project &project,
                 const project::Target &target,
                 const std::map<std::string, TargetProduct> &products) {
  std::vector<Header> headers;
  auto product = products.find(target.id);
  const std::string productName =
      product == products.end() ? target.name : product->second.productName;

  for (const project::BuildPhase *phase : getPhases(project, target)) {
    if (phase->type != project::HEADERS)
      continue;

    for (const std::string &fileID : phase->files) {
      auto file = project.buildFiles.find(fileID);

      if (file == project.buildFiles.end())
        continue;

      auto ref = project.fileReferences.find(file->second.fileRef);

      if (ref == project.fileReferences.end() || !isHeader(ref->second))
        continue;

      Header header;
      header.name = util::getBaseName(ref->second.path);
      header.dir = getDir(project, ref->first);
      header.exported = hasAttribute(file->second, "Public") ||
                        hasAttribute(file->second, "Private");
      header.productName = productName;

      if (!header.dir.empty())
        headers.push_back(header);
    }
  }

  return headers;
}

hmap::Entry makeEntry(const std::string &key, const std::string &prefix,
                      const std::string &suffix) {
  hmap::Entry entry;
  entry.key = key;
  entry.prefix = prefix;
  entry.suffix = suffix;
  return entry;
}

// The header files of the project in the order of its groups.
void collectHeaders(const project::Project &project, const std::string &id,
                    std::set<std::string> &seen,
                    std::vector<std::string> &ids) {
  auto it = project.fileReferences.find(id);

  if (it == project.fileReferences.end() || !seen.insert(id).second)
    return;

  if (it->second.isGroup()) {
    for (const std::string &child : it->second.children)
      collectHeaders(project, child, seen, ids);
  } else if (isHeader(it->second)) {
    ids.push_back(id);
  }
}

// The targets in the order of T-all-target-headers.hmap: the others
// sorted by the file name of their first header, then the target itself.
// Measured with hmap-count (H10 H11 H12 H1 ... H9, whose headers are
// H10_1.h, ..., H1_1.h) and hmap-order (Alpha Mike Zulu); the same in two
// builds. Sorting by the length of the name, then by the name, fits these
// projects as well.
std::vector<const project::Target *>
getHeaderMapOrder(const project::Project &project,
                  const project::Target &target,
                  const std::map<std::string, TargetProduct> &products) {
  typedef std::pair<std::string, const project::Target *> Named;
  std::vector<Named> others;

  for (const project::Target *other : project.getTargets()) {
    if (other == &target)
      continue;

    const std::vector<Header> headers =
        getTargetHeaders(project, *other, products);
    others.push_back(std::make_pair(
        headers.empty() ? std::string() : headers[0].name, other));
  }

  std::stable_sort(others.begin(), others.end(),
                   [](const Named &a, const Named &b) {
                     return a.first < b.first;
                   });

  std::vector<const project::Target *> order;

  for (const auto &other : others)
    order.push_back(other.second);

  order.push_back(&target);
  return order;
}

} // unnamed namespace

bool isHeader(const project::FileReference &ref) {
  const std::string &type = ref.fileType();

  if (!type.empty())
    return type == "sourcecode.c.h" || type == "sourcecode.cpp.h";

  const std::string name = util::getBaseName(ref.path);
  const size_t dot = name.rfind('.');
  const std::string suffix =
      dot == std::string::npos ? std::string() : name.substr(dot + 1);
  return suffix == "h" || suffix == "hh" || suffix == "hpp" ||
         suffix == "hxx" || suffix == "h++";
}

std::vector<HeaderMap>
makeHeaderMaps(const project::Project &project,
               const project::Target &target,
               const std::map<std::string, TargetProduct> &products) {
  std::vector<HeaderMap> maps(6);
  // The files are named after PRODUCT_NAME, not after the target (measured
  // with a target that has another PRODUCT_NAME).
  auto product = products.find(target.id);
  const std::string name =
      product == products.end() ? target.name : product->second.productName;
  maps[0].name = name + "-own-target-headers.hmap";
  maps[1].name = name + "-project-headers.hmap";
  maps[2].name = name + "-all-target-headers.hmap";
  maps[3].name = name + "-all-non-framework-target-headers.hmap";
  maps[4].name = name + "-generated-files.hmap";
  maps[5].name = name + ".hmap";

  for (const Header &header : getTargetHeaders(project, target, products)) {
    const std::string qualified = header.productName + "/" + header.name;

    if (header.exported) {
      maps[0].entries.push_back(
          makeEntry(header.name, header.productName + "/", header.name));
    } else {
      maps[0].entries.push_back(
          makeEntry(header.name, header.dir, header.name));
      maps[0].entries.push_back(
          makeEntry(qualified, header.dir, header.name));
    }
  }

  // The headers that a target exports, by the path of the file, with the
  // product of the first target that exports it.
  std::map<std::string, std::string> exportedBy;
  std::vector<Header> targetHeaders;

  for (const project::Target *other : getHeaderMapOrder(project, target,
                                                        products)) {
    auto product = products.find(other->id);
    const bool framework =
        product != products.end() && product->second.framework;

    for (const Header &header :
         getTargetHeaders(project, *other, products)) {
      if (header.exported) {
        exportedBy.insert(
            std::make_pair(header.dir + header.name, header.productName));
        const hmap::Entry entry = makeEntry(
            header.productName + "/" + header.name, header.dir, header.name);
        maps[2].entries.push_back(entry);

        if (!framework)
          maps[3].entries.push_back(entry);
      }
    }
  }

  for (const project::Target *other : project.getTargets()) {
    const std::vector<Header> headers =
        getTargetHeaders(project, *other, products);
    targetHeaders.insert(targetHeaders.end(), headers.begin(), headers.end());
  }

  // The project headers are in the order of the groups of the project,
  // with the exported ones as "h.h" -> "Product/h.h", the others by their
  // path.
  std::set<std::string> seen;
  std::set<std::string> listed;
  std::vector<std::string> ids;
  collectHeaders(project, project.mainGroup, seen, ids);

  for (const std::string &id : ids) {
    const std::string dir = getDir(project, id);
    const std::string name =
        util::getBaseName(project.fileReferences.at(id).path);

    if (dir.empty())
      continue;

    listed.insert(dir + name);
    auto exported = exportedBy.find(dir + name);
    maps[1].entries.push_back(
        exported != exportedBy.end()
            ? makeEntry(name, exported->second + "/", name)
            : makeEntry(name, dir, name));
  }

  // Headers of a Headers phase that no group of the project lists.
  for (const Header &header : targetHeaders) {
    if (listed.insert(header.dir + header.name).second)
      maps[1].entries.push_back(
          header.exported
              ? makeEntry(header.name, header.productName + "/", header.name)
              : makeEntry(header.name, header.dir, header.name));
  }

  return maps;
}

} // namespace graph

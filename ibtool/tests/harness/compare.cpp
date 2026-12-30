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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "harness/compare.h"

#include <algorithm>
#include <cstring>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "harness/nib-model.h"
#include "harness/nib-text.h"

namespace harness {

using resources::NibArchive;

namespace {

const size_t MaxDifferences = 5; // of one file

struct Run {
  Comparison &comparison;
  // Placeholders of the UUIDs of each side, over all files.
  std::map<std::string, std::string> uuids[2];
};

std::string getPlaceholder(std::map<std::string, std::string> &uuids,
                           const std::string &uuid) {
  return uuids
      .emplace(uuid, "uuid-" + std::to_string(uuids.size()))
      .first->second;
}

std::string describe(const NibArchive &archive,
                     const NibArchive::Value &value) {
  switch (value.type) {
  case NibArchive::INT8:
  case NibArchive::INT16:
  case NibArchive::INT32:
  case NibArchive::INT64:
    return "int" + std::to_string(8 << value.type) + " " +
           std::to_string(value.integer);
  case NibArchive::BOOL_FALSE:
    return "false";
  case NibArchive::BOOL_TRUE:
    return "true";
  case NibArchive::FLOAT:
  case NibArchive::DOUBLE:
    return (value.type == NibArchive::FLOAT ? "float " : "double ") +
           std::to_string(value.number);
  case NibArchive::DATA:
    return "data \"" + util::clean(util::toString(value.data).substr(0, 60)) +
           "\"";
  case NibArchive::NIL:
    return "nil";
  case NibArchive::OBJECT:
    return "object " + std::to_string(value.integer) + " (" +
           archive.classes[archive.objects[value.integer].classIndex].name +
           ")";
  }
  return std::string();
}

std::string describeClass(const NibArchive &archive, size_t index) {
  const NibArchive::Class &entry = archive.classes[index];
  std::string text = entry.name;
  for (const uint32_t fallback : entry.fallbacks)
    text += " " + archive.classes[fallback].name;
  return text;
}

// The differences between two archives; each with the path from the root.
std::vector<std::string> compareArchives(const NibArchive &a,
                                         const NibArchive &b,
                                         const std::string &prefix) {
  std::vector<std::string> differences;
  const std::vector<std::string> paths = getPaths(a);
  if (a.trailer != b.trailer)
    differences.push_back(prefix + "trailer");
  for (size_t i = 0; i < a.objects.size() && i < b.objects.size() &&
                     differences.size() < MaxDifferences;
       ++i) {
    const NibArchive::Object &x = a.objects[i], &y = b.objects[i];
    const std::string at =
        prefix + std::to_string(i) + " " + paths[i] + ": ";
    if (describeClass(a, x.classIndex) != describeClass(b, y.classIndex)) {
      differences.push_back(at + "class " + describeClass(a, x.classIndex) +
                            " != " + describeClass(b, y.classIndex));
      continue;
    }
    for (size_t v = 0; v < std::max(x.values.size(), y.values.size()); ++v) {
      if (v >= x.values.size() || v >= y.values.size()) {
        const bool missing = v >= y.values.size();
        const NibArchive &side = missing ? a : b;
        differences.push_back(
            at + (missing ? "missing " : "additional ") +
            side.keys[(missing ? x : y).values[v].key]);
        break;
      }
      const NibArchive::Value &one = x.values[v], &other = y.values[v];
      if (a.keys[one.key] != b.keys[other.key]) {
        differences.push_back(at + "key " + a.keys[one.key] + " != " +
                              b.keys[other.key]);
        break;
      }
      if (one.type == NibArchive::DATA && other.type == NibArchive::DATA &&
          isNibArchive(one.data) && isNibArchive(other.data)) {
        NibArchive inner[2];
        std::string error;
        resources::parseNibArchive(one.data, inner[0], error);
        resources::parseNibArchive(other.data, inner[1], error);
        for (const std::string &difference : compareArchives(
                 inner[0], inner[1], at + a.keys[one.key] + "/"))
          differences.push_back(difference);
        continue;
      }
      // -0.0 and 0.0 are different bits.
      if (describe(a, one) != describe(b, other) || one.data != other.data ||
          std::memcmp(&one.number, &other.number, sizeof(one.number)))
        differences.push_back(at + a.keys[one.key] + " " + describe(a, one) +
                              " != " + describe(b, other));
    }
  }
  if (a.objects.size() != b.objects.size() &&
      differences.size() < MaxDifferences)
    differences.push_back(prefix + std::to_string(a.objects.size()) +
                          " objects != " + std::to_string(b.objects.size()));
  return differences;
}

void replaceUUIDs(NibArchive &archive,
                  std::map<std::string, std::string> &uuids) {
  for (const size_t object : findUUIDs(archive))
    for (NibArchive::Value &value : archive.objects[object].values)
      if (archive.keys[value.key] == "NS.bytes")
        value.data = util::toBytes(
            getPlaceholder(uuids, util::toString(value.data)));
}

// True if 'path' has 'prefix', a digit and one of 'ends' somewhere. Without
// std::regex, which GCC 16 warns about with sanitizers.
bool hasVersion(const std::string &path, const std::string &prefix,
                const std::string &ends) {
  for (size_t at = path.find(prefix); at != std::string::npos;
       at = path.find(prefix, at + 1)) {
    const size_t digit = at + prefix.size();
    if (digit < path.size() && path[digit] >= '0' && path[digit] <= '9' &&
        (ends.empty() || (digit + 1 < path.size() &&
                          ends.find(path[digit + 1]) != std::string::npos)))
      return true;
  }
  return false;
}

// The macOS version of a NIB for an old system, "" for the others.
std::string getRuntime(const std::string &path) {
  const bool old = hasVersion(path, "keyedobjects-10", "") ||
                   hasVersion(path, "-10.1", "/.");
  return old ? "10" : "";
}

void compareNibs(const util::Bytes &reference, const util::Bytes &ours,
                 const std::string &path, const std::string &name, Run &run) {
  Comparison &comparison = run.comparison;
  NibArchive a, b;
  std::string error;
  if (!resources::parseNibArchive(reference, a, error) ||
      !resources::parseNibArchive(ours, b, error)) {
    comparison.differences.push_back(name + ": " + error);
    return;
  }

  if (!b.trailer.empty()) {
    ++comparison.notRebuilt;
  } else if (!canRebuild(ours, getRuntime(path), error)) {
    comparison.differences.push_back(
        name + ": cannot be rebuilt with the class rules " + error);
    return;
  }

  const std::vector<std::string> strict =
      compareArchives(a, b, name + ": ");
  const bool storyboard = path.find(".storyboardc") != std::string::npos;
  if (strict.empty()) {
    // Equal UUIDs still have to stand for the same controllers as the ones in
    // the files that were compared before.
    if (storyboard && a.trailer.empty()) {
      NibArchive x = a, y = b;
      replaceUUIDs(x, run.uuids[0]);
      replaceUUIDs(y, run.uuids[1]);
      for (const std::string &difference : compareArchives(x, y, name + ": "))
        comparison.differences.push_back(difference);
    }
    return;
  }

  NibArchive x = a, y = b;
  const bool distinct =
      sortConnections(x, storyboard) && sortConnections(y, storyboard);
  renumber(x);
  renumber(y);
  if (distinct && compareArchives(x, y, "").empty()) {
    ++comparison.tolerated["order"];
    return;
  }
  if (storyboard && a.trailer.empty()) {
    replaceUUIDs(x, run.uuids[0]);
    replaceUUIDs(y, run.uuids[1]);
    if (distinct && compareArchives(x, y, "").empty()) {
      ++comparison.tolerated["uuid"];
      return;
    }
  }
  // What stays after the tolerances; all differences if two connections
  // could not be told apart.
  if (!distinct)
    comparison.differences.push_back(
        name + ": two connections cannot be told apart");
  for (const std::string &difference :
       distinct ? compareArchives(x, y, name + ": ") : strict)
    comparison.differences.push_back(difference);
}

// A property list with its dictionaries in the order of the keys, and the
// paths of StringsFiles.plist and the UUIDs of Info.plist replaced.
std::string normalizePlist(const plist::Value &value, const std::string &file,
                           const std::string &key,
                           std::map<std::string, std::string> &uuids) {
  if (value.isDict()) {
    std::map<std::string, std::string> entries;
    const bool isUUIDs = key == "NSViewControllerIdentifiersToUUIDs";
    for (size_t i = 0; i < value.size(); ++i)
      entries[value.keys[i]] =
          isUUIDs ? getPlaceholder(uuids, value.values[i].string)
                  : normalizePlist(value.values[i], file, value.keys[i],
                                   uuids);
    std::string text = "{";
    for (const auto &entry : entries)
      text += entry.first + "=" + entry.second + ";";
    return text + "}";
  }
  if (value.isArray()) {
    std::string text = "(";
    for (const plist::Value &item : value.values)
      text += normalizePlist(item, file, key, uuids) + ",";
    return text + ")";
  }
  std::string string = value.string;
  if (file == "StringsFiles.plist")
    string = util::getBaseName(string);
  if (value.type == plist::Value::BOOLEAN)
    string = value.boolean ? "true" : "false";
  return std::to_string(value.type) + ":" + string;
}

void compareFiles(const std::string &reference, const std::string &ours,
                  const std::string &name, Run &run) {
  util::Bytes a, b;
  if (!util::readFile(reference, a) || !util::readFile(ours, b)) {
    run.comparison.differences.push_back(name + ": cannot be read");
    return;
  }
  if (isNibArchive(a) && isNibArchive(b)) {
    compareNibs(a, b, reference, name, run);
    return;
  }
  if (util::endsWith(reference, ".plist")) {
    plist::Value x, y;
    const std::string file = util::getBaseName(reference);
    if (plist::parse(util::toString(a), x) &&
        plist::parse(util::toString(b), y) &&
        normalizePlist(x, file, "", run.uuids[0]) ==
            normalizePlist(y, file, "", run.uuids[1]))
      return;
  } else if (a == b) {
    return;
  }
  run.comparison.differences.push_back(name + ": other content");
}

void compareTrees(const std::string &reference, const std::string &ours,
                  const std::string &name, Run &run) {
  const bool folder = util::isDirectory(reference);
  if (!util::pathExists(reference) || !util::pathExists(ours) ||
      folder != util::isDirectory(ours)) {
    run.comparison.differences.push_back(name + ": missing or another kind");
    return;
  }
  if (!folder) {
    compareFiles(reference, ours, name, run);
    return;
  }

  std::vector<std::string> names, others;
  util::listDirectory(reference, names);
  util::listDirectory(ours, others);
  for (const std::string &other : others)
    if (!std::binary_search(names.begin(), names.end(), other))
      run.comparison.differences.push_back(name + "/" + other +
                                           ": additional");
  for (const std::string &entry : names)
    compareTrees(util::joinPath(reference, entry), util::joinPath(ours, entry),
                 name + "/" + entry, run);
}

bool writeTree(const std::string &path, const std::string &name,
               std::map<std::string, std::string> &uuids, std::string &text) {
  if (util::isDirectory(path)) {
    std::vector<std::string> entries;
    if (!util::listDirectory(path, entries))
      return false;
    std::sort(entries.begin(), entries.end());
    for (const std::string &entry : entries)
      if (!writeTree(util::joinPath(path, entry),
                     name.empty() ? entry : name + "/" + entry, uuids, text))
        return false;
    return true;
  }

  util::Bytes data;
  if (!util::readFile(path, data))
    return false;
  text += "== " + name + "\n";
  NibArchive archive;
  std::string error;
  plist::Value value;
  if (resources::parseNibArchive(data, archive, error)) {
    const bool storyboard = path.find(".storyboardc") != std::string::npos;
    if (!sortConnections(archive, storyboard))
      return false;
    renumber(archive);
    if (storyboard && archive.trailer.empty())
      replaceUUIDs(archive, uuids);
    std::string nib;
    if (!resources::writeNibArchive(archive, data, error) ||
        !writeText(data, nib))
      return false;
    text += nib;
  } else if (util::endsWith(path, ".plist") &&
             plist::parse(util::toString(data), value)) {
    text +=
        normalizePlist(value, util::getBaseName(path), "", uuids) + "\n";
  } else {
    text += util::toString(data);
  }
  return true;
}

} // unnamed namespace

bool writeProductsText(const std::string &path, std::string &text) {
  std::map<std::string, std::string> uuids;
  text.clear();
  return writeTree(path, "", uuids, text);
}

void compareProducts(const std::string &reference, const std::string &ours,
                     Comparison &comparison) {
  Run run{comparison, {}};
  compareTrees(reference, ours, util::getBaseName(reference), run);
}

} // namespace harness

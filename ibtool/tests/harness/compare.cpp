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
#include "harness/frames.h"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "harness/nib-model.h"
#include "harness/nib-text.h"
#include "harness/outlet-order.h"
#include "harness/storages.h"

namespace harness {

using resources::NibArchive;

namespace {

const size_t MaxDifferences = 5; // of one file

struct Run {
  Comparison &comparison;
  // Placeholders of the UUIDs of each side, over all files.
  std::map<std::string, std::string> uuids[2];
  // The frames of the document, empty without the tolerance for them.
  std::vector<View> frames;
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

// A class with the names of its fallbacks.
typedef std::pair<std::string, std::vector<std::string>> Class;
typedef std::vector<Class> Classes;

Class getClass(const NibArchive &archive, size_t index) {
  Class entry{archive.classes[index].name, {}};
  for (const uint32_t fallback : archive.classes[index].fallbacks)
    entry.second.push_back(archive.classes[fallback].name);
  return entry;
}

Classes getClasses(const NibArchive &archive) {
  Classes classes;
  for (size_t i = 0; i < archive.classes.size(); ++i)
    classes.push_back(getClass(archive, i));
  std::sort(classes.begin(), classes.end());
  return classes;
}

// The tables of classes and keys, whatever their order. Each name is there
// once.
void compareTables(const NibArchive &a, const NibArchive &b,
                   const std::string &prefix,
                   std::vector<std::string> &differences) {
  std::vector<std::string> keys = a.keys, others = b.keys;
  std::sort(keys.begin(), keys.end());
  std::sort(others.begin(), others.end());
  const Classes classes = getClasses(a), theirs = getClasses(b);
  if (classes != theirs)
    differences.push_back(prefix + "the tables of classes differ");
  if (keys != others)
    differences.push_back(prefix + "the tables of keys differ");
  const auto sameName = [](const Class &x, const Class &y) {
    return x.first == y.first;
  };
  for (const Classes *side : {&classes, &theirs})
    if (std::adjacent_find(side->begin(), side->end(), sameName) !=
        side->end())
      differences.push_back(prefix + "a class is twice in the table");
  for (const std::vector<std::string> *side : {&keys, &others})
    if (std::adjacent_find(side->begin(), side->end()) != side->end())
      differences.push_back(prefix + "a key is twice in the table");
}

// The differences between two archives; each with the path from the root.
std::vector<std::string> compareArchives(const Tree &left, const Tree &right,
                                         const std::string &prefix) {
  const NibArchive &a = left.archive, &b = right.archive;
  std::vector<std::string> differences;
  const Paths paths(a);
  if (a.trailer != b.trailer)
    differences.push_back(prefix + "trailer");
  for (size_t i = 0; i < a.objects.size() && i < b.objects.size() &&
                     differences.size() < MaxDifferences;
       ++i) {
    const NibArchive::Object &x = a.objects[i], &y = b.objects[i];
    // Built only for a difference.
    const auto at = [&] {
      return prefix + std::to_string(i) + " " + paths.get(i) + ": ";
    };
    if (getClass(a, x.classIndex) != getClass(b, y.classIndex)) {
      differences.push_back(at() + "class " + describeClass(a, x.classIndex) +
                            " != " + describeClass(b, y.classIndex));
      continue;
    }
    for (size_t v = 0; v < std::max(x.values.size(), y.values.size()); ++v) {
      if (v >= x.values.size() || v >= y.values.size()) {
        const bool missing = v >= y.values.size();
        const NibArchive &side = missing ? a : b;
        differences.push_back(
            at() + (missing ? "missing " : "additional ") +
            side.keys[(missing ? x : y).values[v].key]);
        break;
      }
      const NibArchive::Value &one = x.values[v], &other = y.values[v];
      if (a.keys[one.key] != b.keys[other.key]) {
        differences.push_back(at() + "key " + a.keys[one.key] + " != " +
                              b.keys[other.key]);
        break;
      }
      const auto first = left.embedded.find(i);
      const auto second = right.embedded.find(i);
      if (a.keys[one.key] == "NS.bytes" && first != left.embedded.end() &&
          second != right.embedded.end()) {
        for (const std::string &difference :
             compareArchives(*first->second, *second->second,
                             at() + a.keys[one.key] + "/"))
          differences.push_back(difference);
        continue;
      }
      // -0.0 and 0.0 are different bits.
      if (describe(a, one) != describe(b, other) || one.data != other.data ||
          std::memcmp(&one.number, &other.number, sizeof(one.number)))
        differences.push_back(at() + a.keys[one.key] + " " + describe(a, one) +
                              " != " + describe(b, other));
    }
  }
  if (a.objects.size() != b.objects.size() &&
      differences.size() < MaxDifferences)
    differences.push_back(prefix + std::to_string(a.objects.size()) +
                          " objects != " + std::to_string(b.objects.size()));
  compareTables(a, b, prefix, differences);
  return differences;
}

void replaceUUIDs(Tree &tree, std::map<std::string, std::string> &uuids) {
  for (const auto &entry : tree.embedded)
    replaceUUIDs(*entry.second, uuids);
  NibArchive &archive = tree.archive;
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

// Whether the product at 'path', or one that it is in, is a storyboard.
bool isStoryboard(const std::string &path, bool inner) {
  return inner || util::endsWith(util::getBaseName(path), ".storyboardc");
}

// Whether the archive of a NIB has the form that the encoder gives it.
bool checkRebuild(const Tree &tree, const std::string &path,
                  std::string &error) {
  if (canRebuild(tree, getRuntime(path), error))
    return true;
  error = "cannot be rebuilt with the class rules " + error;
  return false;
}

void compareNibs(const util::Bytes &reference, const util::Bytes &ours,
                 const std::string &path, const std::string &name,
                 bool storyboard, Run &run) {
  Comparison &comparison = run.comparison;
  Tree a, b, x, y;
  std::string error;
  if (!loadTree(reference, a, error) || !loadTree(ours, b, error) ||
      !loadTree(reference, x, error) || !loadTree(ours, y, error)) {
    comparison.differences.push_back(name + ": " + error);
    return;
  }

  if (!checkRebuild(b, path, error)) {
    comparison.differences.push_back(name + ": " + error);
    return;
  }

  // Apple's color profiles are not ours to write.
  bool icc = false;
  if (!hasColorProfile(b)) {
    icc = removeColorProfiles(a);
    removeColorProfiles(x);
  }

  // After the profiles, which shift the numbers of the objects.
  const size_t copies = removeStorageCopies(a, b);
  removeStorageCopies(x, y);
  const bool outlets = storyboard && tolerateOutletOrder(a, b);
  if (outlets)
    tolerateOutletOrder(x, y);
  size_t frames = 0;
  if (!run.frames.empty() && !storyboard) {
    frames = tolerateFrames(run.frames, a, b);
    tolerateFrames(run.frames, x, y);
  }

  const bool strict = compareArchives(a, b, "").empty();
  // The reason why no tolerance of the order applies.
  std::string problem;
  Sorting sorting;
  if (!strict) {
    sortConnections(x, storyboard, sorting);
    sortConnections(y, storyboard, sorting);
    if (!sorting.distinct)
      problem = "two connections cannot be told apart";
    else if (!sorting.keysFollow)
      problem = "NSOidsKeys does not follow the order of the connections";
    if (!problem.empty()) {
      comparison.differences.push_back(name + ": " + problem);
      for (const std::string &difference : compareArchives(a, b, name + ": "))
        comparison.differences.push_back(difference);
      return;
    }
    // Another numbering is only explained by a permutation.
    if ((sorting.permuted || sorting.collections) && isNumbered(a) &&
        isNumbered(b)) {
      renumber(x);
      renumber(y);
    }
  }

  // UUIDs stand for the same controllers over all files of a storyboard.
  const bool sorted = compareArchives(x, y, "").empty();
  if (storyboard && a.archive.trailer.empty()) {
    replaceUUIDs(x, run.uuids[0]);
    replaceUUIDs(y, run.uuids[1]);
  }
  const std::vector<std::string> differences =
      compareArchives(x, y, name + ": ");
  if (differences.empty() && icc)
    ++comparison.tolerated["icc"];
  if (differences.empty() && copies)
    comparison.tolerated["storage copies"] += copies;
  if (differences.empty() && outlets)
    ++comparison.tolerated["storyboard outlet order"];
  if (differences.empty() && frames)
    comparison.tolerated["frames"] += frames;
  if (differences.empty() && !strict) {
    if (sorting.permuted)
      ++comparison.tolerated["order"];
    if (sorting.collections)
      ++comparison.tolerated["collection order"];
    if (!sorted)
      ++comparison.tolerated["uuid"];
  }
  for (const std::string &difference : differences)
    comparison.differences.push_back(difference);
}

// A property list with its dictionaries in the order of the keys, and the
// paths of StringsFiles.plist and the UUIDs of Info.plist replaced.
plist::Value normalizePlist(const plist::Value &value, const std::string &file,
                            std::map<std::string, std::string> &uuids) {
  if (!value.isDict())
    return value;
  std::map<std::string, plist::Value> entries;
  for (size_t i = 0; i < value.size(); ++i)
    entries[value.keys[i]] = value.values[i];
  plist::Value result = plist::makeDict();
  for (auto &entry : entries) {
    plist::Value item = entry.second;
    if (file == "StringsFiles.plist" && item.isString()) {
      item = plist::makeString(util::getBaseName(item.string));
    } else if (file == "Info.plist" &&
               entry.first == "NSViewControllerIdentifiersToUUIDs" &&
               item.isDict()) {
      plist::Value names = normalizePlist(item, std::string(), uuids);
      for (plist::Value &uuid : names.values)
        if (uuid.isString() && isUUID(uuid.string))
          uuid = plist::makeString(getPlaceholder(uuids, uuid.string));
      item = names;
    } else {
      item = normalizePlist(item, std::string(), uuids);
    }
    result.set(entry.first, item);
  }
  return result;
}

void compareFiles(const std::string &reference, const std::string &ours,
                  const std::string &name, bool storyboard, Run &run) {
  util::Bytes a, b;
  if (!util::readFile(reference, a) || !util::readFile(ours, b)) {
    run.comparison.differences.push_back(name + ": cannot be read");
    return;
  }
  if (isNibArchive(a) && isNibArchive(b)) {
    compareNibs(a, b, reference, name, storyboard, run);
    return;
  }
  if (util::endsWith(reference, ".plist")) {
    plist::Value x, y;
    const std::string file = util::getBaseName(reference);
    if (plist::parse(util::toString(a), x) &&
        plist::parse(util::toString(b), y) &&
        plist::writeXML(normalizePlist(x, file, run.uuids[0])) ==
            plist::writeXML(normalizePlist(y, file, run.uuids[1])))
      return;
  } else if (a == b) {
    return;
  }
  run.comparison.differences.push_back(name + ": other content");
}

void compareTrees(const std::string &reference, const std::string &ours,
                  const std::string &name, bool inStoryboard, Run &run) {
  const bool storyboard = isStoryboard(reference, inStoryboard);
  const bool folder = util::isDirectory(reference);
  if (!util::pathExists(reference) || !util::pathExists(ours) ||
      folder != util::isDirectory(ours)) {
    run.comparison.differences.push_back(name + ": missing or another kind");
    return;
  }
  if (!folder) {
    compareFiles(reference, ours, name, storyboard, run);
    return;
  }

  std::vector<std::string> names, others;
  const bool listed = util::listDirectory(reference, names);
  if (!listed || !util::listDirectory(ours, others)) {
    run.comparison.differences.push_back(
        name + ": cannot list " + (listed ? ours : reference));
    return;
  }
  for (const std::string &other : others)
    if (!std::binary_search(names.begin(), names.end(), other))
      run.comparison.differences.push_back(name + "/" + other +
                                           ": additional");
  for (const std::string &entry : names)
    compareTrees(util::joinPath(reference, entry), util::joinPath(ours, entry),
                 name + "/" + entry, storyboard, run);
}

bool writeProduct(const std::string &path, const std::string &name,
                  bool inStoryboard, bool reference,
                  std::map<std::string, std::string> &uuids,
                  std::string &text) {
  const bool storyboard = isStoryboard(path, inStoryboard);
  if (util::isDirectory(path)) {
    std::vector<std::string> entries;
    if (!util::listDirectory(path, entries))
      return false;
    std::sort(entries.begin(), entries.end());
    for (const std::string &entry : entries)
      if (!writeProduct(util::joinPath(path, entry),
                        name.empty() ? entry : name + "/" + entry, storyboard,
                        reference, uuids, text))
        return false;
    return true;
  }

  util::Bytes data;
  if (!util::readFile(path, data))
    return false;
  text += "== " + name + "\n";
  Tree tree;
  std::string error;
  plist::Value value;
  if (isNibArchive(data)) {
    Sorting sorting;
    // Before anything is sorted, which would hide wrong numbers.
    if (!loadTree(data, tree, error) || !checkRebuild(tree, path, error))
      return false;
    if (reference)
      removeColorProfiles(tree);
    else if (hasColorProfile(tree))
      return false;
    sortConnections(tree, storyboard, sorting);
    if (!sorting.distinct || !sorting.keysFollow)
      return false;
    if (sorting.permuted || sorting.collections)
      renumber(tree);
    if (storyboard && tree.archive.trailer.empty())
      replaceUUIDs(tree, uuids);
    sortEmbeddedTables(tree);
    std::string nib;
    if (!writeText(writeTree(tree), nib))
      return false;
    text += nib;
  } else if (util::endsWith(path, ".plist") &&
             plist::parse(util::toString(data), value)) {
    text += plist::writeXML(
        normalizePlist(value, util::getBaseName(path), uuids));
  } else {
    text += util::toString(data);
  }
  return true;
}

} // unnamed namespace

bool writeProductsText(const std::string &path, std::string &text,
                       bool reference) {
  std::map<std::string, std::string> uuids;
  text.clear();
  return writeProduct(path, "", /*inStoryboard=*/false, reference, uuids,
                      text);
}

void compareProducts(const std::string &reference, const std::string &ours,
                     Comparison &comparison, const std::string &document) {
  Run run{comparison, {}, {}};
  if (!document.empty() && !readFrames(document, run.frames))
    run.frames.clear();
  compareTrees(reference, ours, util::getBaseName(reference),
               /*inStoryboard=*/false, run);
}

bool readList(const std::string &path,
              std::vector<std::pair<std::string, std::string>> &rows,
              std::string &error) {
  std::ifstream list(path);
  if (!list) {
    error = "cannot open " + path;
    return false;
  }
  std::string line;
  for (size_t number = 1; std::getline(list, line); ++number) {
    const size_t tab = line.find('\t');
    if (tab == std::string::npos || !tab || tab + 1 == line.size() ||
        line.find('\t', tab + 1) != std::string::npos) {
      error = path + ":" + std::to_string(number) +
              ": not two paths with a tab between them";
      return false;
    }
    rows.emplace_back(line.substr(0, tab), line.substr(tab + 1));
  }
  if (list.bad() || rows.empty()) {
    error = list.bad() ? "cannot read " + path : path + " has no paths";
    return false;
  }
  return true;
}

} // namespace harness

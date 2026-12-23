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

#include "common/formats/extract/extractor.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "common/base/util/format.h"
#include "common/base/util/text.h"
#include "common/formats/extract/names.h"
#include "common/formats/extract/output.h"
#include "common/formats/extract/tree-writer.h"

namespace unpack {

namespace {

// The size of the pieces in which a file is copied.
const size_t CopyPieceSize = 1u << 20;

// The most directories of a path that are kept open. A process with a low
// limit of descriptors keeps fewer, and none leaves room for the files and
// the input.
const size_t MaxOpenLevels = 32;
const unsigned SpareDescriptors = 64;

size_t openLevels() {
  const unsigned limit = platform::getDescriptorLimit();
  return limit <= SpareDescriptors
             ? 0
             : std::min<size_t>(limit - SpareDescriptors, MaxOpenLevels);
}

// What a path costs in memory besides its bytes.
const uint64_t EntryOverhead = 64;

bool hasSpecialBits(const Entry &entry) {
  return entry.hasMode && (entry.mode & 07000) != 0;
}

// Why a directory of the target that existed cannot be entered.
std::string notEntered(platform::Directory &from, const std::string &name,
                       const std::string &path, int errorNumber) {
  platform::FileInfo info;

  if (from.getInfo(name, info)) {
    if (info.type == platform::FILE_SYMLINK)
      return quote(path) + " is a symbolic link; it is not followed";

    if (info.type != platform::FILE_DIRECTORY)
      return quote(path) + " is not a directory";
  }

  return "cannot open " + quote(path) + ": " +
         platform::getErrorMessage(errorNumber);
}

// The order of paths in which '/' is below every other byte, so that the
// entries below a directory follow it.
bool beforeInTree(const std::string &a, const std::string &b) {
  return std::lexicographical_compare(
      a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        const unsigned left = x == '/' ? 0 : static_cast<unsigned char>(x);
        const unsigned right = y == '/' ? 0 : static_cast<unsigned char>(y);
        return left < right;
      });
}

} // unnamed namespace

Limits::Limits()
    : maxBytes(64ull << 30), maxEntries(50000000), maxDepth(1024),
      maxRetainedBytes(1ull << 30), maxLinkTarget(65536) {}

Extractor::Extractor(platform::Directory &root, const Limits &limits,
                     const std::vector<std::string> &selection)
    : root(root), limits(limits), selection(selection),
      matched(selection.size(), false), secondPass(false), entries(0),
      plannedBytes(0), plannedMemory(0), retained(0), bytes(0), files(0),
      directories(0), links(0), stripped(0),
      written(0), progress(nullptr), replace(false), linked(0), linkCopies(0),
      rootNames(nullptr), maxLevels(openLevels()), deepDepth(0),
      missing(false), lastParent(&root),
      fileSize(0), comparing(false), compared(0) {}

Extractor::~Extractor() { removeCurrent(); }

void Extractor::startThreads(unsigned threads) {
  tree = TreeWriter::create(root, threads, progress);
}

void Extractor::announce(const std::string &line) {
  if (tree)
    tree->note(line);
  else if (progress != nullptr)
    progress->entry(line);
}

bool Extractor::settle(std::string &error) {
  if (!tree || tree->settle(error))
    return true;

  unreadable = tree->getUnreadable();
  return false;
}

bool Extractor::settled(bool done, std::string &error) {
  return (!tree || (done && !tree->hasFailed()) || settle(error)) && done;
}

void Extractor::abandon(std::string &error) {
  std::string earlier; // was reported, or there was none
  removeCurrent(&error);
  settle(earlier);
}

Entry Extractor::DirectoryInfo::attributes() const {
  Entry entry;
  entry.type = Entry::DIRECTORY;
  entry.hasMode = hasMode;
  entry.mode = mode;
  entry.hasMtime = hasMtime;
  entry.mtime = mtime;
  return entry;
}

bool Extractor::Names::find(const std::string &name, size_t &index) const {
  const std::vector<std::string>::const_iterator it =
      std::lower_bound(names.begin(), names.end(), name);

  index = static_cast<size_t>(it - names.begin());
  return it != names.end() && *it == name;
}

bool Extractor::isInput(const platform::FileInfo &info) const {
  return std::find(input.begin(), input.end(),
                   FileKey(info.device, info.file)) != input.end();
}

// Reads the names of a directory that existed before, once for each
// directory (by identity).
bool Extractor::namesOf(platform::Directory &dir, const std::string &path,
                        Names *&names, std::string &error) {
  uint64_t device = 0, file = 0;

  if (!dir.getIdentity(device, file)) {
    error = "cannot examine " + quote(path) + ": " + systemError();
    return false;
  }

  Names &known = existing[FileKey(device, file)];

  if (!known.listed) {
    const uint64_t budget =
        retained < limits.maxRetainedBytes ? limits.maxRetainedBytes - retained
                                           : 0;
    std::vector<std::string> list;

    if (!dir.listNames(list, budget)) {
      if (errno == EFBIG)
        error = "the target has too many entries to keep their names "
                "(limit " + std::to_string(limits.maxRetainedBytes) +
                " bytes with the names of the archive)";
      else
        error = "cannot list " + quote(path.empty() ? "." : path) + ": " +
                systemError();

      return false;
    }

    for (const std::string &name : list)
      retained += name.size() + EntryOverhead;

    known.names.swap(list);
    known.claimed.assign(known.names.size(), 0);
    known.listed = true;
  }

  names = &known;
  return true;
}

bool Extractor::rootReady(std::string &error) {
  return namesOf(root, "", rootNames, error);
}

bool Extractor::check(const Entry &entry,
                      std::vector<std::string> &components,
                      std::string &error) const {
  std::string reason;

  if (!splitName(entry.path, components, reason)) {
    error = quote(entry.path) + ": " + reason;
    return false;
  }

  if (components.empty() && entry.type != Entry::DIRECTORY) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (components.size() > limits.maxDepth) {
    error = quote(entry.path) + ": the path is deeper than the limit of " +
            std::to_string(limits.maxDepth) + " directories";
    return false;
  }

  return true;
}

bool Extractor::scan(const Entry &entry, bool &selected, std::string &error) {
  std::vector<std::string> components;
  selected = false;

  if (!secondPass && ++entries > limits.maxEntries) {
    error = "the archive has more than " + std::to_string(limits.maxEntries) +
            " entries";
    return false;
  }

  if (!check(entry, components, error))
    return false;

  // The directory that is the root of the archive is the target.
  if (components.empty())
    return true;

  const std::string path = joinName(components, components.size());

  if (selection.empty()) {
    selected = true;
  } else {
    for (size_t i = 0; i < selection.size(); i++) {
      if (isSelectedBy(selection[i], path)) {
        selected = true;

        if (!secondPass)
          matched[i] = true;
      }
    }
  }

  if (selected && entry.type == Entry::OTHER) {
    error = quote(entry.path) + " is " +
            (entry.kind.empty() ? "a special file" : entry.kind) +
            ", which is not extracted";
    return false;
  }

  return true;
}

bool Extractor::checkTarget(const Entry &entry, std::string &error) const {
  if (entry.link.empty() || entry.link.size() > limits.maxLinkTarget ||
      entry.link.find('\0') != std::string::npos) {
    error = quote(entry.path) + ": the symbolic link target is " +
            (entry.link.empty() ? "empty"
                                : entry.link.size() > limits.maxLinkTarget
                                      ? "too long"
                                      : "not valid");
    return false;
  }

  return true;
}

bool Extractor::planPath(const Entry &entry, std::string &error) {
  std::vector<std::string> components;

  if (!check(entry, components, error))
    return false;

  std::string path;

  for (size_t i = 0; i < components.size(); i++) {
    if (i)
      path += '/';

    path += components[i];
    const bool last = i + 1 == components.size();
    const Planned kind = entry.type == Entry::DIRECTORY ? DIRECTORY : OTHER;
    auto it = planned.find(path);

    if (it == planned.end()) {
      if (!retainPlan(path.size(), error))
        return false;

      planned[path] = last ? kind : IMPLICIT;
    } else if (last && it->second == IMPLICIT && kind == DIRECTORY) {
      it->second = DIRECTORY;
    } else if (last || it->second == OTHER) {
      return collision(path, EEXIST, error);
    }
  }

  return true;
}

bool Extractor::planTarget(const Entry &entry, std::string &error) {
  return checkTarget(entry, error) &&
         retainPlan(entry.path.size() + entry.link.size(), error);
}

bool Extractor::retainPlan(uint64_t size, std::string &error) {
  if (!retain(size, error))
    return false;

  plannedMemory += size + EntryOverhead;
  return true;
}

bool Extractor::planLink(const std::string &path, std::string &error) {
  // Allow for a group, its vectors and both offset indexes even if this
  // entry later turns out to share a group or to carry its own data.
  return retain(path.size() + 512, error);
}

void Extractor::startSecondPass() {
  secondPass = true;
  // The write pass uses this space for created directories and pending
  // symbolic links. Hard-link indexes are still needed.
  planned.clear();
  retained -= plannedMemory;
  plannedMemory = 0;
  // What a first pass found while it only looked is not true after the
  // directories are created.
  closeDirectories();
}

bool Extractor::checkSelection(std::string &error) const {
  for (size_t i = 0; i < selection.size(); i++) {
    // The root selects everything and always matches.
    if (!matched[i] && !selection[i].empty()) {
      error = "no such entry: " + quote(selection[i]);
      return false;
    }
  }

  return true;
}

bool Extractor::retain(uint64_t size, std::string &error) {
  retained += size + EntryOverhead;

  if (retained > limits.maxRetainedBytes) {
    error = "the archive has too many names and link records to keep "
            "in memory (limit " +
            std::to_string(limits.maxRetainedBytes) + " bytes)";
    return false;
  }

  return true;
}

// Decides what to do with a destination in a directory whose names are
// known. 'replacing' tells that the name existed and its entry is replaced
// through a temporary name. CLAIM marks the name as taken by this run and
// rejects one that was taken; REUSE does not reject it (the deferred
// symbolic links, which were marked); CHECK only looks.
bool Extractor::checkExisting(const Parent &parent, const std::string &name,
                              const std::string &path, Entry::Type type,
                              CheckMode mode, bool &replacing,
                              std::string &error) {
  size_t index = 0;
  replacing = false;

  if (parent.names == nullptr)
    return true;

  if (!parent.names->find(name, index)) {
    // A new name, or another spelling of one that exists. Nothing was written
    // when a first pass looks, so what it finds is not from this run; later
    // the exclusive creation finds it.
    platform::FileInfo other;

    if (mode == CHECK && parent.dir->getInfo(name, other))
      return collision(path, EEXIST, error);

    return true;
  }

  if (mode != REUSE && parent.names->claimed[index]) {
    error = quote(path) + " collides with another entry that has the same "
            "path";
    return false;
  }

  platform::FileInfo info;

  if (!parent.dir->getInfo(name, info)) {
    // Gone since it was listed. It is a new name now.
    if (errno == ENOENT)
      return true;

    error = "cannot examine " + quote(path) + ": " + systemError();
    return false;
  }

  if (type == Entry::DIRECTORY) {
    if (info.type != platform::FILE_DIRECTORY) {
      error = quote(path) + " is " +
              (info.type == platform::FILE_SYMLINK ? "a symbolic link"
               : info.type == platform::FILE_REGULAR ? "a file"
                                                     : "a special file") +
              " in the target, not a directory; it is not replaced";
      return false;
    }

    return true;
  }

  if (info.type == platform::FILE_DIRECTORY) {
    error = quote(path) + " is a directory in the target; it is not "
            "replaced by " +
            (type == Entry::SYMLINK ? "a symbolic link" : "a file");
    return false;
  }

  if (info.type != platform::FILE_REGULAR &&
      info.type != platform::FILE_SYMLINK) {
    error = quote(path) + " is a special file in the target; it is not "
            "replaced";
    return false;
  }

  if (isInput(info)) {
    error = quote(path) + " is the input file; it is not replaced";
    return false;
  }

  if (!replace) {
    error = quote(path) + " exists; use -f to replace it";
    return false;
  }

  if (mode == CLAIM)
    parent.names->claimed[index] = 1;

  replacing = true;
  return true;
}

void Extractor::closeDirectories() {
  levels.clear();
  deep.dir.close();
  deepDepth = 0;
  deepPath.clear();
  missing = false;
  lastParent = &root;
}

// Keeps 'dir', the directory at 'depth' of 'components', whose ancestors are
// the open ones. 'dir' gets the descriptor that was replaced, if any.
void Extractor::addLevel(const std::vector<std::string> &components,
                         size_t depth, platform::Directory &dir,
                         Names *names) {
  if (depth > maxLevels) {
    deep.dir.swap(dir);
    deep.names = names;
    deepDepth = depth;
    deepPath = joinName(components, depth);
    return;
  }

  while (levels.size() >= depth)
    levels.pop_back();

  levels.emplace_back();
  Level &level = levels.back();
  level.name = components[depth - 1];
  level.dir.swap(dir);
  level.names = names;
}

bool Extractor::openParent(const std::vector<std::string> &components,
                           bool create, Parent &result, std::string &error) {
  return openDirectory(components, components.size() - 1, create, result,
                       error);
}

// openParent() for what the threads write: a directory that this run created
// is not opened but found by its node, and with 'create' the missing ones
// below it are given to the threads. What a single thread would find in it,
// they find when they create the name.
bool Extractor::findParent(const std::vector<std::string> &components,
                           bool create, Parent &result, std::string &error) {
  typedef std::map<std::string, DirectoryInfo>::iterator Iterator;
  const size_t count = components.size() - 1;
  size_t depth = count;
  Iterator it = created.end();

  if (tree) {
    while (depth != 0 && (it = created.find(joinName(components, depth))) ==
                             created.end())
      depth--;
  }

  if (it == created.end()) {
    if (!openParent(components, create, result, error))
      return false;

    if (!tree || result.dir == nullptr ||
        (it = created.find(joinName(components, count))) == created.end())
      return true;

    // It did not exist, and this thread created it.
    depth = count;
  }

  result = Parent();

  if (it->second.node == nullptr)
    it->second.node = tree->addDirectory(it->first);

  while (depth < count) {
    if (!create)
      return true;

    const std::string path = joinName(components, ++depth);

    if (!retain(path.size(), error))
      return false;

    TreeNode *const node =
        tree->makeDirectory(*it->second.node, path, std::string());
    it = created.insert(std::make_pair(path, DirectoryInfo())).first;
    it->second.node = node;
    directories++;
  }

  result.node = it->second.node;
  return true;
}

// Opens the directory of the first 'count' components. With 'create' the
// missing directories of it are created as private ones; without it the walk
// stops at the first one that is missing and 'result' has no directory. A
// directory that existed before is entered, not changed; one that did not is
// created, and a name that the file system finds although the list of the
// directory above does not have it is an alias of an existing name.
bool Extractor::openDirectory(const std::vector<std::string> &components,
                              size_t count, bool create, Parent &result,
                              std::string &error) {
  if (missing && !create && joinName(components, count) == missingPath) {
    result = Parent();
    return true;
  }

  missing = false;

  // The open ancestors that are on the path stay.
  size_t depth = 0;

  while (depth < levels.size() && depth < count &&
         levels[depth].name == components[depth])
    depth++;

  while (levels.size() > depth)
    levels.pop_back();

  Level *from = depth == 0 ? nullptr : &levels[depth - 1];

  if (depth == maxLevels && deepDepth != 0 && deepDepth <= count &&
      joinName(components, deepDepth) == deepPath) {
    from = &deep;
    depth = deepDepth;
  } else {
    deep.dir.close();
    deepDepth = 0;
    deepPath.clear();
  }

  std::string prefix = joinName(components, depth);

  while (depth < count) {
    platform::Directory &above = from != nullptr ? from->dir : root;
    Names *aboveNames = from != nullptr ? from->names : rootNames;
    const std::string &name = components[depth];
    platform::Directory next;
    Names *nextNames = nullptr;
    size_t index = 0;

    if (depth != 0)
      prefix += '/';

    prefix += name;

    if (created.find(prefix) != created.end()) {
      if (!above.openChild(name, next)) {
        error = "cannot open " + quote(prefix) + ": " + systemError();
        return false;
      }
    } else if (aboveNames != nullptr && aboveNames->find(name, index)) {
      // It existed before: enter it. A file or link at the name is an error
      // for the entry, also with replacement.
      if (aboveNames->claimed[index]) {
        error = quote(prefix) + " collides with another entry: a file and "
                "a directory with one name";
        return false;
      }

      if (!above.openChild(name, next)) {
        error = notEntered(above, name, prefix, errno);
        return false;
      }

      if (!namesOf(next, prefix, nextNames, error))
        return false;
    } else if (create) {
      if (!retain(prefix.size(), error))
        return false;

      if (!above.makeChild(name, next))
        return collision(prefix, errno, error);

      created[prefix] = DirectoryInfo();
      directories++;

      if (tree)
        tree->created(prefix);
    } else {
      // Not created yet. An entry that is there under another spelling is
      // found now, so that nothing is written before the error.
      platform::FileInfo info;

      if (aboveNames != nullptr) {
        if (above.getInfo(name, info))
          return collision(prefix, EEXIST, error);

        if (errno != ENOENT) {
          error = "cannot examine " + quote(prefix) + ": " + systemError();
          return false;
        }
      }

      missing = true;
      missingPath = joinName(components, count);
      result = Parent();
      return true;
    }

    depth++;
    addLevel(components, depth, next, nextNames);
    from = depth > maxLevels ? &deep : &levels[depth - 1];
  }

  result.dir = from != nullptr ? &from->dir : &root;
  result.names = from != nullptr ? from->names : rootNames;
  lastParent = result.dir;
  return true;
}

bool Extractor::checkDestination(const Entry &entry, std::string &error) {
  std::vector<std::string> components;
  Parent parent;
  bool replacing = false;

  if (!root.isOpen())
    return true;

  if (!check(entry, components, error))
    return false;

  if (components.empty())
    return true;

  if (!openParent(components, false, parent, error))
    return false;

  if (parent.dir == nullptr)
    return true;

  return checkExisting(parent, components.back(),
                       joinName(components, components.size()), entry.type,
                       CHECK, replacing, error);
}

bool Extractor::makeDirectory(const Entry &entry, std::string &error) {
  return settled(placeDirectory(entry, error), error);
}

bool Extractor::placeDirectory(const Entry &entry, std::string &error) {
  std::vector<std::string> components;
  Parent parent;

  if (!check(entry, components, error))
    return false;

  if (components.empty())
    return true;

  if (!findParent(components, true, parent, error))
    return false;

  const std::string path = joinName(components, components.size());
  const std::string line =
      util::escape(entry.path) +
      (entry.path.empty() || entry.path.back() != '/' ? "/" : "");
  std::map<std::string, DirectoryInfo>::iterator it = created.find(path);

  if (it == created.end()) {
    bool replacing = false;
    size_t index = 0;

    if (parent.names != nullptr && parent.names->find(components.back(),
                                                      index)) {
      // A directory that existed before: it keeps its mode and time.
      platform::FileInfo info;

      if (!checkExisting(parent, components.back(), path, Entry::DIRECTORY,
                         CLAIM, replacing, error))
        return false;

      if (!parent.dir->getInfo(components.back(), info)) {
        error = "cannot examine " + quote(path) + ": " + systemError();
        return false;
      }

      Names &own = existing[FileKey(info.device, info.file)];

      if (own.explicitSeen) {
        error = quote(entry.path) + " is a directory that is in the archive "
                "twice";
        return false;
      }

      own.explicitSeen = true;
      announce(line);
      return true;
    }

    if (!retain(path.size(), error))
      return false;

    TreeNode *node = nullptr;

    if (parent.node != nullptr) {
      node = tree->makeDirectory(*parent.node, path, line);
    } else {
      platform::Directory child;

      if (!parent.dir->makeChild(components.back(), child))
        return collision(path, errno, error);

      if (tree)
        tree->created(path);

      announce(line);
      // The entries of the directory come next, as a rule.
      addLevel(components, components.size(), child, nullptr);
    }

    it = created.insert(std::make_pair(path, DirectoryInfo())).first;
    it->second.node = node;
    directories++;
  } else if (it->second.hasEntry) {
    error = quote(entry.path) + " is a directory that is in the archive "
            "twice";
    return false;
  } else {
    announce(line);
  }

  it->second.hasEntry = true;
  it->second.hasMode = entry.hasMode;
  it->second.mode = entry.mode & 0777;
  it->second.hasMtime = entry.hasMtime;
  it->second.mtime = entry.mtime;

  if (hasSpecialBits(entry))
    stripped++;

  return true;
}

bool Extractor::makeSymlink(const Entry &entry, std::string &error) {
  return settled(placeSymlink(entry, error), error);
}

bool Extractor::placeSymlink(const Entry &entry, std::string &error) {
  std::vector<std::string> components;

  if (!check(entry, components, error))
    return false;

  if (components.empty()) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (!checkTarget(entry, error))
    return false;

  Link link;
  link.path = joinName(components, components.size());
  link.entry = entry;

  if (!retain(link.path.size() + entry.link.size(), error))
    return false;

  // The link is created at the end, but its name is taken now, so that a
  // file or another link with this name is an error when it comes.
  Parent parent;
  bool replacing = false;

  if (!findParent(components, false, parent, error))
    return false;

  if (parent.dir != nullptr &&
      !checkExisting(parent, components.back(), link.path, Entry::SYMLINK,
                     CLAIM, replacing, error))
    return false;

  deferred.push_back(link);
  links++;
  return true;
}

bool Extractor::makeHardLink(const std::string &sourcePath, const Entry &entry,
                             std::string &error) {
  return settled(placeHardLink(sourcePath, entry, error), error);
}

bool Extractor::placeHardLink(const std::string &sourcePath,
                              const Entry &entry, std::string &error) {
  std::vector<std::string> components, source;
  std::string reason;
  HardLink link;

  if (!check(entry, components, error))
    return false;

  if (components.empty()) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (!splitName(sourcePath, source, reason) || source.empty()) {
    error = "internal error: no file to link to";
    return false;
  }

  link.source = joinName(source, source.size());
  link.entry = entry;

  if (!retain(link.source.size() + entry.path.size(), error))
    return false;

  // The link is created at the end, but its name is taken now, as for a
  // symbolic link.
  Parent parent;
  bool replacingHere = false;

  if (!findParent(components, false, parent, error))
    return false;

  if (parent.dir != nullptr &&
      !checkExisting(parent, components.back(),
                     joinName(components, components.size()), Entry::FILE,
                     CLAIM, replacingHere, error))
    return false;

  if (hasSpecialBits(entry))
    stripped++;

  hardLinks.push_back(link);
  return true;
}

bool Extractor::openSource(const std::vector<std::string> &components,
                           std::string &error) {
  const std::string path = joinName(components, components.size() - 1);

  if (linkSource.isOpen() && path == linkSourcePath)
    return true;

  linkSource.close();
  platform::Directory current, next;
  platform::Directory *from = &root;

  for (size_t i = 0; i + 1 < components.size(); i++) {
    if (!from->openChild(components[i], next)) {
      error = "cannot open " + quote(joinName(components, i + 1)) + ": " +
              systemError();
      return false;
    }

    current.swap(next);
    from = &current;
  }

  // The root is opened again, so that 'linkSource' is always its own.
  if (components.size() == 1 && !root.duplicate(current)) {
    error = "cannot open the target again: " + systemError();
    return false;
  }

  linkSource.swap(current);
  linkSourcePath = path;
  return true;
}

// Creates one deferred hard link, or a copy where no link can be made. With
// replacement the new entry has a temporary name first.
bool Extractor::writeHardLink(const HardLink &link, std::string &error) {
  std::vector<std::string> components, source;
  std::string reason;
  Parent parent;
  bool replacingHere = false;
  splitName(link.entry.path, components, reason);
  splitName(link.source, source, reason);
  const std::string path = joinName(components, components.size());

  if (!openParent(components, true, parent, error) ||
      !checkExisting(parent, components.back(), path, Entry::FILE, REUSE,
                     replacingHere, error) ||
      !openSource(source, error))
    return false;

  const std::string &name = components.back();
  std::string made = name;
  const bool done =
      replacingHere
          ? parent.dir->makeTempHardLink(linkSource, source.back(), made)
          : parent.dir->makeHardLink(linkSource, source.back(), name);

  if (!done) {
    const int errorNumber = errno;

    if (errorNumber != EPERM && errorNumber != EMLINK &&
        errorNumber != ENOTSUP && errorNumber != EOPNOTSUPP &&
        errorNumber != EXDEV)
      return collision(path, errorNumber, error);

    platform::FileReader reader;

    if (!reserveBytes(link.entry, 1, error))
      return false;

    if (!linkSource.openFile(source.back(), reader)) {
      error = "cannot read " + quote(link.source) + " again to copy it: " +
              systemError();
      return false;
    }

    if (reader.getSize() != link.entry.size) {
      error = quote(link.entry.path) + " is a hard link to " +
              quote(link.source) + ", which has another size";
      return false;
    }

    primary = Entry();
    primary.path = link.source;
    primary.size = link.entry.size;
    linkCopies++;
    return copyTo(reader, link.entry, REUSE, error);
  }

  if (replacingHere) {
    const bool renamed = parent.dir->renameEntry(made, name);

    if (!renamed)
      error = "cannot replace " + quote(path) + ": " + systemError();

    // rename() does nothing if both names are the same file already.
    if (!parent.dir->removeFile(made) && errno != ENOENT && !renamed)
      error += "; cannot remove " + quote(made) + ": " + systemError();

    if (!renamed)
      return false;
  }

  linked++;
  announce(util::escape(link.entry.path) +
           (replacingHere ? " (replaced)" : ""));
  return true;
}

bool Extractor::createFile(const Entry &entry, CheckMode mode,
                           std::string &error) {
  std::vector<std::string> components;

  if (!check(entry, components, error))
    return false;

  if (components.empty()) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  Parent parent;
  const std::string path = joinName(components, components.size());

  if (!openParent(components, true, parent, error))
    return false;

  bool replaceHere = false;

  if (!checkExisting(parent, components.back(), path, entry.type, mode,
                     replaceHere, error))
    return false;

  if (!output.create(*parent.dir, components.back(), path, replaceHere,
                     error))
    return false;

  fileSize = entry.size;
  files++;

  if (progress != nullptr)
    progress->update(files, written);

  return true;
}

// Counts 'count' copies of the data of 'entry' against the limit.
bool Extractor::reserveBytes(const Entry &entry, uint64_t count,
                             std::string &error) {
  return countBytes(bytes, entry, count, error);
}

bool Extractor::planBytes(const Entry &entry, uint64_t count,
                          std::string &error) {
  return countBytes(plannedBytes, entry, count, error);
}

bool Extractor::countBytes(uint64_t &total, const Entry &entry, uint64_t count,
                           std::string &error) {
  if (total > limits.maxBytes ||
      (entry.size != 0 && (count > UINT64_MAX / entry.size ||
                           entry.size * count > limits.maxBytes - total))) {
    error = quote(entry.path) + " would make the output larger than the "
            "limit of " + std::to_string(limits.maxBytes) + " bytes";

    if (!limits.maxBytesOption.empty())
      error += " (" + limits.maxBytesOption + ")";

    return false;
  }

  total += entry.size * count;
  return true;
}

bool Extractor::copyFile(const std::string &sourcePath, const Entry &entry,
                         std::string &error) {
  std::vector<std::string> components;
  std::string reason;
  Parent parent;
  platform::FileReader reader;

  if (output.exists) {
    error = "internal error: a file is still open";
    return false;
  }

  if (!splitName(sourcePath, components, reason) || components.empty()) {
    error = "internal error: no file to copy";
    return false;
  }

  if (!reserveBytes(entry, 1, error) ||
      !openParent(components, true, parent, error))
    return false;

  if (!parent.dir->openFile(components.back(), reader)) {
    error = "cannot read " + quote(sourcePath) + " again to copy it: " +
            systemError();
    return false;
  }

  if (reader.getSize() != entry.size) {
    error = quote(entry.path) + " is a hard link to " + quote(sourcePath) +
            ", which has another size";
    return false;
  }

  primary = Entry();
  primary.path = sourcePath;
  primary.size = entry.size;
  return copyTo(reader, entry, CLAIM, error);
}

bool Extractor::beginFile(const Entry &entry, bool writeHere,
                          const std::vector<Entry> &more,
                          std::string &error) {
  if (output.exists || comparing || tree) {
    error = tree ? "internal error: threads write the files"
                 : "internal error: a file is still open";
    return false;
  }

  std::vector<Entry> targets;

  if (writeHere)
    targets.push_back(entry);

  targets.insert(targets.end(), more.begin(), more.end());

  if (targets.empty()) {
    error = "internal error: no file to write";
    return false;
  }

  if (!reserveBytes(entry, targets.size(), error))
    return false;

  primary = targets[0];
  primary.size = entry.size;
  copies.assign(targets.begin() + 1, targets.end());

  for (Entry &copy : copies)
    copy.size = entry.size;

  return createFile(primary, CLAIM, error);
}

bool Extractor::canLink(const Entry &source) {
  return !source.hasMode ||
         (source.mode & 0400 & ~platform::getUmask()) != 0;
}

bool Extractor::beginSameFile(const Entry &source, const Entry &entry,
                              std::string &error) {
  if (output.exists || comparing || tree || source.size != entry.size ||
      !canLink(source))
    return beginFile(entry, true, std::vector<Entry>(), error);

  std::vector<std::string> components;
  std::string reason;

  if (!splitName(source.path, components, reason) || components.empty()) {
    error = "internal error: no file to link to";
    return false;
  }

  if (!openSource(components, error))
    return false;

  if (!linkSource.openFile(components.back(), compareReader)) {
    error = "cannot read " + quote(source.path) + " again to compare it: " +
            systemError();
    return false;
  }

  if (compareReader.getSize() != entry.size) {
    compareReader.close();
    return beginFile(entry, true, std::vector<Entry>(), error);
  }

  primary = entry;
  compareSource = source.path;
  fileSize = entry.size;
  compared = 0;
  comparing = true;
  return true;
}

bool Extractor::separateFile(std::string &error) {
  comparing = false;
  copies.clear();

  if (!reserveBytes(primary, 1, error) || !createFile(primary, CLAIM, error))
    return false;

  compareBuffer.resize(CopyPieceSize);

  for (uint64_t offset = 0; offset < compared;) {
    const size_t want = static_cast<size_t>(
        std::min<uint64_t>(compareBuffer.size(), compared - offset));
    size_t count = 0;

    if (!compareReader.read(offset, compareBuffer.data(), want, count) ||
        count != want) {
      error = "cannot read " + quote(compareSource) + " again to copy it";
      removeCurrent(&error);
      return false;
    }

    if (!output.writer.write(compareBuffer.data(), want)) {
      error = "cannot write " + quote(primary.path) + ": " + systemError();
      removeCurrent(&error);
      return false;
    }

    offset += want;
    written += want;
  }

  compareReader.close();
  return true;
}

bool Extractor::write(const uint8_t *data, size_t size, std::string &error) {
  if (comparing) {
    if (size > fileSize - compared) {
      error = quote(primary.path) + " has more data than its size";
      removeCurrent(&error);
      return false;
    }

    compareBuffer.resize(CopyPieceSize);
    size_t same = 0;

    while (same < size) {
      const size_t want = std::min(compareBuffer.size(), size - same);
      size_t count = 0;

      if (!compareReader.read(compared + same, compareBuffer.data(), want,
                              count) ||
          count != want) {
        error = "cannot read " + quote(compareSource) +
                " again to compare it";
        removeCurrent(&error);
        return false;
      }

      if (memcmp(compareBuffer.data(), data + same, want) != 0)
        break;

      same += want;
    }

    if (same == size) {
      compared += size;
      return true;
    }

    // What this piece has in common with the source is written from it.
    if (!separateFile(error))
      return false;
  }

  if (!output.exists) {
    error = "internal error: no file is open";
    return false;
  }

  if (output.writer.getWritten() + size > fileSize) {
    error = quote(primary.path) + " has more data than its size";
    removeCurrent(&error);
    return false;
  }

  if (!output.writer.write(data, size)) {
    error = "cannot write " + quote(primary.path) + ": " + systemError();
    removeCurrent(&error);
    return false;
  }

  written += size;

  if (progress != nullptr)
    progress->update(files, written);

  return true;
}

bool Extractor::finishFile(const Entry &entry, std::string &error) {
  const bool replaced = output.replacing;

  if (hasSpecialBits(entry))
    stripped++;

  if (!output.close(entry, error) ||
      !output.rename(parentDir(), entry, error))
    return false;

  output.exists = false;
  announce(util::escape(entry.path) + (replaced ? " (replaced)" : ""));
  return true;
}

bool Extractor::copyTo(const platform::FileReader &source, const Entry &entry,
                       CheckMode mode, std::string &error) {
  if (!createFile(entry, mode, error))
    return false;

  std::vector<uint8_t> buffer(
      static_cast<size_t>(std::min<uint64_t>(CopyPieceSize, fileSize)));

  for (uint64_t offset = 0; offset < fileSize;) {
    const size_t want = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), fileSize - offset));
    size_t count = 0;

    if (!source.read(offset, buffer.data(), want, count) || count != want) {
      error = "cannot read " + quote(primary.path) + " again to copy it";
      removeCurrent(&error);
      return false;
    }

    if (!output.writer.write(buffer.data(), want)) {
      error = "cannot write " + quote(entry.path) + ": " + systemError();
      removeCurrent(&error);
      return false;
    }

    offset += want;
    written += want;

    if (progress != nullptr)
      progress->update(files, written);
  }

  if (!finishFile(entry, error)) {
    removeCurrent(&error);
    return false;
  }

  return true;
}

bool Extractor::endFile(std::string &error) {
  if (comparing) {
    if (compared != fileSize) {
      error = quote(primary.path) + " has less data than its size";
      removeCurrent(&error);
      return false;
    }

    comparing = false;
    compareReader.close();
    return makeHardLink(compareSource, primary, error);
  }

  if (!output.exists) {
    error = "internal error: no file is open";
    return false;
  }

  if (output.writer.getWritten() != fileSize) {
    error = quote(primary.path) + " has less data than its size";
    removeCurrent(&error);
    return false;
  }

  // The copies read the file again. It is still private (0600), and the
  // descriptor stays valid when the mode is set and the file is renamed.
  platform::FileReader reader;

  if (!copies.empty() && !parentDir().openFile(output.name, reader)) {
    error = "cannot read " + quote(primary.path) + " again to copy it: " +
            systemError();
    removeCurrent(&error);
    return false;
  }

  if (!finishFile(primary, error)) {
    removeCurrent(&error);
    return false;
  }

  const std::vector<Entry> pending(copies);
  copies.clear();

  for (const Entry &copy : pending) {
    if (!copyTo(reader, copy, CLAIM, error))
      return false;
  }

  return true;
}

bool Extractor::writeFile(const Entry &entry,
                          const std::shared_ptr<FileContent> &content,
                          std::string &error) {
  if (tree)
    return settled(placeFile(entry, content, error), error);

  if (!beginFile(entry, true, std::vector<Entry>(), error))
    return false;

  std::vector<uint8_t> buffer(
      static_cast<size_t>(std::min<uint64_t>(CopyPieceSize, entry.size)));

  for (uint64_t offset = 0; offset < entry.size;) {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), entry.size - offset));
    std::string reason;

    if (!content->read(offset, buffer.data(), size, reason)) {
      error = "cannot read " + quote(entry.path) + ": " + reason;
      unreadable = content;
      removeCurrent(&error);
      return false;
    }

    if (!write(buffer.data(), size, error))
      return false;

    offset += size;
  }

  return endFile(error);
}

// Gives the file to the threads. In a directory that existed before, this
// thread creates it.
bool Extractor::placeFile(const Entry &entry,
                          const std::shared_ptr<FileContent> &content,
                          std::string &error) {
  std::vector<std::string> components;
  Parent parent;

  if (!reserveBytes(entry, 1, error) || !check(entry, components, error))
    return false;

  if (components.empty()) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (!findParent(components, true, parent, error))
    return false;

  const std::string path = joinName(components, components.size());
  std::string line = util::escape(entry.path);

  if (parent.node != nullptr) {
    tree->makeFile(*parent.node, path, entry, content, line);
  } else {
    const std::string above = joinName(components, components.size() - 1);
    std::unique_ptr<OutputFile> file(new OutputFile);
    bool replacing = false;

    if (!checkExisting(parent, components.back(), path, Entry::FILE, CLAIM,
                       replacing, error))
      return false;

    if ((!shared || above != sharedPath) &&
        !tree->shareDirectory(*parent.dir, shared)) {
      error = "cannot open " + quote(above) + ": " + systemError();
      return false;
    }

    sharedPath = above;
    tree->waitForFile();

    if (!file->create(*parent.dir, components.back(), path, replacing, error))
      return false;

    if (replacing)
      line += " (replaced)";

    tree->fillFile(shared, std::move(file), path, entry, content, line);
  }

  files++;

  if (hasSpecialBits(entry))
    stripped++;

  return true;
}

// Removes the file that is open. 'error', if given, gets what could not be
// removed.
void Extractor::removeCurrent(std::string *error) {
  comparing = false;
  compareReader.close();
  output.remove(parentDir(), error);
}

bool Extractor::writeLink(const Link &link, std::string &error) {
  std::vector<std::string> components;
  std::string reason;
  Parent parent;
  bool replacing = false;
  std::string line =
      util::escape(link.entry.path) + " -> " + util::escape(link.entry.link);
  splitName(link.path, components, reason);

  if (!findParent(components, true, parent, error))
    return false;

  if (parent.node != nullptr) {
    tree->makeSymlink(*parent.node, link.path, link.entry, line);
    return true;
  }

  if (!checkExisting(parent, components.back(), link.path, Entry::SYMLINK,
                     REUSE, replacing, error) ||
      !writeSymlink(*parent.dir, link.entry, components.back(), link.path,
                    replacing, error))
    return false;

  announce(line + (replacing ? " (replaced)" : ""));
  return true;
}

// Sets the mode and the time of a directory that this run created.
bool Extractor::finishDirectory(const std::string &path,
                                const DirectoryInfo &info,
                                std::string &error) {
  std::vector<std::string> components;
  std::string reason;
  Parent directory;
  splitName(path, components, reason);

  if (!openDirectory(components, components.size(), false, directory, error))
    return false;

  if (directory.dir == nullptr) {
    error = "cannot open " + quote(path) + ": " +
            platform::getErrorMessage(ENOENT);
    return false;
  }

  return setAttributes(*directory.dir, info.attributes(), path, error);
}

bool Extractor::finish(std::string &error) {
  if (output.exists || comparing) {
    error = "internal error: a file is still open";
    return false;
  }

  if (!settle(error))
    return false;

  if (tree)
    written += tree->getWritten();

  for (const HardLink &link : hardLinks) {
    if (!writeHardLink(link, error))
      return settled(false, error);
  }

  hardLinks.clear();
  linkSource.close();

  for (const Link &link : deferred) {
    if (!settled(writeLink(link, error), error))
      return false;
  }

  deferred.clear();

  // Nothing is created any more, which would change the times.
  if (!settle(error))
    return false;

  // Directories with an entry of their own. Those that their owner cannot
  // use afterwards come last, each after those below it.
  std::vector<std::pair<const std::string, DirectoryInfo> *> order;
  std::vector<std::pair<const std::string, DirectoryInfo> *> closed;

  for (std::pair<const std::string, DirectoryInfo> &item : created) {
    if (!item.second.hasEntry)
      continue;

    const unsigned mode = item.second.hasMode ? item.second.mode : 0777;
    ((mode & ~platform::getUmask() & 0700) == 0700 ? order : closed)
        .push_back(&item);
  }

  std::sort(closed.begin(), closed.end(),
            [](const std::pair<const std::string, DirectoryInfo> *a,
               const std::pair<const std::string, DirectoryInfo> *b) {
              return beforeInTree(b->first, a->first);
            });

  for (std::pair<const std::string, DirectoryInfo> *item : order) {
    DirectoryInfo &info = item->second;

    if (!tree) {
      if (!finishDirectory(item->first, info, error))
        return false;

      continue;
    }

    if (info.node == nullptr)
      info.node = tree->addDirectory(item->first);

    tree->setAttributes(*info.node, info.attributes());
  }

  if (!settle(error))
    return false;

  for (const std::pair<const std::string, DirectoryInfo> *item : closed) {
    if (!finishDirectory(item->first, item->second, error))
      return false;
  }

  closeDirectories();
  return checkSelection(error);
}

std::string Extractor::summary() const {
  char text[160];
  snprintf(text, sizeof(text),
           "Extracted %llu files, %llu directories, %llu symbolic links (%s)",
           static_cast<unsigned long long>(files),
           static_cast<unsigned long long>(directories),
           static_cast<unsigned long long>(links),
           util::formatBytes(bytes).c_str());
  std::string result = text;

  if (linked != 0)
    result += ", " + std::to_string(linked) + " hard links";

  if (linkCopies != 0)
    result += ", " + std::to_string(linkCopies) + " hard links as copies";

  return result;
}

std::string Extractor::strippedNote() const {
  if (stripped == 0)
    return std::string();

  return "The setuid, setgid or sticky bits of " + std::to_string(stripped) +
         " entries were not set";
}

} // namespace unpack

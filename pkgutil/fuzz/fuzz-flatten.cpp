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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

// libFuzzer target for "pkgutil --flatten". The input describes a directory
// tree, which the target makes and flattens. The first byte selects:
//
//   1  the package is inside the tree
//   2  a file is where the package goes
//
// Then the entries, each a byte with the kind (modulo 7) and its data. A name
// or a text is its length (a byte) and its bytes.
//
//   0  a file: name, content; with 0x80 the content is repeated to more than
//      the 1 MiB that is read at once
//   1  a directory: name; the entries after it are in it. With 0x80 a chain
//      of up to 64 directories of this name (the number is a byte)
//   2  the end of the directory
//   3  a symbolic link: name, target
//   4  a hard link: name, the number (a byte) of an earlier file
//   5  the mode of the last entry (2 bytes)
//   6  the modification time of the last entry (4 bytes, in 100 s)
//
// What is checked: a package inside the tree is refused and not written.
// --flatten fails exactly for a name or a link target that is not UTF-8 text
// that XML holds and for a tree deeper than the XAR reader takes, and then
// leaves the package alone. Else the
// package has exactly the entries of the tree with their names, contents,
// link targets and matching checksums, nothing from behind a symbolic link,
// and if --expand takes it, its output is the tree again. Everything is in
// $TMPDIR/pkgutil-flatten-<6 characters>, with /tmp if TMPDIR is not set.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <map>
#include <streambuf>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
#include "program/program.h"

namespace {

const size_t MaxEntries = 160;
const size_t MaxDepth = archive::MaxXarDepth + 4;
const size_t BigSize = (1u << 20) + 4096;
const char *const Secret = "a file outside of the tree, not for packages";

// Takes what is written and keeps nothing.
class Discard : public std::streambuf {
protected:
  int_type overflow(int_type c) override { return traits_type::not_eof(c); }

  std::streamsize xsputn(const char *, std::streamsize size) override {
    return size;
  }
};

enum Kind { FILE_ENTRY, DIRECTORY_ENTRY, SYMLINK_ENTRY };

struct Entry {
  Entry() : kind(FILE_ENTRY) {}

  Kind kind;
  std::string content; // of a file, or the target of a link
};

// The entries by their paths below the tree.
typedef std::map<std::string, Entry> Tree;

struct Input {
  Input(const uint8_t *data, size_t size) : data(data), size(size), at(0) {}

  uint8_t byte() { return at < size ? data[at++] : 0; }

  std::string text() {
    const size_t length = byte();
    std::string result;

    for (size_t i = 0; i < length && at < size; ++i)
      result += static_cast<char>(data[at++]);

    return result;
  }

  // A name of one entry; empty if the input has none that can be used.
  std::string name() {
    std::string result = text();

    for (char &c : result) {
      if (c == '/' || c == 0)
        c = '_';
    }

    return result == "." || result == ".." ? std::string() : result;
  }

  const uint8_t *data;
  size_t size;
  size_t at;
};

// Makes the entries of the input below 'root'. Nothing is made through a
// link: a directory is entered only if it was made here.
Tree makeTree(Input &input, const std::string &root) {
  Tree tree;
  std::vector<std::string> directories(1);
  std::vector<std::string> files;
  std::string last;
  platform::FileInfo info;
  int big = 0;

  while (input.at < input.size && tree.size() < MaxEntries) {
    const uint8_t op = input.byte();
    const std::string &below = directories.back();

    switch (op % 7) {
    case 0: {
      const std::string name = input.name();
      std::string content = input.text();

      if ((op & 0x80) && !content.empty() && big++ < 2) {
        while (content.size() < BigSize)
          content += content;
      }

      const std::string path = below + name;

      // Only a new name: writeFile() would follow a link.
      if (name.empty() ||
          platform::getFileInfo(root + "/" + path, false, info) ||
          !util::writeFile(root + "/" + path, util::toBytes(content)))
        break;

      tree[path].content = content;
      files.push_back(path);
      last = path;
      break;
    }
    case 1: {
      const std::string name = input.name();
      int chain = (op & 0x80) ? input.byte() % 64 + 1 : 1;

      while (chain-- > 0) {
        const std::string path = directories.back() + name;

        if (name.empty() || directories.size() > MaxDepth ||
            mkdir((root + "/" + path).c_str(), 0755) != 0)
          break;

        tree[path].kind = DIRECTORY_ENTRY;
        directories.push_back(path + "/");
        last = path;
      }

      break;
    }
    case 2:
      if (directories.size() > 1)
        directories.pop_back();
      break;
    case 3: {
      const std::string name = input.name();
      std::string target = input.text();
      target = target.substr(0, target.find('\0'));
      const std::string path = below + name;

      if (name.empty() || target.empty() ||
          symlink(target.c_str(), (root + "/" + path).c_str()) != 0)
        break;

      tree[path].kind = SYMLINK_ENTRY;
      tree[path].content = target;
      last = path;
      break;
    }
    case 4: {
      const std::string name = input.name();
      const size_t number = input.byte();
      const std::string path = below + name;

      if (name.empty() || files.empty())
        break;

      const std::string first = files[number % files.size()];

      if (link((root + "/" + first).c_str(), (root + "/" + path).c_str()) != 0)
        break;

      tree[path] = tree[first];
      files.push_back(path);
      last = path;
      break;
    }
    case 5: {
      const unsigned mode = input.byte() << 8 | input.byte();

      // The owner keeps the access that the walk and the cleanup need.
      if (!last.empty() && tree[last].kind != SYMLINK_ENTRY)
        chmod((root + "/" + last).c_str(),
              (mode & 07777) |
                  (tree[last].kind == DIRECTORY_ENTRY ? 0700 : 0400));
      break;
    }
    default: {
      uint32_t value = 0;

      for (int i = 0; i < 4; ++i)
        value = value << 8 | input.byte();

      if (last.empty())
        break;

      struct timespec times[2];
      times[0].tv_sec = times[1].tv_sec =
          static_cast<time_t>(static_cast<int32_t>(value)) * 100;
      times[0].tv_nsec = times[1].tv_nsec = 0;
      utimensat(AT_FDCWD, (root + "/" + last).c_str(), times,
                AT_SYMLINK_NOFOLLOW);
      break;
    }
    }
  }

  return tree;
}

// Removes a tree, also with directories that --expand left without
// permissions. Links are removed, never followed.
void removeTree(const std::string &path) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, false, info))
    return;

  if (info.type != platform::FILE_DIRECTORY) {
    platform::removeFile(path);
    return;
  }

  util::setMode(path, 0700);
  std::vector<std::string> names;
  util::listDirectory(path, names);

  for (const std::string &name : names)
    removeTree(util::joinPath(path, name));

  platform::removeDirectory(path);
}

int runTool(const std::vector<std::string> &args) {
  Discard discard;
  std::ostream out(&discard), err(&discard);
  return program::run(args, out, err);
}

bool allowedInXml(const std::string &text) {
  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r')
      return false;
  }

  return util::isUTF8(text) && text.find("\xef\xbf\xbe") == std::string::npos &&
         text.find("\xef\xbf\xbf") == std::string::npos;
}

void checkPackage(const util::Bytes &package, const Tree &tree) {
  const archive::MemorySource source(package.data(), package.size());
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error) ||
      !archive::verifyXarMembers(reader, error) ||
      reader.files().size() != tree.size())
    __builtin_trap();

  for (const archive::XarFile &file : reader.files()) {
    const Tree::const_iterator found = tree.find(file.path);

    if (found == tree.end())
      __builtin_trap();

    const Entry &entry = found->second;

    if (entry.kind == DIRECTORY_ENTRY) {
      if (file.type != "directory")
        __builtin_trap();
    } else if (entry.kind == SYMLINK_ENTRY) {
      if (file.type != "symlink" || file.linkTarget != entry.content)
        __builtin_trap();
    } else {
      const archive::XarFile *holder =
          archive::findStrictLinkData(reader, file, error);

      if ((file.type != "file" && file.type != "hardlink") ||
          holder == nullptr)
        __builtin_trap();

      compress::MemorySink content;

      if ((holder->hasData && !reader.readData(*holder, content, error)) ||
          util::toString(content.bytes) != entry.content)
        __builtin_trap();
    }
  }
}

// Whether the directory has the entries of 'tree' and no others.
void checkExpanded(const std::string &root, const std::string &prefix,
                   const Tree &tree, size_t &count) {
  std::vector<std::string> names;

  if (!util::listDirectory(root + "/" + prefix, names))
    __builtin_trap();

  for (const std::string &name : names) {
    const std::string path = prefix + name;
    const Tree::const_iterator found = tree.find(path);
    platform::FileInfo info;

    if (found == tree.end() ||
        !platform::getFileInfo(root + "/" + path, false, info))
      __builtin_trap();

    const Entry &entry = found->second;
    ++count;

    if (entry.kind == DIRECTORY_ENTRY) {
      if (info.type != platform::FILE_DIRECTORY)
        __builtin_trap();

      util::setMode(root + "/" + path, 0700);
      checkExpanded(root, path + "/", tree, count);
    } else if (entry.kind == SYMLINK_ENTRY) {
      std::string target;

      if (!util::readLink(root + "/" + path, target) ||
          target != entry.content)
        __builtin_trap();
    } else {
      util::Bytes content;
      util::setMode(root + "/" + path, 0600);

      if (!util::readFile(root + "/" + path, content) ||
          util::toString(content) != entry.content)
        __builtin_trap();
    }
  }
}

std::string scratch;

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  const char *tmp = getenv("TMPDIR");
  std::string pattern = (tmp != nullptr && *tmp != 0) ? tmp : "/tmp";
  pattern += "/pkgutil-flatten-XXXXXX";
  std::vector<char> name(pattern.begin(), pattern.end());
  name.push_back(0);

  if (mkdtemp(name.data()) == nullptr) {
    perror("mkdtemp");
    exit(1);
  }

  scratch = name.data();
  return 0;
}

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  Input input(data, size);
  const uint8_t mode = input.byte();
  const std::string root = scratch + "/tree";
  const bool inside = mode & 1;
  const std::string package = (inside ? root : scratch) + "/flattened.pkg";
  const std::string out = scratch + "/out";

  if (mkdir(root.c_str(), 0755) != 0 ||
      !util::writeFile(scratch + "/secret", util::toBytes(Secret)))
    __builtin_trap();

  const Tree tree = makeTree(input, root);
  const bool taken = inside && tree.count("flattened.pkg");

  if ((mode & 2) && !taken &&
      !util::writeFile(package, util::toBytes("old")))
    __builtin_trap();

  // With the package in the tree, the entry of that name stays as it is.
  platform::FileInfo info;
  const bool existed = platform::getFileInfo(package, false, info);
  const int status = runTool({"--flatten", root, package});
  bool allowed = true;

  for (const Tree::value_type &entry : tree) {
    // The separators of the path are one less than its levels.
    const size_t levels =
        1 + std::count(entry.first.begin(), entry.first.end(), '/');
    allowed = allowed && allowedInXml(entry.first) &&
              levels <= archive::MaxXarDepth;

    if (entry.second.kind == SYMLINK_ENTRY)
      allowed = allowed && allowedInXml(entry.second.content);
  }

  util::Bytes written;
  // The input can give an entry the text of the file outside of the tree.
  bool quoted = false;

  for (const Tree::value_type &entry : tree)
    quoted = quoted || entry.first.find(Secret) != std::string::npos ||
             entry.second.content.find(Secret) != std::string::npos;

  if (inside) {
    if (status != 1 ||
        platform::getFileInfo(package, false, info) != existed)
      __builtin_trap();
  } else if (status != 0) {
    if (allowed || platform::getFileInfo(package, false, info) != existed ||
        (existed && (!util::readFile(package, written) ||
                     util::toString(written) != "old")))
      __builtin_trap();
  } else {
    if (!allowed || !util::readFile(package, written) ||
        (!quoted && util::toString(written).find(Secret) != std::string::npos))
      __builtin_trap();

    checkPackage(written, tree);

    // --expand may refuse a tree (links that leave it) and unpacks the
    // archives of "Scripts" members.
    bool scripts = false;

    for (const Tree::value_type &entry : tree)
      scripts = scripts || util::getBaseName(entry.first) == "Scripts";

    if (!scripts && runTool({"--expand", package, out}) == 0) {
      size_t count = 0;
      util::setMode(out, 0700);
      checkExpanded(out, "", tree, count);

      if (count != tree.size())
        __builtin_trap();
    }
  }

  removeTree(root);
  removeTree(out);
  removeTree(scratch + "/flattened.pkg");
  removeTree(scratch + "/secret");
  std::vector<std::string> names;

  // Nothing else is left, such as a temporary file of --flatten.
  if (!util::listDirectory(scratch, names) || !names.empty())
    __builtin_trap();

  return 0;
}

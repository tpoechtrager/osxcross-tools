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

#include "files/flatten.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <utility>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/signing-time.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/package/output.h"
#include "common/formats/package/scripts.h"
#include "common/formats/package/tree.h"
#include "files/attributes.h"
#include "files/components.h"

namespace files {

namespace {

using archive::makeXarElement;

const size_t PieceSize = 1u << 20;
// The values are kept in memory until they are written.
const uint64_t MaxAttributeBytes = 256u << 20;

// An extended attribute of an item, stored in the heap before its data.
struct StoredAttribute {
  std::string name;
  archive::XarStored stored;
  uint64_t offset;
};

// What --flatten adds to an entry of the tree.
struct Item {
  Item()
      : packed(false), inPacked(false), leftOut(false), prepared(false),
        hasData(false), size(0), offset(0) {}

  std::vector<StoredAttribute> attributes;
  bool packed;   // a Scripts directory, written as one cpio.gz member
  bool inPacked; // below such a directory, not a member of its own
  bool leftOut;  // not in the package, with --flatten-full
  bool prepared; // the data is set already
  std::string name; // if it differs from that of the entry
  bool hasData;
  uint64_t size; // of the member
  uint64_t offset;
  std::string sha1;
  std::vector<size_t> children;
};

// Whether a name or a link target can go into the table as it is: UTF-8
// without the characters that XML 1.0 does not allow.
bool isXmlText(const std::string &text) {
  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r')
      return false;
  }

  // U+FFFE and U+FFFF.
  return util::isUTF8(text) && text.find("\xef\xbf\xbe") == std::string::npos &&
         text.find("\xef\xbf\xbf") == std::string::npos;
}

// Whether a directory on the way to 'path' is named "Scripts": then it is in
// the archive of that directory.
bool isInScripts(const std::string &path) {
  const std::string start = "/" + path;
  return start.find("/Scripts/") != std::string::npos;
}

// Whether 'path' is inside a payload directory, which --flatten-full packs
// into a cpio archive.
bool isInPayload(const std::string &path) {
  const std::string start = "/" + path;
  return start.find("/Payload/") != std::string::npos ||
         start.find("/LargeSegmentedPayload/") != std::string::npos;
}

// The refusals of --flatten and --flatten-full, checked while the tree is
// collected.
package::Decision acceptEntry(const package::Entry &entry, bool full,
                              std::string &refusal) {
  const platform::TreeEntry &info = entry.info;
  const std::string name = "'" + package::printablePath(info.path) + "'";
  const size_t level =
      static_cast<size_t>(std::count(info.path.begin(), info.path.end(), '/')) +
      1;

  if (info.type == platform::FILE_OTHER) {
    refusal = name +
              " is a FIFO, socket or device, which --flatten does not store";
    return package::REFUSE;
  }

  if (full && isInPayload(info.path))
    return package::TAKE;

  if (level > archive::MaxXarDepth) {
    refusal = name + " is nested more than " +
              std::to_string(archive::MaxXarDepth) + " levels deep";
    return package::REFUSE;
  }

  if (!isXmlText(entry.name)) {
    refusal = "the name of " + name + " is not UTF-8 text that XML can hold";
    return package::REFUSE;
  }

  const bool inScripts = isInScripts(info.path);

  // A Payload is a member of the package or of one of its components. Its
  // files would be in the package, but not in a payload.
  if (!full && entry.name == "Payload" &&
      info.type == platform::FILE_DIRECTORY && !inScripts && level <= 2) {
    refusal = name + " is a directory, as --expand-full writes it; use "
                     "--flatten-full to pack it";
    return package::REFUSE;
  }

  // As Apple's pkgutil, at any depth. It follows a symbolic link there, which
  // this tool does not.
  if (entry.name == "Scripts" && !inScripts &&
      info.type == platform::FILE_SYMLINK) {
    refusal = name + " is a symbolic link; --flatten does not follow it";
    return package::REFUSE;
  }

  if (info.type == platform::FILE_SYMLINK && !isXmlText(info.link)) {
    refusal = "the target of the symbolic link " + name +
              " is not UTF-8 text that XML can hold";
    return package::REFUSE;
  }

  return package::TAKE;
}

// Whether --expand can open and write a package of these items, as far as the
// paths and the data are concerned; else 'refusal' says why not.
bool isInLimits(const package::Tree &tree, const std::vector<Item> &items,
                std::string &refusal) {
  const uint64_t maxBytes = unpack::Limits().maxBytes;
  uint64_t pathBytes = 0, dataBytes = 0;

  for (size_t i = 1; i < items.size(); ++i) {
    const platform::TreeEntry &info = tree.entries[i].info;

    if (items[i].leftOut)
      continue;

    if (!items[i].inPacked)
      pathBytes += info.path.size() + 1;

    // Each hard link of a file is stored with its data.
    if (info.type == platform::FILE_REGULAR) {
      if (info.size > maxBytes - dataBytes) {
        refusal = "the files have more than the " + std::to_string(maxBytes) +
                  " bytes that --expand writes";
        return false;
      }

      dataBytes += info.size;
    }
  }

  if (pathBytes > archive::MaxXarPathBytes) {
    refusal = "the paths have " + std::to_string(pathBytes) +
              " bytes, more than the " +
              std::to_string(archive::MaxXarPathBytes) + " that can be read";
    return false;
  }

  return true;
}

// What the table says of bytes that are stored as they are.
archive::XarStored storedAs(uint64_t size, const std::string &sha1) {
  return archive::XarStored{size, size, "application/octet-stream", sha1, sha1};
}

std::string sha1Of(const std::vector<uint8_t> &data) {
  const util::Bytes digest = crypto::hash(crypto::SHA1, data);
  return util::toHex(digest.data(), digest.size());
}

// The attributes of the file or link 'path', as Apple's pkgutil stores them,
// with their place in the heap of 'writer'. 'total' counts their bytes.
void readAttributes(const std::string &path, Item &item,
                    archive::XarWriter &writer, uint64_t &total,
                    AttributeFailures &failures) {
  std::vector<std::string> names;

  if (!platform::listAttributes(path, names)) {
    // A file system without attributes has none to lose.
    if (errno != ENOTSUP && errno != EOPNOTSUPP)
      failures.add(path, "*", platform::getErrorMessage(errno));

    return;
  }

  for (const std::string &name : names) {
    std::vector<uint8_t> data;

    if (!platform::readEntryAttribute(path, name, data)) {
      failures.add(path, name, platform::getErrorMessage(errno));
      continue;
    }

    if (!isXmlText(name) || data.size() > MaxAttributeBytes - total) {
      failures.add(path, name, "the package cannot hold it");
      continue;
    }

    StoredAttribute attribute;
    attribute.name = name;
    attribute.stored = storedAs(data.size(), sha1Of(data));
    total += data.size();
    attribute.offset = writer.addData(std::move(data));
    item.attributes.push_back(attribute);
  }
}

// The SHA-1 of the bytes of the file 'index' and their number.
bool hashFile(const package::Tree &tree, size_t index, std::string &sha1,
              uint64_t &size) {
  platform::FileReader reader;

  if (!package::openEntry(tree, index, reader))
    return false;

  std::vector<uint8_t> buffer(PieceSize);
  std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(crypto::SHA1);
  size = 0;

  for (;;) {
    size_t count = 0;

    if (!reader.read(size, buffer.data(), buffer.size(), count))
      return false;

    hasher->update(buffer.data(), count);
    size += count;

    if (count < buffer.size())
      break;
  }

  uint8_t digest[20];
  hasher->finish(digest);
  sha1 = util::toHex(digest, sizeof(digest));
  return true;
}

// The bytes of the file 'path' below 'root', read again and checked against
// 'sha1': a file that changed since then does not match its checksum in the
// table.
bool copyFile(const std::string &root, const std::string &path, uint64_t size,
              const std::string &sha1, compress::Sink &output,
              std::string &error) {
  platform::FileReader reader;
  error = "cannot read '" + package::printablePath(path) + "'";

  if (!platform::openFileBelow(root, path, reader))
    return false;

  std::vector<uint8_t> buffer(PieceSize);
  std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(crypto::SHA1);

  for (uint64_t done = 0; done < size;) {
    const size_t want =
        static_cast<size_t>(std::min<uint64_t>(buffer.size(), size - done));
    size_t count = 0;

    if (!reader.read(done, buffer.data(), want, count) || count != want)
      return false;

    hasher->update(buffer.data(), count);

    if (!output.write(buffer.data(), count))
      return false;

    done += count;
  }

  uint8_t digest[20];
  hasher->finish(digest);
  return util::toHex(digest, sizeof(digest)) == sha1;
}

// Whether each file is still the one that was hashed and has its size. The
// checksum of the copy does not see appended bytes, and empty files are not
// read again.
bool keptSizes(const package::Tree &tree, const std::vector<Item> &items) {
  for (size_t index = 1; index < items.size(); ++index) {
    const platform::TreeEntry &entry = tree.entries[index].info;
    platform::FileInfo info;

    if (items[index].inPacked || items[index].packed ||
        entry.type != platform::FILE_REGULAR)
      continue;

    if (!platform::getFileInfoBelow(tree.root, entry.path, info) ||
        info.size != items[index].size || info.device != entry.device ||
        info.file != entry.file)
      return false;
  }

  return true;
}

// The <file> element of the item 'index', with those of its entries, which
// are moved out of 'built': a copy at each level would multiply the memory by
// the depth of the tree.
xml::Element makeFileEntry(const package::Tree &tree, const Item &item,
                           size_t index, std::vector<xml::Element> &built) {
  const platform::TreeEntry &info = tree.entries[index].info;
  xml::Element file = makeXarElement("file");
  file.attributes.push_back({"id", std::to_string(index)});

  for (size_t k = 0; k < item.attributes.size(); ++k) {
    const StoredAttribute &attribute = item.attributes[k];
    xml::Element ea =
        archive::makeXarData("ea", attribute.stored, attribute.offset);
    ea.attributes.push_back({"id", std::to_string(k)});
    ea.children.insert(ea.children.begin(),
                       makeXarElement("name", attribute.name));
    file.children.push_back(std::move(ea));
  }

  if (item.hasData)
    file.children.push_back(archive::makeXarData(
        "data", storedAs(item.size, item.sha1), item.offset));

  // Toward zero, as before 1970 a fraction of a second is rounded up.
  const int64_t seconds =
      info.modificationTime +
      (info.modificationTime < 0 && info.nanoseconds != 0 ? 1 : 0);
  file.children.push_back(
      makeXarElement("mtime", archive::formatXarTime(seconds) + "Z"));
  char mode[16];
  snprintf(mode, sizeof(mode), "%04o", item.packed ? 0644u : info.mode);
  file.children.push_back(makeXarElement("mode", mode));
  file.children.push_back(
      makeXarElement("deviceno", std::to_string(info.device)));
  file.children.push_back(makeXarElement("inode", std::to_string(info.file)));

  if (item.packed) {
    file.children.push_back(makeXarElement("type", "file"));
  } else if (info.type == platform::FILE_SYMLINK) {
    file.children.push_back(makeXarElement("link", info.link));
    file.children.push_back(makeXarElement("type", "symlink"));
  } else if (info.type == platform::FILE_DIRECTORY) {
    file.children.push_back(makeXarElement("type", "directory"));
  } else {
    file.children.push_back(makeXarElement("type", "file"));
  }

  file.children.push_back(makeXarElement(
      "name", item.name.empty() ? tree.entries[index].name : item.name));

  // The entries come last to first, as in Apple's packages.
  for (size_t k = item.packed ? 0 : item.children.size(); k-- > 0;)
    file.children.push_back(std::move(built[item.children[k]]));

  return file;
}

// Puts the members of 'plan' into the items and takes out what it leaves out
// and the files of the payloads.
void applyPlan(const ComponentPlan &plan, int64_t time, package::Tree &tree,
               std::vector<Item> &items, archive::XarWriter &writer) {
  std::vector<bool> gone(items.size(), false), below(items.size(), false);

  for (size_t index : plan.leftOut)
    gone[index] = true;

  for (const ComponentMember &member : plan.members)
    if (member.index != package::NoParent)
      below[member.index] = true;

  for (size_t i = 1; i < items.size(); ++i) {
    const size_t parent = tree.entries[i].parent;

    if (gone[parent] || below[parent])
      gone[i] = true;

    if (gone[i]) {
      items[i].leftOut = items[i].inPacked = true;
      items[i].packed = false;
    }
  }

  for (size_t index : plan.leftOut) {
    std::vector<size_t> &siblings = items[tree.entries[index].parent].children;
    siblings.erase(std::remove(siblings.begin(), siblings.end(), index),
                   siblings.end());
  }

  for (const ComponentMember &member : plan.members) {
    size_t index = member.index;

    if (index == package::NoParent) {
      package::Entry entry;
      entry.parent = member.component;
      entry.name = member.name;
      entry.info.path = member.name;
      entry.info.type = platform::FILE_REGULAR;
      entry.info.mode = 0644;
      entry.info.modificationTime = time;
      index = items.size();
      tree.entries.push_back(entry);
      items.push_back(Item());
      std::vector<size_t> &siblings = items[member.component].children;
      siblings.insert(siblings.begin(), index);
    }

    Item &item = items[index];
    item.packed = item.prepared = item.hasData = true;
    item.inPacked = false;
    item.name = member.name;

    if (member.staged) {
      const std::shared_ptr<const package::StagedFile> staged = member.staged;
      item.size = staged->size();
      item.sha1 = staged->sha1();
      item.offset = writer.addData(
          item.size, [staged](compress::Sink &output, std::string &error) {
            return staged->copyTo(output, error);
          });
    } else {
      item.size = member.bytes->size();
      item.sha1 = sha1Of(*member.bytes);
      item.offset = writer.addData(*member.bytes);
    }
  }
}

} // unnamed namespace

bool isInTree(const std::string &path, const std::string &root) {
  // A root of a file system ends with the separator already.
  const std::string prefix =
      !root.empty() && root.back() == '/' ? root : root + "/";
  return path == root || path.compare(0, prefix.size(), prefix) == 0;
}

int flattenDirectory(const std::string &directory, const std::string &package,
                     bool full, std::ostream &, std::ostream &err) {
  const std::string fail = "Could not open package for creation: " + package;
  const std::string root = platform::normalizePath(directory);
  platform::FileInfo info;

  // Opening the directory refuses a link, which the walk would follow.
  platform::Directory top;

  if (!platform::getFileInfo(root, true, info) ||
      info.type != platform::FILE_DIRECTORY || !top.openRoot(root)) {
    err << "Could not open directory: " << directory << "\n";
    return 1;
  }

  // The package must not be inside the tree (it would be part of it).
  const std::string realRoot = util::getRealPath(root);
  const std::string realOut = util::joinPath(
      util::getRealPath(util::getDirName(platform::normalizePath(package))),
      util::getBaseName(package));

  if (isInTree(realOut, realRoot)) {
    err << fail << "\n";
    return 1;
  }

  int64_t creationTime = 0;
  std::string timeError;

  if (!util::getSigningTime(creationTime, timeError)) {
    err << "pkgutil: " << timeError << "\n";
    return 1;
  }

  // Declared first: the temporary files of the payloads are gone before the
  // signals that were held back end the program.
  std::unique_ptr<platform::SignalBlock> block;
  package::Tree tree;
  package::TreeRules rules;
  rules.accept = [full](const package::Tree &, const package::Entry &entry,
                        std::string &reason) {
    return acceptEntry(entry, full, reason);
  };
  std::string refusal, error;
  std::vector<Item> items;

  if (package::collectTree(root, rules, tree, refusal, error)) {
    items.resize(tree.entries.size());

    for (size_t i = 1; i < items.size(); ++i) {
      const package::Entry &entry = tree.entries[i];
      items[i].inPacked = isInScripts(entry.info.path);
      items[i].packed = !items[i].inPacked && entry.name == "Scripts" &&
                        entry.info.type == platform::FILE_DIRECTORY;
      items[entry.parent].children.push_back(i);
    }
  }

  if (items.empty() || !isInLimits(tree, items, refusal)) {
    if (!refusal.empty())
      err << "pkgutil: " << refusal << "\n";
    else
      err << "Could not open directory: " << directory << "\n";

    return 1;
  }

  archive::XarWriter writer;

  if (full) {
    block.reset(new platform::SignalBlock());
    ComponentPlan plan;

    if (!planComponents(tree, creationTime,
                        util::getDirName(platform::normalizePath(package)),
                        *block, plan, error)) {
      err << "pkgutil: " << error << "\n";
      return 1;
    }

    applyPlan(plan, creationTime, tree, items, writer);

    for (const std::string &warning : plan.warnings)
      err << "pkgutil: warning: " << warning << "\n";
  }

  // The first pass: the checksums and sizes of the file data.
  uint64_t attributeBytes = 0;
  AttributeFailures failures;

  for (size_t index = 1; index < items.size(); ++index) {
    Item &item = items[index];
    const platform::TreeEntry &entry = tree.entries[index].info;

    if (item.inPacked || item.prepared)
      continue;

    // Apple's pkgutil stores none for a directory, nor inside of a Scripts
    // archive.
    if (!item.packed && entry.type != platform::FILE_DIRECTORY)
      readAttributes(root + "/" + entry.path, item, writer, attributeBytes,
                     failures);

    if (item.packed) {
      std::vector<uint8_t> packed;

      if (!package::packScripts(tree, index, packed, error)) {
        err << "pkgutil: " << error << "\n";
        return 1;
      }

      item.sha1 = sha1Of(packed);
      item.size = packed.size();
      item.hasData = true;
      item.offset = writer.addData(std::move(packed));
      continue;
    }

    if (entry.type != platform::FILE_REGULAR)
      continue;

    if (!hashFile(tree, index, item.sha1, item.size)) {
      err << "Could not open directory: " << directory << "\n";
      return 1;
    }

    item.hasData = item.size > 0;

    if (item.hasData) {
      const std::string path = entry.path, sha1 = item.sha1;
      const uint64_t size = item.size;
      item.offset = writer.addData(
          size, [root, path, size, sha1](compress::Sink &output,
                                         std::string &message) {
            return copyFile(root, path, size, sha1, output, message);
          });
    }
  }

  // The table: the elements of the items below their directories.
  std::vector<xml::Element> built(items.size());

  for (size_t i = items.size(); i-- > 1;) {
    if (!items[i].inPacked)
      built[i] = makeFileEntry(tree, items[i], i, built);
  }

  xml::Element toc = makeXarElement("toc");

  for (size_t i = items.size(); i-- > 1;) {
    if (tree.entries[i].parent == 0 && !items[i].leftOut)
      toc.children.push_back(std::move(built[i]));
  }

  xml::Element rootElement = makeXarElement("xar");
  rootElement.children.push_back(std::move(toc));

  if (!writer.prepare(std::move(rootElement),
                      archive::formatXarTime(creationTime) + "Z", error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  package::PackageOutput output(package, {});

  if (!writer.write(output, error) || !keptSizes(tree, items) ||
      !output.commit(error)) {
    err << fail << "\n";
    return 1;
  }

  failures.warn("not all extended attributes could be read and stored", err);
  return 0;
}

} // namespace files

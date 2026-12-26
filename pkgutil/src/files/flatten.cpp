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
#include <map>
#include <memory>
#include <utility>

#include "common/base/platform/attributes.h"
#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "common/base/util/signing-time.h"
#include "common/base/util/text.h"
#include "common/base/xml/writer.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/cpio-writer.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/output-sink.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/extract/extractor.h"
#include "files/attributes.h"

namespace files {

namespace {

const uint64_t MaxEntries = 10000000;
const size_t PieceSize = 1u << 20;
// Apple's pkgutil reads only one gzip member of a Scripts archive, which is
// compressed in one piece in memory.
const uint64_t MaxScriptsBytes = 1u << 30;
// The values are kept in memory until they are written.
const uint64_t MaxAttributeBytes = 256u << 20;

// An extended attribute of an item, stored in the heap before its data.
struct StoredAttribute {
  std::string name;
  std::vector<uint8_t> data;
  std::string sha1;
  uint64_t offset;
};

struct Item {
  Item()
      : parent(SIZE_MAX), id(0), packed(false), inPacked(false), hasData(false),
        offset(0) {}

  size_t parent; // the index of the directory, SIZE_MAX for the top
  std::string name;
  platform::FileInfo info;
  std::string link;
  std::vector<StoredAttribute> attributes;
  int id;
  bool packed;   // a Scripts directory, written as one cpio.gz member
  bool inPacked; // below such a directory, not a member of its own
  bool hasData;
  uint64_t offset;
  std::string sha1;
  std::vector<uint8_t> packedData; // of a packed directory
  std::vector<size_t> children;
};

// The names from the top directory to 'item'.
std::vector<std::string> partsOf(const std::vector<Item> &items,
                                 const Item &item) {
  std::vector<std::string> parts(1, item.name);

  for (size_t i = item.parent; i != SIZE_MAX; i = items[i].parent)
    parts.push_back(items[i].name);

  std::reverse(parts.begin(), parts.end());
  return parts;
}

// Reads a file through the directories on its path, so that no link is
// followed.
bool openThrough(const std::string &root, const std::vector<std::string> &parts,
                 platform::Directory &holder, platform::FileReader &reader) {
  platform::Directory current, next;

  if (!current.openRoot(root))
    return false;

  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    if (!current.openChild(parts[i], next))
      return false;

    current.swap(next);
  }

  holder.swap(current);
  return holder.openFile(parts.back(), reader);
}

std::string formatSeconds(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02dT%02d:%02d:%02dZ",
           static_cast<long long>(time.year), time.month, time.day,
           time.hour, time.minute, time.second);
  return buffer;
}

std::string formatTime(int64_t nanoseconds) {
  return formatSeconds(nanoseconds / 1000000000);
}

xml::Element element(const std::string &name, const std::string &text = "") {
  xml::Element result;
  result.name = name;
  result.text = text;
  return result;
}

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

// The attributes of the file or link 'path', as Apple's pkgutil stores them,
// with their place in the heap from 'heap' on. 'total' counts their bytes.
void readAttributes(const std::string &path, Item &item, uint64_t &heap,
                    uint64_t &total, AttributeFailures &failures) {
  std::vector<std::string> names;

  if (!platform::listAttributes(path, names)) {
    // A file system without attributes has none to lose.
    if (errno != ENOTSUP && errno != EOPNOTSUPP)
      failures.add(path, "*", platform::getErrorMessage(errno));

    return;
  }

  for (const std::string &name : names) {
    StoredAttribute attribute;
    attribute.name = name;

    if (!platform::readEntryAttribute(path, name, attribute.data)) {
      failures.add(path, name, platform::getErrorMessage(errno));
      continue;
    }

    if (!isXmlText(name) ||
        attribute.data.size() > MaxAttributeBytes - total) {
      failures.add(path, name, "the package cannot hold it");
      continue;
    }

    const util::Bytes digest = crypto::hash(crypto::SHA1, attribute.data);
    attribute.sha1 = util::toHex(digest.data(), digest.size());
    attribute.offset = heap;
    heap += attribute.data.size();
    total += attribute.data.size();
    item.attributes.push_back(attribute);
  }
}

// An <ea> or <data> element of a value that is stored as it is.
xml::Element stored(const std::string &tag, uint64_t size, uint64_t offset,
                    const std::string &sha1) {
  xml::Element data = element(tag);
  data.children.push_back(element("length", std::to_string(size)));
  data.children.push_back(element("offset", std::to_string(offset)));
  data.children.push_back(element("size", std::to_string(size)));
  xml::Element encoding = element("encoding");
  encoding.attributes.push_back({"style", "application/octet-stream"});
  data.children.push_back(encoding);
  xml::Element extracted = element("extracted-checksum", sha1);
  extracted.attributes.push_back({"style", "sha1"});
  data.children.push_back(extracted);
  xml::Element archived = element("archived-checksum", sha1);
  archived.attributes.push_back({"style", "sha1"});
  data.children.push_back(archived);
  return data;
}

// The path below the top directory for a message, on one line and in ASCII:
// bytes of 0x80 and above are written as \xNN like the control characters.
std::string printablePath(const std::vector<std::string> &parts) {
  static const char Digits[] = "0123456789abcdef";
  std::string path, out;

  for (const std::string &part : parts)
    path += (path.empty() ? "" : "/") + part;

  for (char c : util::escape(path)) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (byte < 0x80)
      out += c;
    else
      out += std::string("\\x") + Digits[byte >> 4] + Digits[byte & 15];
  }

  return out;
}

// Walks the directory 'dir', which is the item 'parent', and adds its entries
// at the level 'level' of the package, in the order of their names. 'refusal'
// is set for an entry that cannot go into a package, and the walk fails.
bool walk(platform::Directory &dir, size_t parent, unsigned level,
          std::vector<Item> &items, std::string &refusal, std::string &error) {
  std::vector<std::string> names;

  if (!dir.listNames(names, 1ull << 30)) {
    error = "cannot read a directory";
    return false;
  }

  for (const std::string &name : names) {
    if (items.size() >= MaxEntries) {
      error = "too many entries";
      return false;
    }

    Item item;
    item.parent = parent;
    item.name = name;
    item.id = static_cast<int>(items.size() + 1);
    item.inPacked = parent != SIZE_MAX &&
                    (items[parent].packed || items[parent].inPacked);

    if (level > archive::MaxXarDepth) {
      refusal = "'" + printablePath(partsOf(items, item)) +
                "' is nested more than " +
                std::to_string(archive::MaxXarDepth) + " levels deep";
      return false;
    }

    if (!isXmlText(name)) {
      refusal = "the name of '" + printablePath(partsOf(items, item)) +
                "' is not UTF-8 text that XML can hold";
      return false;
    }

    if (!dir.getInfo(name, item.info)) {
      error = "cannot examine '" + name + "'";
      return false;
    }

    // A Payload is a member of the package or of one of its components. Its
    // files would be in the package, but not in a payload.
    if (name == "Payload" && item.info.type == platform::FILE_DIRECTORY &&
        !item.inPacked &&
        (parent == SIZE_MAX || items[parent].parent == SIZE_MAX)) {
      refusal = "'" + printablePath(partsOf(items, item)) +
                "' is a directory, as --expand-full writes it; use --expand "
                "to get a payload that --flatten can pack";
      return false;
    }

    // As Apple's pkgutil, at any depth. It follows a symbolic link there,
    // which this tool does not.
    if (name == "Scripts" && !item.inPacked) {
      if (item.info.type == platform::FILE_SYMLINK) {
        refusal = "'" + printablePath(partsOf(items, item)) +
                  "' is a symbolic link; --flatten does not follow it";
        return false;
      }

      item.packed = item.info.type == platform::FILE_DIRECTORY;
    }

    items.push_back(item);
    const size_t index = items.size() - 1;

    if (parent != SIZE_MAX)
      items[parent].children.push_back(index);

    if (items[index].info.type == platform::FILE_DIRECTORY) {
      platform::Directory child;

      if (!dir.openChild(name, child) ||
          !walk(child, index, level + 1, items, refusal, error)) {
        if (error.empty())
          error = "cannot open '" + name + "'";

        return false;
      }
    } else if (items[index].info.type == platform::FILE_SYMLINK) {
      if (!dir.readSymlink(name, items[index].link)) {
        error = "cannot read the symbolic link '" + name + "'";
        return false;
      }

      if (!isXmlText(items[index].link)) {
        refusal = "the target of the symbolic link '" +
                  printablePath(partsOf(items, item)) +
                  "' is not UTF-8 text that XML can hold";
        return false;
      }
    } else if (items[index].info.type != platform::FILE_REGULAR) {
      refusal = "'" + printablePath(partsOf(items, item)) +
                "' is a FIFO, socket or device, which --flatten does not store";
      return false;
    }
  }

  return true;
}

// Whether --expand can open and write a package of these items, as far as the
// paths and the data are concerned; else 'refusal' says why not.
bool isInLimits(const std::vector<Item> &items, std::string &refusal) {
  const uint64_t maxBytes = unpack::Limits().maxBytes;
  std::vector<uint64_t> lengths(items.size());
  uint64_t pathBytes = 0, dataBytes = 0;

  // A directory comes before what is in it.
  for (size_t i = 0; i < items.size(); ++i) {
    const Item &item = items[i];
    lengths[i] = item.name.size() + 1 +
                 (item.parent != SIZE_MAX ? lengths[item.parent] : 0);

    if (!item.inPacked)
      pathBytes += lengths[i];

    // Each hard link of a file is stored with its data.
    if (item.info.type == platform::FILE_REGULAR) {
      if (item.info.size > maxBytes - dataBytes) {
        refusal = "the files have more than the " + std::to_string(maxBytes) +
                  " bytes that --expand writes";
        return false;
      }

      dataBytes += item.info.size;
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

typedef std::pair<uint64_t, uint64_t> FileKey;

// The items below 'index', each directory before what is in it.
void listBelow(const std::vector<Item> &items, size_t index,
               std::vector<size_t> &below) {
  for (size_t child : items[index].children) {
    below.push_back(child);
    listBelow(items, child, below);
  }
}

// Makes the member of the Scripts directory 'index' as Apple's pkgutil does:
// a gzip compressed odc archive of "." and "./...", in one gzip member. The
// owner is 0:0, so that the same tree gives the same bytes for every user; the
// times are those of the files. Hard links have the same inode and the data
// each.
bool packScripts(const std::string &root, const std::vector<Item> &items,
                 size_t index, std::vector<uint8_t> &buffer,
                 std::vector<uint8_t> &packed, std::string &error) {
  std::vector<size_t> below(1, index);
  listBelow(items, index, below);
  std::map<FileKey, uint32_t> links;

  uint64_t bytes = 0;

  for (size_t i : below) {
    const platform::FileInfo &info = items[i].info;

    if (info.type != platform::FILE_REGULAR)
      continue;

    ++links[FileKey(info.device, info.file)];

    if (info.size > MaxScriptsBytes - bytes) {
      error = "'" + printablePath(partsOf(items, items[index])) +
              "' has more than " + std::to_string(MaxScriptsBytes) +
              " bytes of files";
      return false;
    }

    bytes += info.size;
  }

  compress::MemorySink plain;
  archive::CpioWriter cpio(plain);
  std::map<FileKey, uint64_t> inodes;
  uint64_t nextInode = 0;
  const size_t skip = partsOf(items, items[index]).size();

  for (size_t i : below) {
    const Item &item = items[i];
    const std::vector<std::string> parts = partsOf(items, item);
    archive::CpioEntry entry;
    entry.name = ".";

    for (size_t k = skip; k < parts.size(); ++k)
      entry.name += "/" + parts[k];

    entry.mtime = static_cast<uint64_t>(
        std::max<int64_t>(item.info.modificationTime / 1000000000, 0));
    entry.nlink = 1;
    entry.ino = nextInode;

    if (item.info.type == platform::FILE_DIRECTORY) {
      entry.mode = 040000 | (item.info.mode & 07777);
      entry.nlink = static_cast<uint32_t>(item.children.size() + 2);
    } else if (item.info.type == platform::FILE_SYMLINK) {
      entry.mode = 0120755;
      entry.size = item.link.size();
    } else {
      entry.mode = 0100000 | (item.info.mode & 07777);
      entry.size = item.info.size;
      const FileKey key(item.info.device, item.info.file);
      entry.nlink = links[key];

      if (entry.nlink > 1) {
        const std::map<FileKey, uint64_t>::iterator found = inodes.find(key);

        if (found != inodes.end())
          entry.ino = found->second;
        else
          inodes[key] = entry.ino;
      }
    }

    if (entry.ino == nextInode)
      ++nextInode;

    if (!cpio.addEntry(entry, error))
      return false;

    if (item.info.type == platform::FILE_SYMLINK) {
      if (!cpio.writeData(
              reinterpret_cast<const uint8_t *>(item.link.data()),
              item.link.size(), error))
        return false;
    } else if (item.info.type == platform::FILE_REGULAR) {
      platform::Directory holder;
      platform::FileReader reader;

      if (!openThrough(root, parts, holder, reader)) {
        error = "cannot read '" + printablePath(parts) + "'";
        return false;
      }

      for (uint64_t done = 0; done < entry.size;) {
        const size_t want = static_cast<size_t>(
            std::min<uint64_t>(buffer.size(), entry.size - done));
        size_t count = 0;

        if (!reader.read(done, buffer.data(), want, count) || count != want) {
          error = "cannot read '" + printablePath(parts) + "'";
          return false;
        }

        if (!cpio.writeData(buffer.data(), count, error))
          return false;

        done += count;
      }
    }
  }

  return cpio.finish(error) &&
         compress::encodeGzipBlock(compress::GzipDefaultLevel,
                                   plain.bytes.data(), plain.bytes.size(),
                                   packed, error);
}

} // unnamed namespace

bool isInTree(const std::string &path, const std::string &root) {
  // A root of a file system ends with the separator already.
  const std::string prefix =
      !root.empty() && root.back() == '/' ? root : root + "/";
  return path == root || path.compare(0, prefix.size(), prefix) == 0;
}

int flattenDirectory(const std::string &directory, const std::string &package,
                     std::ostream &, std::ostream &err) {
  const std::string fail = "Could not open package for creation: " + package;
  const std::string root = platform::normalizePath(directory);
  platform::FileInfo info;

  if (!platform::getFileInfo(root, true, info) ||
      info.type != platform::FILE_DIRECTORY) {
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

  platform::Directory top;
  std::vector<Item> items;
  std::string refusal, error;

  if (!top.openRoot(root) ||
      !walk(top, SIZE_MAX, 1, items, refusal, error) ||
      !isInLimits(items, refusal)) {
    if (!refusal.empty())
      err << "pkgutil: " << refusal << "\n";
    else
      err << "Could not open directory: " << directory << "\n";

    return 1;
  }

  // The first pass: the checksums and sizes of the file data.
  std::vector<uint8_t> buffer(PieceSize);
  uint64_t heap = 20; // the checksum of the table comes first
  uint64_t attributeBytes = 0;
  AttributeFailures failures;

  for (size_t index = 0; index < items.size(); ++index) {
    Item &item = items[index];

    if (item.inPacked)
      continue;

    // Apple's pkgutil stores none for a directory, nor inside of a Scripts
    // archive.
    if (!item.packed && item.info.type != platform::FILE_DIRECTORY) {
      std::string path = root;

      for (const std::string &part : partsOf(items, item))
        path += "/" + part;

      readAttributes(path, item, heap, attributeBytes, failures);
    }

    if (item.packed) {
      if (!packScripts(root, items, index, buffer, item.packedData, error)) {
        err << "pkgutil: " << error << "\n";
        return 1;
      }

      const util::Bytes digest = crypto::hash(crypto::SHA1, item.packedData);
      item.sha1 = util::toHex(digest.data(), digest.size());
      item.info.size = item.packedData.size();
      item.hasData = true;
      item.offset = heap;
      heap += item.info.size;
      continue;
    }

    if (item.info.type != platform::FILE_REGULAR)
      continue;

    platform::Directory holder;
    platform::FileReader reader;

    if (!openThrough(root, partsOf(items, item), holder, reader)) {
      err << "Could not open directory: " << directory << "\n";
      return 1;
    }

    std::unique_ptr<crypto::Hasher> hasher =
        crypto::getBackend().createHasher(crypto::SHA1);
    uint64_t size = 0;

    for (;;) {
      size_t count = 0;

      if (!reader.read(size, buffer.data(), buffer.size(), count)) {
        err << "Could not open directory: " << directory << "\n";
        return 1;
      }

      hasher->update(buffer.data(), count);
      size += count;

      if (count < buffer.size())
        break;
    }

    uint8_t digest[20];
    hasher->finish(digest);
    item.sha1 = util::toHex(digest, sizeof(digest));
    item.info.size = size;
    item.hasData = size > 0;

    if (item.hasData) {
      item.offset = heap;
      heap += size;
    }
  }

  // The table: the elements of the items below their directories.
  std::vector<xml::Element> built(items.size());

  // They are moved: a copy at each level would multiply the memory by the
  // depth of the tree.
  for (size_t i = items.size(); i-- > 0;) {
    const Item &item = items[i];

    if (item.inPacked)
      continue;

    xml::Element file = element("file");
    file.attributes.push_back({"id", std::to_string(item.id)});

    for (size_t k = 0; k < item.attributes.size(); ++k) {
      const StoredAttribute &attribute = item.attributes[k];
      xml::Element ea = stored("ea", attribute.data.size(), attribute.offset,
                               attribute.sha1);
      ea.attributes.push_back({"id", std::to_string(k)});
      ea.children.insert(ea.children.begin(), element("name", attribute.name));
      file.children.push_back(std::move(ea));
    }

    if (item.hasData)
      file.children.push_back(
          stored("data", item.info.size, item.offset, item.sha1));

    const int64_t mtime = item.info.modificationTime;
    file.children.push_back(element("mtime", formatTime(mtime)));
    char mode[16];
    snprintf(mode, sizeof(mode), "%04o",
             item.packed ? 0644u : item.info.mode & 07777);
    file.children.push_back(element("mode", mode));
    file.children.push_back(
        element("deviceno", std::to_string(item.info.device)));
    file.children.push_back(element("inode", std::to_string(item.info.file)));

    if (item.packed) {
      file.children.push_back(element("type", "file"));
    } else if (item.info.type == platform::FILE_SYMLINK) {
      file.children.push_back(element("link", item.link));
      file.children.push_back(element("type", "symlink"));
    } else if (item.info.type == platform::FILE_DIRECTORY) {
      file.children.push_back(element("type", "directory"));
    } else {
      file.children.push_back(element("type", "file"));
    }

    file.children.push_back(element("name", item.name));

    // The entries come last to first, as in Apple's packages.
    for (size_t k = item.packed ? 0 : item.children.size(); k-- > 0;)
      file.children.push_back(std::move(built[item.children[k]]));

    built[i] = std::move(file);
  }

  xml::Element toc = element("toc");
  toc.children.push_back(
      element("creation-time", formatSeconds(creationTime)));
  xml::Element checksum = element("checksum");
  checksum.attributes.push_back({"style", "sha1"});
  checksum.children.push_back(element("offset", "0"));
  checksum.children.push_back(element("size", "20"));
  toc.children.push_back(checksum);

  for (size_t i = items.size(); i-- > 0;) {
    if (items[i].parent == SIZE_MAX)
      toc.children.push_back(std::move(built[i]));
  }

  xml::Element rootElement = element("xar");
  rootElement.children.push_back(std::move(toc));
  std::string text;

  if (!xml::write(rootElement, xml::WriteSettings(), text, error)) {
    err << "Could not open directory: " << directory << "\n";
    return 1;
  }

  if (text.size() > archive::MaxXarTocSize) {
    err << "pkgutil: the table of contents of the package would have "
        << text.size() << " bytes, more than the " << archive::MaxXarTocSize
        << " that can be read\n";
    return 1;
  }

  std::vector<uint8_t> compressed;

  if (!compress::encodeZlib(9, reinterpret_cast<const uint8_t *>(text.data()),
                            text.size(), compressed, error)) {
    err << fail << "\n";
    return 1;
  }

  const util::Bytes digest = crypto::hash(crypto::SHA1, compressed);
  util::OutputFile output;
  std::vector<std::pair<uint64_t, uint64_t> > none;

  if (!output.open(platform::normalizePath(package), /*overwrite=*/true, none,
                   error)) {
    err << fail << "\n";
    return 1;
  }

  std::string head("xar!\0\x1c\0\1", 8);

  for (uint64_t value : {static_cast<uint64_t>(compressed.size()),
                         static_cast<uint64_t>(text.size())}) {
    for (int shift = 56; shift >= 0; shift -= 8)
      head += static_cast<char>((value >> shift) & 0xff);
  }

  head += std::string("\0\0\0\1", 4); // SHA-1
  compress::OutputFileSink sink(output);
  bool ok = sink.write(reinterpret_cast<const uint8_t *>(head.data()),
                       head.size()) &&
            sink.write(compressed.data(), compressed.size()) &&
            sink.write(digest.data(), digest.size());

  // The second pass: the data, read again and checked against the first.
  for (size_t index = 0; index < items.size(); ++index) {
    const Item &item = items[index];

    for (const StoredAttribute &attribute : item.attributes)
      ok = ok && sink.write(attribute.data.data(), attribute.data.size());

    if (!ok || !item.hasData)
      continue;

    if (item.packed) {
      ok = sink.write(item.packedData.data(), item.packedData.size());
      continue;
    }

    platform::Directory holder;
    platform::FileReader reader;

    if (!openThrough(root, partsOf(items, item), holder, reader)) {
      ok = false;
      break;
    }

    std::unique_ptr<crypto::Hasher> hasher =
        crypto::getBackend().createHasher(crypto::SHA1);
    uint64_t done = 0;

    while (done < item.info.size) {
      const size_t want = static_cast<size_t>(
          std::min<uint64_t>(buffer.size(), item.info.size - done));
      size_t count = 0;

      if (!reader.read(done, buffer.data(), want, count) || count != want) {
        ok = false;
        break;
      }

      hasher->update(buffer.data(), count);
      ok = sink.write(buffer.data(), count);

      if (!ok)
        break;

      done += count;
    }

    uint8_t again[20];
    hasher->finish(again);

    // A file that changed between the passes does not match its checksum.
    if (ok && util::toHex(again, sizeof(again)) != item.sha1)
      ok = false;
  }

  if (!ok || !output.commit(error)) {
    err << fail << "\n";
    return 1;
  }

  failures.warn("not all extended attributes could be read and stored", err);
  return 0;
}

} // namespace files

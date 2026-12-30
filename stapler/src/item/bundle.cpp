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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#include "item/bundle.h"

#include <cerrno>
#include <functional>
#include <set>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/codesign/verify/macho.h"
#include "common/codesign/verify/notarization.h"
#include "common/formats/archive/xar-ticket.h"
#include "item/replace.h"

namespace item {

namespace {

const uint64_t MaxInfoPlistSize = 16u << 20;
// The executable is read into memory.
const uint64_t MaxExecutableSize = 0xffffffffu;
const char *const TicketName = "CodeResources";

// A directory of a bundle, in which no symbolic link is followed. Windows has
// no platform::Directory, so the paths are checked there.
class Folder {
public:
  bool openRoot(const std::string &directory) {
    path = directory;
#ifdef _WIN32
    return isDirectory(directory);
#else
    return handle.openRoot(directory);
#endif
  }

  bool openChild(const std::string &name, Folder &child) {
    child.path = getPath(name);
#ifdef _WIN32
    return isDirectory(child.path);
#else
    return handle.openChild(name, child.handle);
#endif
  }

  // errno is ENOENT if there is no entry of this name.
  bool getInfo(const std::string &name, platform::FileInfo &info) const {
#ifdef _WIN32
    return platform::getFileInfo(getPath(name), false, info);
#else
    return handle.getInfo(name, info);
#endif
  }

  // A regular file of at most 'limit' bytes.
  bool read(const std::string &name, uint64_t limit, util::Bytes &data) {
    platform::FileReader reader;
#ifdef _WIN32
    platform::FileInfo entry;

    if (!getInfo(name, entry) || entry.type != platform::FILE_REGULAR ||
        !reader.open(getPath(name)))
      return false;
#else
    if (!handle.openFile(name, reader))
      return false;
#endif

    if (reader.getSize() > limit) {
      errno = EFBIG;
      return false;
    }

    data.resize(static_cast<size_t>(reader.getSize()));
    size_t count = 0;

    if (!data.empty() &&
        (!reader.read(0, data.data(), data.size(), count) ||
         count != data.size())) {
      errno = EIO;
      return false;
    }

    return true;
  }

  // Creates 'name', which must not exist, with what 'content' writes. It gets
  // the owner, group, mode and attributes of 'original', or the mode 0644 if
  // 'original' is empty. Leaves no file if it fails.
  bool create(const std::string &name, const std::string &original,
              const std::function<bool(platform::FileWriter &)> &content) {
#ifdef _WIN32
    if (!platform::createReplacement(
            original.empty() ? std::string() : getPath(original),
            getPath(name), content))
      return false;

    if (!original.empty() || platform::setMode(getPath(name), 0644))
      return true;

    const int saved = errno;
    remove(name);
    errno = saved;
    return false;
#else
    platform::FileReader from;
    platform::FileWriter writer;

    if ((!original.empty() && !handle.openFile(original, from)) ||
        !handle.createFile(name, writer))
      return false;

    bool ok = platform::fillReplacement(
        from, writer, [&](platform::FileWriter &file) {
          return content(file) && (!original.empty() ||
                                   platform::setFileMode(file, 0644, false));
        });
    int saved = errno;

    if (!writer.close() && ok) {
      ok = false;
      saved = errno;
    }

    if (!ok)
      remove(name);

    errno = saved;
    return ok;
#endif
  }

  void remove(const std::string &name) {
#ifdef _WIN32
    platform::removeFile(getPath(name));
#else
    handle.removeFile(name);
#endif
  }

  bool rename(const std::string &from, const std::string &to) {
#ifdef _WIN32
    return platform::renameFileOver(getPath(from), getPath(to));
#else
    return handle.renameEntry(from, to);
#endif
  }

  std::string getPath(const std::string &name) const {
    return util::joinPath(path, name);
  }

private:
#ifdef _WIN32
  static bool isDirectory(const std::string &directory) {
    platform::FileInfo info;

    if (!platform::getFileInfo(directory, false, info))
      return false;

    if (info.type != platform::FILE_DIRECTORY) {
      errno = ENOTDIR;
      return false;
    }

    return true;
  }
#endif

  std::string path;
#ifndef _WIN32
  platform::Directory handle;
#endif
};

// "Contents/MacOS: Not a directory"
bool failSystem(std::string &error, const std::string &what) {
  error = what + ": " + platform::getErrorMessage(errno);
  return false;
}

class Bundle : public Item {
public:
  Bundle() : hasInfoPlist(false), hadTicket(false), ticketInfo() {}

  const char *getKind() const override { return "bundle"; }

  // 'unsafe' is set if something is a symbolic link or no regular file where
  // one has to be.
  bool open(const std::string &path, std::string &error, bool &unsafe) {
    unsafe = false;
    platform::FileInfo info;

    if (platform::getFileInfo(path, false, info) &&
        info.type == platform::FILE_SYMLINK) {
      unsafe = true;
      error = "the bundle is a symbolic link";
      return false;
    }

    if (!root.openRoot(path))
      return failSystem(error, "the bundle cannot be opened");

    if (!root.openChild("Contents", contents)) {
      unsafe = isUnsafe(root, "Contents", platform::FILE_DIRECTORY);
      return failSystem(error, "not a bundle with a directory Contents");
    }

    std::string name = util::getBaseName(path);
    name = name.substr(0, name.rfind('.'));

    if (!readInfoPlist(name, error, unsafe))
      return false;

    if (!platform::isValidDirectoryEntryName(name)) {
      error = "invalid name of the main executable";
      return false;
    }

    Folder binaries;

    if (!contents.openChild("MacOS", binaries)) {
      unsafe = isUnsafe(contents, "MacOS", platform::FILE_DIRECTORY);
      return failSystem(error, "Contents/MacOS");
    }

    if (!binaries.read(name, MaxExecutableSize, executable)) {
      unsafe = isUnsafe(binaries, name, platform::FILE_REGULAR);
      return failSystem(error, "the main executable Contents/MacOS/" + name);
    }

    if (!contents.getInfo(TicketName, info))
      return errno == ENOENT || failSystem(error, "Contents/CodeResources");

    if (info.type != platform::FILE_REGULAR) {
      unsafe = true;
      error = "Contents/CodeResources is not a regular file";
      return false;
    }

    hadTicket = true;
    ticketInfo = info;

    if (!contents.read(TicketName, archive::MaxXarTicketSize, ticketData))
      return failSystem(error, "Contents/CodeResources");

    return true;
  }

  bool check(const Trust &trust, int64_t, Error &error) override {
    verify::Options options;
    options.hasInfoPlist = hasInfoPlist;
    options.infoPlist = infoPlist;
    // The resources are what "codesign --verify" checks.
    options.ignoreResources = true;
    options.verifyCMS = trust.verifyCMS;
    result = verify::verifyMachO(executable, options);

    if (result.status == verify::VALID)
      return checkEntries(error);

    const char *message = verify::getMessage(result.status);
    error = Error(STATUS_BAD_ITEM,
                  std::string(message ? message : "invalid signature") +
                      (result.detail.empty() ? "" : ": " + result.detail) +
                      (result.architecture.empty()
                           ? ""
                           : " (in " + result.architecture + ")"));
    return false;
  }

  bool getLookupHash(crypto::HashAlgorithm &algorithm, util::Bytes &hash,
                     Error &error) const override {
    return getCodeLookupHash(result.verified, algorithm, hash, error);
  }

  bool covers(const ticket::Ticket &ticket, std::vector<std::string> &notes,
              std::string &error) const override {
    return verify::checkTicketCoverage(ticket, result.verified, notes, error);
  }

  bool write(const Ticket &ticket, const Trust &trust, Error &error) override {
    if (!checkUnchanged(error) ||
        (hadTicket && !checkOldTicket(ticketInfo, error)))
      return false;

    std::string temporary;

    if (!makeTemporaryName(contents.getPath(""), temporary, error) ||
        !takeStep(trust, "create", error))
      return false;

    const std::string name = util::getBaseName(temporary);
    // Signals wait until the temporary file is renamed or removed.
    platform::SignalBlock block;
    Error step;
    const auto content = [&](platform::FileWriter &writer) {
      if (!takeStep(trust, "write", step)) {
        errno = EINTR;
        return false;
      }

      return writer.write(ticket.data.data(), ticket.data.size());
    };

    if (!contents.create(name, hadTicket ? TicketName : "", content))
      return fail(error, "cannot write in Contents");

    platform::FileInfo written;
    util::Bytes copy;
    bool ok = false;

    if (!contents.getInfo(name, written)) {
      fail(error, "the new file");
    } else if (hadTicket && (written.user != ticketInfo.user ||
                             written.group != ticketInfo.group ||
                             written.mode != ticketInfo.mode)) {
      error = Error(STATUS_CANNOT_WRITE,
                    "the owner or mode of Contents/CodeResources cannot be "
                    "kept");
    } else if (takeStep(trust, "check", error)) {
      if (!contents.read(name, archive::MaxXarTicketSize, copy) ||
          copy != ticket.data)
        error = Error(STATUS_CANNOT_WRITE, "the new file is not the ticket");
      else if (block.isPending())
        error = Error(STATUS_CANNOT_WRITE, "writing was stopped");
      else if (takeStep(trust, "rename", error) && checkUnchanged(error))
        ok = contents.rename(name, TicketName) ||
             fail(error, "cannot replace Contents/CodeResources");
    }

    if (!ok)
      contents.remove(name);

    return ok;
  }

private:
  static bool isUnsafe(const Folder &folder, const std::string &name,
                       platform::FileType type) {
    const int saved = errno;
    platform::FileInfo info;
    const bool unsafe = folder.getInfo(name, info) && info.type != type;
    errno = saved;
    return unsafe;
  }

  // Of two entries of one type only the first one is verified.
  bool checkEntries(Error &error) const {
    for (const verify::VerifiedCode &code : result.verified) {
      std::set<uint32_t> types;

      for (const blob::Entry &entry : code.getSignature().blobs) {
        if (!types.insert(entry.type).second) {
          error = Error(STATUS_BAD_ITEM,
                        "the signature has two entries of the same type");
          return false;
        }
      }
    }

    return true;
  }

  static bool fail(Error &error, const std::string &what) {
    error = Error(STATUS_CANNOT_WRITE,
                  what + ": " + platform::getErrorMessage(errno));
    return false;
  }

  // Whether Contents/CodeResources is still what open() saw, or still absent.
  bool checkUnchanged(Error &error) const {
    platform::FileInfo now;

    if (contents.getInfo(TicketName, now)) {
      if (hadTicket && isSameFile(now, ticketInfo))
        return true;
    } else if (errno != ENOENT) {
      return fail(error, "Contents/CodeResources");
    } else if (!hadTicket) {
      return true;
    }

    error = Error(STATUS_CANNOT_WRITE,
                  "Contents/CodeResources changed while the bundle was read");
    return false;
  }

  // Only a ticket is replaced: the file can be something else in old bundles.
  bool checkOldTicket(const platform::FileInfo &info, Error &error) {
    std::string reason;

    if (info.type != platform::FILE_REGULAR)
      reason = "is not a regular file";
    else if (ticketData.size() < 4 ||
             std::string(ticketData.begin(), ticketData.begin() + 4) != "s8ch")
      reason = "is not a ticket and is not replaced";
    else if (info.linkCount != 1)
      reason = "has more than one name";
    else if (!(info.mode & 0200))
      reason = "is read-only";
    else
      return true;

    error = Error(STATUS_CANNOT_WRITE, "Contents/CodeResources " + reason);
    return false;
  }

  bool readInfoPlist(std::string &name, std::string &error, bool &unsafe) {
    platform::FileInfo info;

    if (!contents.getInfo("Info.plist", info))
      return errno == ENOENT || failSystem(error, "Contents/Info.plist");

    if (!contents.read("Info.plist", MaxInfoPlistSize, infoPlist)) {
      unsafe = info.type != platform::FILE_REGULAR;
      return failSystem(error, "Contents/Info.plist");
    }

    hasInfoPlist = true;
    plist::Value document;

    if (!plist::parse(std::string(infoPlist.begin(), infoPlist.end()),
                      document) ||
        !document.isDict()) {
      error = "Contents/Info.plist is not a property list with a dictionary";
      return false;
    }

    const plist::Value &executableName = document["CFBundleExecutable"];

    // An empty name counts as absent, as for codesign.
    if (executableName.type == plist::Value::NONE ||
        (executableName.isString() && executableName.string.empty()))
      return true;

    if (!executableName.isString()) {
      error = "CFBundleExecutable is not a string";
      return false;
    }

    name = executableName.string;
    return true;
  }

  Folder root;
  Folder contents;
  bool hasInfoPlist;
  // Contents/CodeResources as it was read.
  bool hadTicket;
  platform::FileInfo ticketInfo;
  util::Bytes infoPlist;
  util::Bytes executable;
  verify::Result result;
};

} // unnamed namespace

std::unique_ptr<Item> openBundle(const std::string &path, bool forWriting,
                                 Error &error) {
  std::string directory = path;

  // A trailing slash would follow a symbolic link.
  while (directory.size() > 1 && directory.back() == '/')
    directory.pop_back();

  std::unique_ptr<Bundle> bundle(new Bundle);
  std::string reason;
  bool unsafe = false;

  if (!bundle->open(directory, reason, unsafe)) {
    error = Error(forWriting && unsafe ? STATUS_CANNOT_WRITE : STATUS_BAD_ITEM,
                  reason);
    return nullptr;
  }

  return std::unique_ptr<Item>(bundle.release());
}

} // namespace item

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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_EXTRACT_EXTRACTOR_H
#define XC_UNPACK_EXTRACT_EXTRACTOR_H

// Writes the entries of an archive into a new directory. The formats feed it
// the entries in the order of the archive; it knows nothing of the formats.
//
// What it guarantees, for an archive that cannot be trusted:
//
//  - Every name is checked (see names.h), also those that are not selected.
//    Nothing is created outside the directory, below a symbolic link, or by
//    following one: the tree is written with the functions of
//    platform::Directory, a name at a time, and symbolic links are created
//    after everything else.
//  - A name is created once. A second entry with the same path, a file where
//    a directory was, and a name that the file system treats as one that was
//    already created (case, Unicode normalization) are errors.
//  - Only the permission bits rwxrwxrwx are set, never setuid, setgid or
//    sticky, and never an owner. The umask applies. A time that the archive
//    does not have is left as the creation gave it.
//  - Devices, FIFOs, sockets and unknown types are errors if they are
//    selected.
//  - The sizes, the number of entries, the depth and what is kept in memory
//    are limited.
//
// It does not protect against other processes that change the directory
// while it is written.
//
// Directories above an entry that has no entry of its own are created with
// the mode 0700. The mode and the time of a directory that has an entry are
// set when everything else is written, deepest first. After a failure these
// directories keep the mode 0700 and the creation time.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"

namespace extract {

struct Limits {
  Limits();

  // The bytes of file data that are written, every copy of a hard link
  // counted.
  uint64_t maxBytes;
  // The entries of the archive, with those that are not selected.
  uint64_t maxEntries;
  // The components of one path.
  size_t maxDepth;
  // What is kept in memory until the end: the paths of the directories and of
  // the symbolic links and their targets.
  uint64_t maxRetainedBytes;
  // The longest target of a symbolic link.
  size_t maxLinkTarget;
};

struct Entry {
  enum Type { FILE, DIRECTORY, SYMLINK, OTHER };

  Entry()
      : type(FILE), hasMode(false), mode(0), hasMtime(false), mtime(0),
        size(0) {}

  std::string path; // as in the archive
  Type type;
  bool hasMode;
  uint32_t mode; // the bits of 07777 are enough; the type bits are ignored
  bool hasMtime;
  int64_t mtime;    // seconds since 1970
  uint64_t size;    // FILE: the bytes of data
  std::string link; // SYMLINK: the target
  std::string kind; // OTHER: what it is, for the message
};

// Told how far the writing is, for a progress line.
class Progress {
public:
  virtual ~Progress() {}

  // 'files' files were created and 'bytes' bytes of file data written so
  // far, copies of hard links included. Called often; the implementation
  // decides when to show something.
  virtual void update(uint64_t files, uint64_t bytes) = 0;
};

class Extractor {
public:
  // 'root' is the open target directory, which is empty. 'selection' is the
  // paths to extract (each as splitName() accepts it); none means everything.
  // The directory must stay open as long as the extractor lives.
  Extractor(platform::Directory &root, const Limits &limits,
            const std::vector<std::string> &selection);

  // Removes the file that is being written, if there is one.
  ~Extractor();

  Extractor(const Extractor &) = delete;
  Extractor &operator=(const Extractor &) = delete;

  // Checks the name of an entry and tells whether it is selected. Counts
  // the entry and marks the selections that it matches. Writes nothing.
  // Fails with a reason, for example for a bad name, a selected entry of an
  // unknown type or too many entries.
  bool scan(const Entry &entry, bool &selected, std::string &error);

  // After the first of two passes over an archive: scan() does not count and
  // does not mark any more, and checkSelection() was the check of the first.
  void startSecondPass();

  // Fails if a selected path matched no entry that scan() saw.
  bool checkSelection(std::string &error) const;

  // Creates a selected directory (the mode and the time are set by finish())
  // or a symbolic link (created by finish()).
  bool makeDirectory(const Entry &entry, std::string &error);
  bool makeSymlink(const Entry &entry, std::string &error);

  // Starts a regular file: its data comes through write() and endFile() ends
  // it. The file is created if 'writeHere' is true. 'copies' are more paths
  // (copies of a hard link) that get the same data and their own mode and
  // time; their sizes are those of 'entry'. At least one of the two must name
  // a file.
  bool beginFile(const Entry &entry, bool writeHere,
                 const std::vector<Entry> &copies, std::string &error);
  bool write(const uint8_t *data, size_t size, std::string &error);
  bool endFile(std::string &error);

  // Creates the symbolic links and sets the modes and times of the
  // directories. Fails if checkSelection() does, after doing all of it.
  bool finish(std::string &error);

  // Is told of every file and every piece of data written; may be null.
  void setProgress(Progress *receiver) { progress = receiver; }

  // What was written: "Extracted 3 files, 1 directories, 0 symbolic links
  // (1.20 MB)".
  std::string summary() const;
  // How many entries did not get their setuid, setgid or sticky bits; empty
  // if none.
  std::string strippedNote() const;

private:
  struct DirectoryInfo {
    DirectoryInfo()
        : explicitEntry(false), hasMode(false), mode(0), hasMtime(false),
          mtime(0) {}

    bool explicitEntry;
    bool hasMode;
    uint32_t mode;
    bool hasMtime;
    int64_t mtime;
  };

  struct Link {
    Link() : hasMtime(false), mtime(0) {}

    std::string path;
    std::string target;
    bool hasMtime;
    int64_t mtime;
  };

  bool check(const Entry &entry, std::vector<std::string> &components,
             std::string &error) const;
  bool retain(uint64_t bytes, std::string &error);
  bool openParent(const std::vector<std::string> &components, bool create,
                  std::string &error);
  platform::Directory &parent() { return cachePath.empty() ? root : cache; }
  bool collision(const std::string &path, int errorNumber,
                 std::string &error) const;
  bool createFile(const Entry &entry, std::string &error);
  bool finishFile(const Entry &entry, std::string &error);
  bool copyTo(const platform::FileReader &source, const Entry &entry,
              std::string &error);
  void removeCurrent();

  platform::Directory &root;
  Limits limits;
  std::vector<std::string> selection;
  std::vector<bool> matched;
  bool secondPass;
  uint64_t entries;
  uint64_t retained;
  uint64_t bytes;
  uint64_t files, directories, links, stripped;
  uint64_t written;
  Progress *progress;

  std::map<std::string, DirectoryInfo> created;
  std::vector<Link> deferred;

  // The open parent of the last file or directory, so that the entries of
  // one directory do not walk the path again. Empty path: the root.
  platform::Directory cache;
  std::string cachePath;

  // The file that is being written.
  platform::FileWriter writer;
  bool fileOpen;
  std::string fileName;
  uint64_t fileSize;
  Entry primary;
  std::vector<Entry> copies;
};

} // namespace extract

#endif // XC_UNPACK_EXTRACT_EXTRACTOR_H

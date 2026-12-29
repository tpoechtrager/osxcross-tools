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

#ifndef OSXCROSS_COMMON_FORMATS_EXTRACT_EXTRACTOR_H
#define OSXCROSS_COMMON_FORMATS_EXTRACT_EXTRACTOR_H

// Writes the entries of an archive into a directory, which may have content.
// The formats feed it the entries in the order of the archive; it knows
// nothing of the formats.
//
// What it guarantees, for an archive that cannot be trusted:
//
//  - Every name is checked (see names.h), also those that are not selected.
//    Nothing is created outside the directory, below a symbolic link, or by
//    following one: the tree is written with the functions of
//    platform::Directory, a name at a time, and symbolic links are created
//    after everything else. A hard link is made to a file that this run
//    wrote, before the symbolic links, and only takes a name that could be
//    given to a file.
//  - A name is created once. A second entry with the same path, a file where
//    a directory was, and a name that the file system treats as one that was
//    already created (case, Unicode normalization) are errors.
//  - What was in the directory before is kept apart from what this run
//    writes. Directories that existed are entered, never changed (no mode,
//    no time) and never replaced. A file or symbolic link that existed is an
//    error unless replacement was asked for (setReplace()); then the new
//    entry is written under a temporary name in the same directory and
//    renamed over the old one, so that the old entry stays until the rename.
//    A symbolic link that existed is never followed, also not with
//    replacement, and a file with the identity of the input (setInput()) is
//    never replaced. Special files and a directory against a file or the
//    other way round are errors. A name that the file system finds but that
//    the directory did not list (another case or normalization) is an
//    error. Nothing is rolled back after a failure, except what several
//    threads created for the entries after the one that failed.
//  - Only the permission bits rwxrwxrwx are set, never setuid, setgid or
//    sticky, and never an owner. The umask applies, unless setExactModes()
//    was called. A time that the archive
//    does not have is left as the creation gave it.
//  - Devices, FIFOs, sockets and unknown types are errors if they are
//    selected.
//  - The sizes, the number of entries, the depth and what is kept in memory
//    are limited.
//
// It does not protect against other processes that change the directory
// while it is written.
//
// Directories that this run creates above an entry that has no entry of its
// own get the mode 0700. The mode and the time of a directory that this run
// created and that has an entry are set when everything else is written,
// each after the directories below it. After a failure these directories keep
// the mode 0700 and the creation time.

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/formats/extract/output.h"

namespace unpack {

// The device and the file number of a file or directory.
typedef std::pair<uint64_t, uint64_t> FileKey;

struct Limits {
  Limits();

  // The bytes of file data that are written, every copy of a hard link
  // counted.
  uint64_t maxBytes;
  // The option of the program that sets maxBytes, for the message; empty if it
  // has none.
  std::string maxBytesOption;
  // The entries of the archive, with those that are not selected.
  uint64_t maxEntries;
  // The components of one path.
  size_t maxDepth;
  // What is kept in memory until the end: the paths of the directories and of
  // the symbolic links and their targets, and the names that the directories
  // of the target had before. Packages also count the path index and
  // hard link records.
  uint64_t maxRetainedBytes;
  // The longest target of a symbolic link.
  size_t maxLinkTarget;
};

struct Entry {
  enum Type { FILE, DIRECTORY, SYMLINK, OTHER };

  Entry()
      : type(FILE), hasMode(false), mode(0), exactMode(false),
        hasMtime(false), mtime(0), size(0) {}

  std::string path; // as in the archive
  Type type;
  bool hasMode;
  uint32_t mode; // the bits of 07777 are enough; the type bits are ignored
  bool exactMode; // set the mode without the umask, see setExactModes()
  bool hasMtime;
  int64_t mtime;    // seconds since 1970
  uint64_t size;    // FILE: the bytes of data
  std::string link; // SYMLINK: the target
  std::string kind; // OTHER: what it is, for the message
};

// The content of a file, for writeFile().
class FileContent {
public:
  virtual ~FileContent() {}

  // Reads 'size' bytes from 'offset', in ascending order. With several
  // threads it runs on one of them, at the same time as those of other
  // files.
  virtual bool read(uint64_t offset, uint8_t *buffer, size_t size,
                    std::string &error) = 0;

  // The bytes of memory that the object keeps while it waits.
  virtual size_t getMemory() const = 0;
};

class TreeWriter;
struct TreeNode;

// Told how far the writing is, for a progress line.
class Progress {
public:
  virtual ~Progress() {}

  // 'files' files were created and 'bytes' bytes of file data written so
  // far, copies of hard links included. Called often; the implementation
  // decides when to show something.
  virtual void update(uint64_t files, uint64_t bytes) = 0;

  // An entry is complete: 'line' is its path as 'ls' writes it, with a
  // trailing '/' for a directory, " -> target" for a symbolic link and
  // " (replaced)" if it replaced an existing entry. The default does
  // nothing.
  virtual void entry(const std::string &line) { (void)line; }
};

class Extractor {
public:
  // 'root' is the target directory. It may be closed while the first pass of
  // a format runs on a target that does not exist yet; then checkDestination()
  // has nothing to look at. rootReady() is called when it is open.
  // 'selection' is the paths to extract (each as splitName() accepts it);
  // none means everything. The directory must stay open as long as the
  // extractor lives.
  Extractor(platform::Directory &root, const Limits &limits,
            const std::vector<std::string> &selection);

  // Removes the file that is being written, if there is one.
  ~Extractor();

  // An existing file or symbolic link that an entry writes is replaced
  // instead of being an error (-f).
  void setReplace(bool value) { replace = value; }

  // The modes of the entries are set as they are, without the umask, as
  // Apple's tools do for a package. The special bits are still not set.
  // Without threads: startThreads() does nothing then.
  void setExactModes(bool value) { exactModes = value; }

  // The mode, before the umask, of a directory that is created because an
  // entry is below it, instead of 0700. Its owner keeps all access. Without
  // threads.
  void setImplicitDirectoryMode(unsigned mode) { implicitMode = mode; }

  // The identities of the input: a file that has one of them is never
  // replaced. The program gives that of the file it has open and, if the
  // input was named through a symbolic link, that of the link.
  void setInput(const std::vector<FileKey> &identities) {
    input = identities;
  }

  // Reads the names that the open root has. Call it once, when the root is
  // open and before the first entry is written.
  bool rootReady(std::string &error);

  // Uses 'threads' threads to create what writeFile(), makeDirectory() and
  // makeSymlink() are given, see tree-writer.h. Call it after setProgress()
  // and rootReady(). The result is the same, also after an error, but a call
  // can return true for an entry that fails later: a later call or finish()
  // then fails with the first error in the order of the entries. Does nothing
  // for less than two threads, or if the system does not allow it (few
  // descriptors, a umask that removes owner bits). beginFile() and copyFile()
  // cannot be used with it.
  void startThreads(unsigned threads);

  Extractor(const Extractor &) = delete;
  Extractor &operator=(const Extractor &) = delete;

  // Checks the name of an entry and tells whether it is selected. Counts
  // the entry and marks the selections that it matches. Writes nothing.
  // Fails with a reason, for example for a bad name, a selected entry of an
  // unknown type or too many entries.
  bool scan(const Entry &entry, bool &selected, std::string &error);

  // For a selected entry that scan() accepted, in a first pass that comes
  // before anything is written: fails if what exists at its destination
  // would make the writing fail (an existing name without replacement, a
  // directory against a file, a symbolic link in the path, a special file,
  // the input, another spelling of an existing name). It looks only at the
  // directories that exist and creates nothing. Does nothing while the root
  // is not open.
  bool checkDestination(const Entry &entry, std::string &error);

  // Package preflight. Check selected paths for exact conflicts, charge
  // hard link records against the shared memory limit and count selected
  // file bytes including copies. These calls write nothing.
  bool planPath(const Entry &entry, std::string &error);
  bool planLink(const std::string &path, std::string &error);
  bool planBytes(const Entry &entry, uint64_t count, std::string &error);
  bool planTarget(const Entry &entry, std::string &error);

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
  // it. The file is created if 'writeHere' is true. 'links' are more paths of
  // the same file; their sizes are those of 'entry'. endFile() makes hard
  // links to the first path for them (see makeHardLink()), which then share
  // its mode and time. If canLink() is false for the first path, each gets a
  // copy with its own mode and time. 'entry' with 'writeHere' or a link must
  // name a file.
  bool beginFile(const Entry &entry, bool writeHere,
                 const std::vector<Entry> &links, std::string &error);

  // Whether later paths of the file that was written for 'source' can be hard
  // links to it. Its owner must be able to read it: a copy, where no link can
  // be made, and beginSameFile() read it again.
  bool canLink(const Entry &source) const;

  // Starts a later path of a file that this run completed for 'source', whose
  // data the archive stores again. write() compares the data with that file
  // and writes nothing while it is the same; endFile() then makes a hard link
  // (see makeHardLink()). From the first byte that differs, 'entry' is a file
  // of its own. It is one from the start if the sizes differ or canLink() is
  // false.
  bool beginSameFile(const Entry &source, const Entry &entry,
                     std::string &error);
  bool write(const uint8_t *data, size_t size, std::string &error);
  bool endFile(std::string &error);

  // Writes a regular file with this content.
  bool writeFile(const Entry &entry,
                 const std::shared_ptr<FileContent> &content,
                 std::string &error);

  // Waits until everything is written that was given. False with the first
  // error. For a caller that stops with an error of its own, which comes
  // after those of the entries before.
  bool settle(std::string &error);

  // The content whose read() was the error; null if it was another one.
  const FileContent *getUnreadable() const { return unreadable.get(); }

  // Takes the name of 'entry' for a hard link to the file that was written
  // for 'sourcePath' (a path as in the archive, of a file that this run
  // completed and for which canLink() is true). finish() creates the link;
  // where the file system cannot, it writes a copy. The size of a linked file
  // counts against maxBytes once, that of a copy again.
  bool makeHardLink(const std::string &sourcePath, const Entry &entry,
                    std::string &error);

  // Creates the hard links, then the symbolic links, and sets the modes and
  // times of the directories that this run created. Fails if checkSelection()
  // does, after doing all of it.
  bool finish(std::string &error);

  // Removes the file that is being written, if there is one, and adds to
  // 'error' what could not be removed. For a caller that stops early. Waits
  // for the threads.
  void abandon(std::string &error);

  // Is told of every file and every piece of data written; may be null.
  void setProgress(Progress *receiver) { progress = receiver; }

  // What was written: "Extracted 3 files, 1 directories, 0 symbolic links
  // (1.20 MB)", followed by ", 2 hard links" and ", 1 hard links as copies"
  // if there are any.
  std::string summary() const;
  // How many entries did not get their setuid, setgid or sticky bits; empty
  // if none.
  std::string strippedNote() const;

private:
  // The names that a directory had before this run wrote into it, sorted,
  // with a mark for each that an entry of this run took.
  struct Names {
    Names() : listed(false), explicitSeen(false) {}

    bool find(const std::string &name, size_t &index) const;

    bool listed;
    std::vector<std::string> names;
    std::vector<char> claimed;
    // The directory itself had an entry in the archive.
    bool explicitSeen;
  };

  // The directory that holds the last component of a path. 'dir' is null if
  // the directory does not exist. 'names' is null for a directory that this
  // run created. With threads such a directory has a 'node' instead of
  // 'dir', which only the threads use.
  struct Parent {
    Parent() : dir(nullptr), names(nullptr), node(nullptr) {}

    platform::Directory *dir;
    Names *names;
    TreeNode *node;
  };

  enum CheckMode { CHECK, CLAIM, REUSE };

  // A directory of the current path that is kept open. 'names' is null for
  // one that this run created.
  struct Level {
    Level() : names(nullptr) {}

    std::string name;
    platform::Directory dir;
    Names *names;
  };

  struct DirectoryInfo {
    DirectoryInfo()
        : hasEntry(false), hasMode(false), mode(0), exactMode(false),
          hasMtime(false), mtime(0), node(nullptr) {}

    Entry attributes() const;

    bool hasEntry;
    bool hasMode;
    uint32_t mode;
    bool exactMode;
    bool hasMtime;
    int64_t mtime;
    TreeNode *node; // with threads
  };

  struct Link {
    std::string path; // as joinName() gives it
    Entry entry;
  };

  struct HardLink {
    std::string source; // as joinName() gives it
    Entry entry;
  };

  bool check(const Entry &entry, std::vector<std::string> &components,
             std::string &error) const;
  bool checkTarget(const Entry &entry, std::string &error) const;
  bool retain(uint64_t bytes, std::string &error);
  bool retainPlan(uint64_t bytes, std::string &error);
  bool openParent(const std::vector<std::string> &components, bool create,
                  Parent &result, std::string &error);
  bool findParent(const std::vector<std::string> &components, bool create,
                  Parent &result, std::string &error);
  bool openDirectory(const std::vector<std::string> &components, size_t count,
                     bool create, Parent &result, std::string &error);
  void addLevel(const std::vector<std::string> &components, size_t depth,
                platform::Directory &dir, Names *names);
  void closeDirectories();
  bool namesOf(platform::Directory &dir, const std::string &path,
               Names *&names, std::string &error);
  bool checkExisting(const Parent &parent, const std::string &name,
                     const std::string &path, Entry::Type type,
                     CheckMode mode, bool &replacing, std::string &error);
  bool isInput(const platform::FileInfo &info) const;
  platform::Directory &parentDir() { return *lastParent; }
  bool countBytes(uint64_t &total, const Entry &entry, uint64_t count,
                  std::string &error);
  bool reserveBytes(const Entry &entry, uint64_t count, std::string &error);
  bool createFile(const Entry &entry, CheckMode mode, std::string &error);
  bool placeDirectory(const Entry &entry, std::string &error);
  bool placeSymlink(const Entry &entry, std::string &error);
  bool placeHardLink(const std::string &sourcePath, const Entry &entry,
                     std::string &error);
  bool placeFile(const Entry &entry,
                 const std::shared_ptr<FileContent> &content,
                 std::string &error);
  // The result of a call that did its part with 'done': an earlier entry that
  // failed on a thread makes it false, and its error comes first.
  bool settled(bool done, std::string &error);
  bool finishFile(const Entry &entry, std::string &error);
  // The data differs from the source of beginSameFile(): creates the file and
  // copies what was equal so far.
  bool separateFile(std::string &error);
  bool copyTo(const platform::FileReader &source, const Entry &entry,
              CheckMode mode, std::string &error);
  // The directory of the first 'components.size() - 1' components, which
  // this run wrote into; kept in 'linkSource'.
  bool openSource(const std::vector<std::string> &components,
                  std::string &error);
  bool writeHardLink(const HardLink &link, std::string &error);
  bool writeLink(const Link &link, std::string &error);
  bool finishDirectory(const std::string &path, const DirectoryInfo &info,
                       std::string &error);
  void removeCurrent(std::string *error = nullptr);
  void announce(const std::string &line);

  platform::Directory &root;
  Limits limits;
  std::vector<std::string> selection;
  std::vector<bool> matched;
  bool secondPass;
  uint64_t entries;
  enum Planned { IMPLICIT, DIRECTORY, OTHER };
  std::map<std::string, Planned> planned;
  uint64_t plannedBytes;
  uint64_t plannedMemory;
  uint64_t retained;
  uint64_t bytes;
  uint64_t files, directories, links, stripped;
  uint64_t written;
  Progress *progress;

  bool replace;
  bool exactModes;
  unsigned implicitMode;
  std::vector<FileKey> input;

  // The directories that this run created, by path.
  std::map<std::string, DirectoryInfo> created;
  std::vector<Link> deferred;
  std::vector<HardLink> hardLinks;
  uint64_t linked, linkCopies;
  // The directory of the source of the last hard link, and its path.
  platform::Directory linkSource;
  std::string linkSourcePath;

  // The names of the directories that existed before, by the identity of the
  // directory, so that two paths to one directory share them.
  std::map<FileKey, Names> existing;
  Names *rootNames;

  // The open directories of the path that was used last, so that a step to a
  // child, a sibling or back does not walk the path again: levels[i] is the
  // directory at depth i + 1, for at most 'maxLevels' of them. 'deep' is
  // the last directory below those, at depth 'deepDepth' (0: none) with the
  // path 'deepPath'; directories between the two are not kept open.
  const size_t maxLevels;
  std::deque<Level> levels;
  Level deep;
  size_t deepDepth;
  std::string deepPath;
  // A directory that did not exist when it was last looked for without
  // creating it.
  bool missing;
  std::string missingPath;
  // The directory that openParent() returned last.
  platform::Directory *lastParent;

  // The file that is being written; 'exists' until it is complete.
  OutputFile output;
  uint64_t fileSize;
  Entry primary;
  // The other paths of the file that is being written.
  std::vector<Entry> pendingLinks;
  // beginSameFile(): the data is compared with 'compareSource', 'compared'
  // bytes of it were equal, and there is no output file.
  bool comparing;
  uint64_t compared;
  std::string compareSource;
  platform::FileReader compareReader;
  std::vector<uint8_t> compareBuffer;
  std::shared_ptr<FileContent> unreadable;

  // Null without threads.
  std::unique_ptr<TreeWriter> tree;
  // An open directory that existed before, as the threads share it, and its
  // path. After 'tree', which counts them.
  std::shared_ptr<platform::Directory> shared;
  std::string sharedPath;
};

} // namespace unpack

#endif // OSXCROSS_COMMON_FORMATS_EXTRACT_EXTRACTOR_H

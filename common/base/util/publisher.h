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

#ifndef OSXCROSS_COMMON_BASE_UTIL_PUBLISHER_H
#define OSXCROSS_COMMON_BASE_UTIL_PUBLISHER_H

// Writes the outputs of a run, files and folders, all or none, and removes the
// old ones of a run that failed, so that they are not taken for new ones.
//
// A folder is one product: it is written under a temporary name beside its
// destination, the old one (a file, a link or a folder) is moved away, the new
// one is renamed to the destination and the old one is deleted when all
// products are in place. An existing folder is replaced or removed only if the
// function of setFolderCheck() allows it. Links are never followed.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"

namespace util {

class Publisher {
public:
  struct File {
    std::string path; // absolute
    Bytes data;
  };

  // A folder and the files in it. Their paths are relative to the folder and
  // may name folders in it, as in "MainMenu.nib/runtime.nib".
  struct Folder {
    std::string path; // absolute
    std::vector<File> files;
  };

  // Whether the existing folder at 'path' may be replaced or removed, because
  // this tool wrote it. If not, 'error' says why.
  typedef std::function<bool(const std::string &path, std::string &error)>
      FolderCheck;

  // Nothing is written into or removed from 'protectedFolders', and no input
  // is replaced. 'protectedName' names one of these folders in messages, as
  // in "a catalog".
  Publisher(const std::vector<std::string> &protectedFolders,
            const std::vector<std::string> &inputs,
            const std::string &protectedName);

  // Without this function, no folder is replaced or removed.
  void setFolderCheck(const FolderCheck &check) { folderCheck = check; }

  // Whether two of 'paths' name one file; says which. Names that only the file
  // system takes for one are found by publish(). /dev/null may be given more
  // than once.
  bool checkDistinct(const std::vector<std::string> &paths,
                     std::string &error) const;

  // Whether 'path' may be written; says why not.
  bool check(const std::string &path, std::string &error) const;

  // Writes all files and folders or, if one fails, leaves none of them; old
  // ones that were moved away by then are not restored. An old product that
  // cannot be deleted is such a failure, and the error also names what the
  // clean up could not remove. What goes to /dev/null
  // is not written. With folders or a folder check, two products with one
  // path, a product inside of another one and an input inside of a product are
  // refused before anything is written.
  bool publish(const std::vector<File> &files,
               const std::vector<Folder> &folders, std::string &error) const;
  bool publish(const std::vector<File> &files, std::string &error) const {
    return publish(files, std::vector<Folder>(), error);
  }

  // Called between writing and renaming the files; for tests.
  void setBeforeCommit(const std::function<void()> &hook) {
    beforeCommit = hook;
  }

  // Called before each rename that puts a product in place or moves an old one
  // away; if it returns false, the rename fails with the errno it set. For
  // tests.
  void setBeforeRename(
      const std::function<bool(const std::string &from, const std::string &to)>
          &hook) {
    beforeRename = hook;
  }

  // Removes the regular files and links at 'paths' that may be written, and
  // the folders that the folder check allows. With a folder check, a path
  // inside of another one of 'paths' is not looked at.
  void removeStale(const std::vector<std::string> &paths) const;

private:
  typedef std::pair<uint64_t, uint64_t> Identity; // device and file

  // What tells a product of this run or an old one that it moved away from
  // something that another process put there later.
  struct Stamp;

  struct Product; // one that publish() writes

  bool isSafe(const std::string &path) const;
  // Whether an input or a protected folder is inside of the folder at 'path'.
  bool holdsNeeded(const std::string &path) const;
  bool mayReplace(const std::string &folder, std::string &error) const;
  std::string getHoldsError(const std::string &folder) const;
  // For each of 'paths' whether it is inside of another one.
  std::vector<bool> findNested(const std::vector<std::string> &paths) const;
  bool checkProducts(const std::vector<std::string> &paths,
                     std::string &error) const;
  // Writes each product beside its destination.
  bool stage(const std::vector<File> &files, const std::vector<Folder> &folders,
             std::vector<std::unique_ptr<Product>> &products,
             std::string &error) const;
  // Puts all products into place and deletes the old ones.
  bool commit(std::vector<std::unique_ptr<Product>> &products,
              std::string &error) const;
  // Removes what a failed run wrote; adds to 'error' what stays.
  void discard(std::vector<std::unique_ptr<Product>> &products,
               std::string &error) const;
  // Moves what is at the destination of 'product' to another name.
  bool moveAway(Product &product, std::string &error) const;
  bool putInPlace(Product &product, std::string &error) const;
  bool rename(const std::string &from, const std::string &to) const;

  std::vector<std::string> protectedFolders; // with links resolved
  std::vector<Identity> protectedIdentities;
  std::vector<Identity> inputs;
  std::vector<std::string> neededPaths; // of the inputs and protected folders
  std::string protectedName;
  std::function<void()> beforeCommit;
  std::function<bool(const std::string &, const std::string &)> beforeRename;
  FolderCheck folderCheck;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_PUBLISHER_H

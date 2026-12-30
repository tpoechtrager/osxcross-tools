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

// Publisher (base/util/publisher.h). The programs of actool test its messages
// through the command line.

#include <cerrno>
#include <ctime>
#include <string>
#include <utime.h>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/publisher.h"
#include "common/base/util/text.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

using File = util::Publisher::File;
using Folder = util::Publisher::Folder;

std::string path(const std::string &name) { return ut::tmpDir() + "/" + name; }

File file(const std::string &name, const std::string &content) {
  return File{name, util::toBytes(content)};
}

// A folder with the file "a.nib" and, in the folder "b.nib", "c.nib".
Folder folder(const std::string &name, const std::string &content) {
  return Folder{path(name), {file("a.nib", content),
                             file("b.nib/c.nib", content)}};
}

void write(const std::string &name, const std::string &content) {
  REQUIRE(ut::writeFile(path(name), content));
}

void setTime(const std::string &name, time_t seconds) {
  const utimbuf times = {seconds, seconds};
  REQUIRE(utime(path(name).c_str(), &times) == 0);
}

// Every entry below the directory on a line of its own: "name/" of a folder,
// "name=content" of a file and "name->target" of a link.
std::string list(const std::string &directory = "",
                 const std::string &prefix = "") {
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(path(directory), names));
  std::string result;
  for (const std::string &name : names) {
    const std::string below =
        directory.empty() ? name : directory + "/" + name;
    std::string text;
    if (util::isSymlink(path(below))) {
      REQUIRE(util::readLink(path(below), text));
      result += prefix + name + "->" + text + "\n";
    } else if (util::isDirectory(path(below))) {
      result += prefix + name + "/\n" + list(below, prefix + name + "/");
    } else {
      REQUIRE(ut::readFile(path(below), text));
      result += prefix + name + "=" + text + "\n";
    }
  }
  return result;
}

// A folder of the tests is ours if it has no file "other".
util::Publisher makeFolderPublisher(
    const std::vector<std::string> &inputs = std::vector<std::string>()) {
  util::Publisher publisher({}, inputs, "a catalog");
  publisher.setFolderCheck([](const std::string &name, std::string &error) {
    if (!util::pathExists(name + "/other"))
      return true;
    error = "\"" + name + "\" is not a compiled storyboard";
    return false;
  });
  return publisher;
}

// The old products of a run: file, folder, folder, file and nothing at the
// paths that the new ones below take.
void writeOld() {
  write("file-file", "old");
  write("file-folder", "old");
  write("folder-file/old.nib", "old");
  write("folder-folder/old.nib", "old");
}

std::vector<File> newFiles() {
  return {file(path("folder-file"), "new"), file(path("file-file"), "new"),
          file(path("none-file"), "new")};
}

std::vector<Folder> newFolders() {
  return {folder("folder-folder", "new"), folder("file-folder", "new"),
          folder("none-folder", "new")};
}

std::string newFolderList(const std::string &name) {
  return name + "/\n" + name + "/a.nib=new\n" + name + "/b.nib/\n" + name +
         "/b.nib/c.nib=new\n";
}

} // unnamed namespace

TEST("a file that cannot be renamed leaves none of the others") {
  util::Publisher publisher({}, {}, "a catalog");
  publisher.setBeforeCommit(
      [] { REQUIRE(ut::makeDirs(path("second/in the way"))); });
  std::string error;
  CHECK(!publisher.publish({{path("first"), {1}}, {path("second"), {2}}},
                           error));
  CHECK_CONTAINS(error, "cannot write \"" + path("second") + "\": ");
  CHECK(!ut::pathExists(path("first")));
}

TEST("errors name the protected folders") {
  REQUIRE(ut::makeDirs(path("catalog")));
  const util::Publisher publisher({path("catalog")}, {}, "a catalog");
  std::string error;
  CHECK(!publisher.publish({{path("catalog/out"), {1}}}, error));
  CHECK_EQ(error, "the output \"" + path("catalog/out") +
                      "\" is an input or inside of a catalog");
  CHECK(!ut::pathExists(path("catalog/out")));
}

TEST("two outputs cannot be one file") {
  const util::Publisher publisher({}, {}, "a catalog");
  std::string error;
  CHECK(!publisher.checkDistinct({path("a"), path("a")}, error));
  CHECK_EQ(error, "two outputs are the file \"" + path("a") + "\"");
  CHECK(publisher.checkDistinct({"/dev/null", "/dev/null", path("a")}, error));
}

TEST("files and folders replace files and folders") {
  writeOld();
  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  CHECK(publisher.publish(newFiles(), newFolders(), error));
  CHECK_EQ(error, "");
  CHECK_EQ(list(), "file-file=new\n" + newFolderList("file-folder") +
                       "folder-file=new\n" + newFolderList("folder-folder") +
                       "none-file=new\n" + newFolderList("none-folder"));
}

TEST("a failure at any rename removes all new products") {
  // In the order of the renames: the products are put into place as they are
  // given, the files first. A folder in the way and a file in the way of a
  // folder are moved away (one rename) and the new one moved in (another); a
  // file replaces a file in one rename. What was moved away is not restored.
  const std::string oldFolderFile =
      "folder-file/\nfolder-file/old.nib=old\n";
  const std::string oldFolderFolder =
      "folder-folder/\nfolder-folder/old.nib=old\n";
  const std::string expected[] = {
      // 1 and 2: the file over a folder.
      "file-file=old\nfile-folder=old\n" + oldFolderFile + oldFolderFolder,
      "file-file=old\nfile-folder=old\n" + oldFolderFolder,
      // 3: file over file. 4: the new file.
      "file-file=old\nfile-folder=old\n" + oldFolderFolder,
      "file-folder=old\n" + oldFolderFolder,
      // 5 and 6: folder over folder.
      "file-folder=old\n" + oldFolderFolder,
      "file-folder=old\n",
      // 7 and 8: folder over a file. 9: the new folder.
      "file-folder=old\n", "", ""};

  for (int failing = 1; failing <= 9; ++failing) {
    ut::Context context("rename " + std::to_string(failing));
    for (const char *name : {"file-file", "file-folder", "folder-file",
                             "folder-folder", "none-file", "none-folder"})
      ut::removeAll(path(name));
    writeOld();

    util::Publisher publisher = makeFolderPublisher();
    int renames = 0;
    publisher.setBeforeRename(
        [&](const std::string &, const std::string &) {
          errno = EPERM;
          return ++renames != failing;
        });
    std::string error;
    CHECK(!publisher.publish(newFiles(), newFolders(), error));
    CHECK_CONTAINS(error, "cannot write \"" + ut::tmpDir());
    CHECK_EQ(list(), expected[failing - 1]);
  }
}

TEST("a folder that cannot be written leaves the old products") {
  writeOld();
  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  for (const char *name : {"", "/a", "a/", "a//b", ".", "..", "a/../b"}) {
    ut::Context context(name);
    CHECK(!publisher.publish(
        newFiles(), {Folder{path("new"), {file(name, "x")}}}, error));
    CHECK_CONTAINS(error, "bad file name");
  }
  // Two names for one file, as a file system that ignores case would see them.
  CHECK(!publisher.publish(
      newFiles(), {Folder{path("new"), {file("a", "1"), file("a", "2")}}},
      error));
  CHECK_CONTAINS(error, "cannot write 'a': ");
  CHECK(!publisher.publish({}, {Folder{path("x/.."), {}}}, error));
  CHECK_CONTAINS(error, "not a name for a folder");
  CHECK_EQ(list(), "file-file=old\nfile-folder=old\nfolder-file/\n"
                   "folder-file/old.nib=old\nfolder-folder/\n"
                   "folder-folder/old.nib=old\n");
}

TEST("a folder that is not ours is neither replaced nor removed") {
  write("folder/other", "theirs");
  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  CHECK(!publisher.publish({file(path("first"), "new")},
                           {folder("folder", "new")}, error));
  CHECK_EQ(error, "\"" + path("folder") + "\" is not a compiled storyboard");
  CHECK(!publisher.publish({file(path("folder"), "new")}, error));
  CHECK_EQ(error, "\"" + path("folder") + "\" is not a compiled storyboard");
  publisher.removeStale({path("folder"), path("folder/")});
  CHECK_EQ(list(), "folder/\nfolder/other=theirs\n");

  // Without a folder check, no folder is ours.
  util::Publisher plain({}, {}, "a catalog");
  write("empty/x", "");
  CHECK(!plain.publish({}, {folder("empty", "new")}, error));
  CHECK_CONTAINS(error, "it is a folder");
  CHECK(!plain.publish({file(path("empty"), "new")}, error));
  CHECK_CONTAINS(error, "is a directory");
  plain.removeStale({path("empty")});
  CHECK_EQ(list(), "empty/\nempty/x=\nfolder/\nfolder/other=theirs\n");
}

TEST("a folder that becomes someone else's before it is replaced stays") {
  write("folder/old.nib", "old");
  util::Publisher publisher = makeFolderPublisher();
  publisher.setBeforeCommit([] { write("folder/other", "theirs"); });
  std::string error;
  CHECK(!publisher.publish({}, {folder("folder", "new")}, error));
  CHECK_CONTAINS(error, "is not a compiled storyboard");
  CHECK_EQ(list(), "folder/\nfolder/old.nib=old\nfolder/other=theirs\n");
}

TEST("a folder that appears before a product is put into place stays") {
  util::Publisher publisher({}, {}, "a catalog");
  publisher.setBeforeCommit([] { write("folder/x", "theirs"); });
  std::string error;
  CHECK(!publisher.publish({}, {folder("folder", "new")}, error));
  CHECK_EQ(error, "cannot write \"" + path("folder") + "\": it is a folder");
  CHECK_EQ(list(), "folder/\nfolder/x=theirs\n");
}

TEST("a link in place of a folder is replaced, not followed") {
  write("target/other", "theirs");
  REQUIRE(util::makeSymlink("target", path("folder")));
  REQUIRE(util::makeSymlink("target", path("file")));
  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  // With a slash at the end, the system would follow the link.
  CHECK(publisher.publish({file(path("file"), "new")},
                          {folder("folder/", "new")}, error));
  CHECK_EQ(list(), "file=new\n" + newFolderList("folder") +
                       "target/\ntarget/other=theirs\n");

  ut::removeAll(path("folder"));
  REQUIRE(util::makeSymlink("target", path("folder")));
  publisher.removeStale({path("folder/"), path("file")});
  CHECK_EQ(list(), "target/\ntarget/other=theirs\n");
}

TEST("removeStale() deletes our folders and links in them stay targets") {
  write("folder/a.nib", "old");
  write("kept/x", "");
  REQUIRE(util::makeSymlink("../kept", path("folder/link")));
  util::Publisher publisher = makeFolderPublisher();
  publisher.removeStale({path("folder"), path("missing"), path("x/..")});
  CHECK_EQ(list(), "kept/\nkept/x=\n");
}

TEST("an input inside of a product is refused and never removed") {
  write("folder/sub/input", "in");
  write("other", "old");
  REQUIRE(util::makeSymlink("folder/sub/input", path("link")));

  // By its name, through a link and by another name of the folder.
  REQUIRE(util::makeSymlink("folder", path("alias")));
  for (const char *name : {"folder/sub/input", "link", "alias/sub/input"}) {
    ut::Context context(name);
    util::Publisher publisher = makeFolderPublisher({path(name)});
    std::string error;
    CHECK(!publisher.publish({file(path("other"), "new")},
                             {folder("folder", "new")}, error));
    CHECK_EQ(error, "the output \"" + path("folder") +
                        "\" has an input or a catalog inside");
    CHECK(!publisher.publish({file(path("folder"), "new")}, error));
    publisher.removeStale({path("folder")});
    CHECK(util::isRegularFile(path("folder/sub/input")));
    CHECK(!util::isRegularFile(path("folder/a.nib")));
  }

  // A link inside of a product to an input outside of it: the name of the
  // input would go.
  REQUIRE(util::makeSymlink("../other", path("folder/to-other")));
  util::Publisher publisher = makeFolderPublisher({path("folder/to-other")});
  std::string error;
  CHECK(!publisher.publish({}, {folder("folder", "new")}, error));
  CHECK(util::isSymlink(path("folder/to-other")));

  // A protected folder inside of a product.
  util::Publisher catalogs({path("folder/sub")}, {}, "a catalog");
  catalogs.setFolderCheck(
      [](const std::string &, std::string &) { return true; });
  CHECK(!catalogs.publish({}, {folder("folder", "new")}, error));
  catalogs.removeStale({path("folder")});
  CHECK(util::isRegularFile(path("folder/sub/input")));
}

TEST("products cannot be one path or inside of each other") {
  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  CHECK(!publisher.publish({file(path("x"), "1")}, {folder("x", "2")}, error));
  CHECK_EQ(error, "two outputs are the file \"" + path("x") + "\"");
  CHECK(!publisher.publish({}, {folder("x", "1"), folder("x/", "2")}, error));
  CHECK_CONTAINS(error, "two outputs are the file");
  CHECK(!publisher.publish({file(path("x/y/z"), "1")}, {folder("x", "2")},
                           error));
  CHECK_EQ(error, "the output \"" + path("x/y/z") +
                      "\" is inside of another one");
  CHECK_EQ(list(), "");
}

TEST("a failed run removes only what it put into place") {
  // Before the second rename fails, another process replaces the first product
  // with a folder of its own, or writes into the product itself. The new time
  // is set by hand: a file system can give the new folder the number of the
  // removed one, and its clock can be too coarse to tell the two apart.
  for (const bool asFolder : {false, true}) {
    for (const bool inPlace : {false, true}) {
      ut::Context context(std::string(asFolder ? "folder" : "file") +
                          (inPlace ? ", written into" : ", replaced"));
      ut::removeAll(path("first"));
      ut::removeAll(path("third"));
      util::Publisher publisher = makeFolderPublisher();
      int renames = 0;
      publisher.setBeforeRename([&](const std::string &, const std::string &) {
        if (++renames == 1)
          return true;
        if (inPlace) {
          write(asFolder ? "first/theirs" : "first", "theirs");
        } else {
          ut::removeAll(path("first"));
          write("first/theirs", "theirs");
        }
        setTime("first", 1000000000);
        errno = EPERM;
        return false;
      });
      std::vector<File> files;
      std::vector<Folder> folders;
      // Files are put into place before folders.
      if (asFolder) {
        folders.push_back(folder("first", "new"));
        folders.push_back(folder("third", "new"));
      } else {
        files.push_back(file(path("first"), "new"));
        files.push_back(file(path("second"), "new"));
      }

      std::string error;
      CHECK(!publisher.publish(files, folders, error));
      if (!inPlace)
        CHECK_EQ(list(), "first/\nfirst/theirs=theirs\n");
      else if (!asFolder)
        CHECK_EQ(list(), "first=theirs\n");
      else
        CHECK_EQ(list(), "first/\nfirst/a.nib=new\nfirst/b.nib/\n"
                         "first/b.nib/c.nib=new\nfirst/theirs=theirs\n");
    }
  }
}

TEST("an input moved to a destination is not replaced") {
  // A folder product and a file that replaces a folder, with the input moved
  // there before the check of the commit and right before the rename.
  for (const bool asFolder : {true, false}) {
    for (const bool late : {false, true}) {
      ut::Context context(std::string(asFolder ? "folder" : "file") +
                          (late ? ", at the rename" : ", before the commit"));
      ut::removeAll(path("out"));
      write("input", "in");
      if (!asFolder)
        write("out/old.nib", "old");

      util::Publisher publisher = makeFolderPublisher({path("input")});
      const auto moveInput = [&] {
        ut::removeAll(path("out"));
        REQUIRE(platform::renameFile(path("input"), path("out")));
      };
      if (late)
        publisher.setBeforeRename(
            [&](const std::string &from, const std::string &) {
              if (from == path("out") && util::pathExists(path("input")))
                moveInput();
              return true;
            });
      else
        publisher.setBeforeCommit(moveInput);

      // Without an old folder, a folder product moves nothing away before the
      // rename that puts it into place.
      if (late && asFolder)
        write("out/old.nib", "old");

      std::string error;
      std::vector<File> files;
      std::vector<Folder> folders;
      if (asFolder)
        folders.push_back(folder("out", "new"));
      else
        files.push_back(file(path("out"), "new"));
      CHECK(!publisher.publish(files, folders, error));
      CHECK_CONTAINS(error, late ? "it was replaced by something else"
                                 : "is an input");
      CHECK_EQ(list(), "out=in\n");
    }
  }
}

TEST("a link among the products does not hide one inside of another") {
  write("target/child", "theirs");
  REQUIRE(util::makeSymlink("target", path("X.nib")));
  REQUIRE(util::makeSymlink(".", path("alias")));
  util::Publisher publisher = makeFolderPublisher();
  const std::string before = list();
  std::string error;

  for (const char *inner : {"X.nib/child", "alias/X.nib/child"}) {
    ut::Context context(inner);
    CHECK(!publisher.publish({file(path(inner), "new")},
                             {folder("X.nib", "new")}, error));
    CHECK_EQ(error, "the output \"" + path(inner) +
                        "\" is inside of another one");
    CHECK_EQ(list(), before);
  }

  // The link goes as a whole; what it leads to is not looked at.
  publisher.removeStale({path("X.nib/child"), path("X.nib")});
  CHECK_EQ(list(), "alias->.\ntarget/\ntarget/child=theirs\n");

  // The same folder by two names.
  write("Y.nib/a", "old");
  CHECK(!publisher.publish({file(path("alias/Y.nib/a"), "new")},
                           {folder("Y.nib", "new")}, error));
  CHECK_CONTAINS(error, "is inside of another one");
}

TEST("an old folder that cannot be deleted fails the run") {
  write("out/sub/old", "old");
  REQUIRE(platform::setMode(path("out/sub"), 0500));
  if (platform::removeFile(path("out/sub/old")))
    SKIP("permissions do not stop this user");

  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  CHECK(!publisher.publish({file(path("first"), "new")},
                           {folder("out", "new")}, error));
  CHECK_CONTAINS(error, "cannot remove \"" + ut::tmpDir() + "/.out.old-");

  // What stays is the old folder under its other name, and no new product.
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(path(""), names));
  REQUIRE(names.size() == 1);
  CHECK(util::startsWith(names[0], ".out.old-"));
  REQUIRE(platform::setMode(path(names[0] + "/sub"), 0700));
}

TEST("a new product that cannot be removed is named in the error") {
  util::Publisher publisher = makeFolderPublisher();
  int renames = 0;
  publisher.setBeforeRename([&](const std::string &, const std::string &) {
    if (++renames == 1)
      return true;
    REQUIRE(platform::setMode(path("first/b.nib"), 0500));
    errno = EPERM;
    return false;
  });
  std::string error;
  CHECK(!publisher.publish(
      {}, {folder("first", "new"), folder("second", "new")}, error));
  CHECK_CONTAINS(error, "cannot write \"" + path("second") + "\": ");
  if (!util::pathExists(path("first")))
    SKIP("permissions do not stop this user");
  CHECK_CONTAINS(error, "; cannot remove \"" + path("first") + "\": ");
  REQUIRE(platform::setMode(path("first/b.nib"), 0700));
}

TEST("names with a separator of Windows are refused") {
  write("sentinel", "kept");
  util::Publisher publisher = makeFolderPublisher();
  std::string error;
  for (const char *name : {"..\\sentinel", "a\\b"}) {
    ut::Context context(name);
    CHECK(!publisher.publish(
        {}, {Folder{path("out"), {file(name, "new")}}}, error));
    CHECK_CONTAINS(error, "bad file name");
    CHECK_EQ(list(), "sentinel=kept\n");
  }
}

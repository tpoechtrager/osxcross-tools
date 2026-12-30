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
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/publisher.h"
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

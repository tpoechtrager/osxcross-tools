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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "program/compile.h"

#include <string>
#include <utility>
#include <vector>

#include "appkit/compile.h"
#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/publisher.h"
#include "common/base/util/text.h"
#include "document/document.h"
#include "document/head.h"
#include "output/budget.h"
#include "output/folder-check.h"
#include "output/link.h"
#include "output/names.h"
#include "output/products.h"
#include "uikit/compile.h"

namespace program {

namespace {

std::string getAbsolute(const std::string &path) {
  return path.empty() ? path : platform::getAbsolutePath(path);
}

// The folder of a compiled storyboard; empty without one.
std::string getStoryboardPath(const Options &options) {
  if (options.compilationDirectory.empty() || options.inputs.size() != 1)
    return std::string();
  return util::joinPath(getAbsolute(options.compilationDirectory),
                        output::getStem(options.inputs[0]) + ".storyboardc");
}

// The strings files that are copied beside the NIB of a XIB.
std::string getStringsPath(const std::string &nib,
                           const std::string &language) {
  return util::joinPath(
      util::joinPath(util::getDirName(util::getDirName(nib)),
                     language + ".lproj"),
      output::getStem(nib) + ".strings");
}

util::Publisher
makePublisher(const std::vector<std::string> &inputs,
              const std::vector<std::string> &protectedFolders =
                  std::vector<std::string>()) {
  util::Publisher publisher(protectedFolders, inputs, "an input");
  publisher.setFolderCheck(output::isCompiledFolder);
  return publisher;
}

// 'font' is the file that --auto-activate-custom-fonts adds, or empty.
util::Publisher::File makePartialPlist(const Options &options,
                                       const std::string &font) {
  plist::Value info = plist::makeDict();
  if (options.activateCustomFonts && !font.empty()) {
    plist::Value fonts = plist::makeArray();
    fonts.append(plist::makeString(font));
    info.set("UIAppFonts", fonts);
  }
  return util::Publisher::File{getAbsolute(options.partialPlist),
                               util::toBytes(plist::writeXML(info))};
}

void publish(const util::Publisher &publisher,
             const std::vector<util::Publisher::File> &files,
             const std::vector<util::Publisher::Folder> &folders,
             Messages &messages) {
  std::vector<std::string> paths;
  for (const auto &file : files)
    paths.push_back(file.path);
  for (const auto &folder : folders)
    paths.push_back(folder.path);

  std::string error;
  if (!publisher.checkDistinct(paths, error) ||
      !publisher.publish(files, folders, error))
    messages.addError(std::string(), util::toSentence(error));
}

// The checks of the options against the document. False with the reason in
// 'messages'.
bool checkOptions(const Options &options, const document::Head &head,
                  const std::string &input, target::Target &target,
                  Messages &messages) {
  const std::string kind = head.storyboard ? "storyboards" : "xibs";
  std::string error;

  for (const std::string &device : options.devices)
    if (error.empty() &&
        (head.ios ? device != "iphone" && device != "ipad" : device != "mac"))
      error = std::string(head.ios ? "iOS " : "macOS ") + kind +
              " do not support target device type \"" + device + "\".";
  // An iOS document for macOS is one for Mac Catalyst.
  if (error.empty() && head.ios && !options.platform.empty())
    error = "Mac Catalyst is not supported.";
  target.platform = head.ios ? target::IOS : target::MACOS;
  if (error.empty() && options.deployment.empty())
    error = "--minimum-deployment-target is required.";
  if (error.empty()) {
    if (!target::parseVersion(options.deployment, target.deployment))
      error = "'" + options.deployment + "' is not a version.";
    else if (!head.ios && target.deployment < target::Version(10, 13))
      error = "Deployment targets below macOS 10.13 are not supported.";
    else if (head.ios && target.deployment < target::Version(12, 0))
      error = "Deployment targets below iOS 12.0 are not supported.";
    else if (target.deployment >= target::Version(28, 0))
      target.deployment = target::Version(27, 0);
  }

  if (error.empty() && head.storyboard &&
      (options.compilationDirectory.empty() || !options.compile.empty()))
    error = "Storyboards are only compiled with --compilation-directory.";
  if (error.empty() && !head.storyboard &&
      (options.compile.empty() || !options.compilationDirectory.empty()))
    error = "XIB documents are only compiled with --compile.";
  if (error.empty() && head.storyboard &&
      !util::isDirectory(options.compilationDirectory))
    error = "The compilation directory does not exist.";

  // With the document or the output in Base.lproj the strings are
  // localizable. Documents of other language folders are not measured.
  const std::string folder =
      util::getBaseName(util::getDirName(platform::getAbsolutePath(input)));
  std::string outputFolder;
  if (head.storyboard && !options.compilationDirectory.empty())
    outputFolder =
        util::getBaseName(getAbsolute(options.compilationDirectory));
  else if (!head.storyboard && !options.compile.empty())
    outputFolder =
        util::getBaseName(util::getDirName(getAbsolute(options.compile)));
  target.localized = folder == "Base.lproj" || outputFolder == "Base.lproj";
  if (error.empty() && folder != "Base.lproj" &&
      util::endsWith(folder, ".lproj"))
    error = "Documents in " + folder + " are not supported.";

  if (error.empty() && !options.strings.empty() &&
      outputFolder != "Base.lproj")
    error = "Companion strings files can only be specified for "
            "base-localized documents.  The output path directory does not "
            "end with Base.lproj.";

  if (error.empty())
    return true;
  messages.addError(platform::getAbsolutePath(input), error);
  return false;
}

// Compiles for each system. False if the document is refused.
bool compileAll(document::Document &document, target::Target &target,
                std::vector<output::Compiled> &results,
                Messages &messages) {
  document::Problems problems;
  for (const target::Version &runtime : target::getRuntimes(target)) {
    target.runtime = runtime;
    document.beginPass();
    output::Compiled compiled;
    compiled.platform = target.platform;
    compiled.runtime = runtime;
    const bool compiledAll =
        target.platform == target::IOS
            ? uikit::compile(document, target, compiled.result, problems)
            : appkit::compile(document, target, compiled.result, problems);
    if (takeOutcome(compiledAll, problems))
      document.reportUnread(problems);
    if (!problems.empty()) {
      messages.addProblems(problems.get());
      return false;
    }
    results.push_back(std::move(compiled));
  }
  output::removeRepeated(results);
  return true;
}

void writeProducts(const Options &options, const document::Head &head,
                   const std::vector<output::Compiled> &results,
                   Messages &messages) {
  const std::string input = platform::getAbsolutePath(options.inputs[0]);
  std::vector<std::string> inputs(1, input);
  std::vector<util::Publisher::File> files;
  std::vector<util::Publisher::Folder> folders;

  if (head.storyboard)
    folders.push_back(
        output::makeStoryboard(getStoryboardPath(options), results));
  else
    output::addXib(getAbsolute(options.compile), results, files, folders);

  output::Budget budget;
  bool fits = budget.take(output::getSize(files, folders));
  std::vector<output::StringsFile> strings = options.strings;
  for (output::StringsFile &file : strings) {
    file.path = getAbsolute(file.path);
    inputs.push_back(file.path);
    util::Bytes data;
    if (!util::readRegularFile(file.path, data, document::Document::MaxSize,
                               true)) {
      messages.addError(file.path, "The strings file cannot be read.");
      return;
    }
    if (!head.storyboard) {
      fits = fits && budget.take(data.size());
      const std::string copy =
          getStringsPath(getAbsolute(options.compile), file.language);
      if (fits)
        files.push_back(util::Publisher::File{copy, std::move(data)});
    }
  }
  if (head.storyboard && !strings.empty()) {
    const util::Bytes list =
        util::toBytes(output::writeStringsList(strings));
    fits = fits && budget.take(list.size());
    folders[0].files.push_back(
        util::Publisher::File{"StringsFiles.plist", list});
  }
  if (!options.partialPlist.empty()) {
    files.push_back(makePartialPlist(options, head.customFont));
    fits = fits && budget.take(files.back().data.size());
  }
  if (!fits) {
    messages.addError(input, "The output is too large.");
    return;
  }

  // The publisher does not create the folders of the languages.
  if (!head.storyboard)
    for (const output::StringsFile &file : strings)
      util::makeDirectories(util::getDirName(
          getStringsPath(getAbsolute(options.compile), file.language)));

  publish(makePublisher(inputs), files, folders, messages);
}

} // unnamed namespace

bool takeOutcome(bool compiled, document::Problems &problems) {
  if (!compiled && problems.empty())
    problems.add("Internal error: the document was not compiled, without a "
                 "reason.");
  return compiled;
}

void compileDocument(const Options &options, Messages &messages) {
  if (options.inputs.size() != 1) {
    messages.addError(std::string(),
                      "Only one document at a time is supported.");
    return;
  }
  const std::string input = platform::getAbsolutePath(options.inputs[0]);
  const std::string name = util::getBaseName(input);
  if (!util::pathExists(input)) {
    messages.addError(input, "Interface Builder could not open the document "
                             "\"" + name + "\" because it does not exist.");
    return;
  }
  util::Bytes data;
  if (!util::readRegularFile(input, data, document::Document::MaxSize, true)) {
    messages.addError(input, "Interface Builder could not read the document "
                             "\"" + name + "\".");
    return;
  }
  if (!output::isFileName(name)) {
    messages.addError(input, "The name of the document is not supported.");
    return;
  }

  messages.openDocument(input);
  document::Document document;
  document::Problems problems;
  document::Head head;
  if (!document.parse(data, problems) ||
      !document::readHead(document, problems, head)) {
    messages.addProblems(problems.get());
    return;
  }

  target::Target target;
  target.module = options.module;
  if (!checkOptions(options, head, options.inputs[0], target, messages))
    return;

  std::vector<output::Compiled> results;
  if (!compileAll(document, target, results, messages))
    return;
  std::string error;
  if (head.storyboard ? !output::checkStoryboard(results, error)
                      : !output::checkXib(results, error)) {
    messages.addError(input, util::toSentence(error));
    return;
  }
  writeProducts(options, head, results, messages);
}

void linkStoryboards(const Options &options, Messages &messages) {
  if (!options.compile.empty() || !options.compilationDirectory.empty() ||
      !options.strings.empty()) {
    messages.addError(std::string(),
                      "--link cannot be used with options that compile.");
    return;
  }

  const std::string directory = getAbsolute(options.link);
  output::Linked linked;
  for (const std::string &input : options.inputs) {
    std::string error;
    if (!output::addLinked(platform::getAbsolutePath(input), directory, linked,
                           error)) {
      messages.addError(platform::getAbsolutePath(input),
                        util::toSentence(error));
      return;
    }
  }

  if (!options.partialPlist.empty())
    linked.files.push_back(makePartialPlist(options, std::string()));
  for (const auto &folder : linked.folders)
    util::makeDirectories(util::getDirName(folder.path));
  for (const auto &file : linked.files)
    util::makeDirectories(util::getDirName(file.path));
  publish(makePublisher(linked.inputs, linked.protectedFolders), linked.files,
          linked.folders, messages);
}

void removeProducts(const Options &options) {
  std::vector<std::string> paths, inputs, protectedFolders;
  for (const std::string &input : options.inputs) {
    const std::string path = platform::getAbsolutePath(input);
    inputs.push_back(path);
    if (util::isDirectory(path))
      protectedFolders.push_back(path);
  }
  if (!options.compile.empty())
    paths.push_back(getAbsolute(options.compile));
  if (!getStoryboardPath(options).empty())
    paths.push_back(getStoryboardPath(options));
  if (!options.partialPlist.empty())
    paths.push_back(getAbsolute(options.partialPlist));
  for (const output::StringsFile &file : options.strings) {
    inputs.push_back(getAbsolute(file.path));
    if (!options.compile.empty())
      paths.push_back(
          getStringsPath(getAbsolute(options.compile), file.language));
  }
  // What linking writes follows from the compiled storyboards, not from the
  // names of the inputs.
  if (!options.link.empty()) {
    output::Linked linked;
    for (const std::string &input : options.inputs) {
      std::string ignored;
      output::addLinked(platform::getAbsolutePath(input),
                        getAbsolute(options.link), linked, ignored);
    }
    paths.insert(paths.end(), linked.products.begin(), linked.products.end());
    inputs.insert(inputs.end(), linked.inputs.begin(), linked.inputs.end());
  }
  makePublisher(inputs, protectedFolders).removeStale(paths);
}

} // namespace program

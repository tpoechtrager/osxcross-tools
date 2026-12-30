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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "program/program.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/base/util/publisher.h"
#include "common/base/util/text.h"
#include "compile/compile.h"
#include "program/options.h"
#include "report/report.h"

namespace program {
namespace {

// The version of Apple's actool whose behavior is followed; build scripts read
// it.
const char *const BundleVersion = "25509";
const char *const ShortVersion = "27.3";

std::string formatVersion(const Options &options) {
  const std::string own = util::getShortCommit();

  if (!options.xml)
    return std::string("/* com.apple.actool.version */\nbundle-version: ") +
           BundleVersion + "\nshort-bundle-version: " + ShortVersion +
           "\nosxcross-version: " + own + "\n\n";

  plist::Value version = plist::makeDict();
  version.set("bundle-version", plist::makeString(BundleVersion));
  version.set("osxcross-version", plist::makeString(own));
  version.set("short-bundle-version", plist::makeString(ShortVersion));
  plist::Value root = plist::makeDict();
  root.set("com.apple.actool.version", version);
  return plist::writeXML(root);
}

// The dependencies in the format of ld64: a byte for the kind, the path and a
// NUL.
util::Bytes makeDependencies(const std::vector<std::string> &inputs,
                             const std::vector<std::string> &outputs) {
  util::Bytes data;
  const auto add = [&](uint8_t kind, const std::string &text) {
    data.push_back(kind);
    util::append(data, text);
    data.push_back(0);
  };

  add(0x00, std::string("actool-") + BundleVersion);
  for (const std::string &input : inputs)
    add(0x10, input);
  for (const std::string &output : outputs)
    add(0x40, output);
  return data;
}

// Whether the run can start: it has a directory, catalogs and a platform.
void checkRequired(const Options &options, report::Report &report) {
  if (options.catalogs.empty())
    report.error("Not enough arguments provided; where is the input document "
                 "to operate on?");

  if (report.failed())
    return;

  if (options.compileDirectory.empty())
    report.error("Compiling requires passing \"--compile [path]\".");
  if (options.platform.empty())
    report.error("Compiling requires passing \"--platform "
                 "[platform-name]\".");
  if (options.deploymentTarget.empty())
    report.error("Compiling requires passing \"--minimum-deployment-target "
                 "[value]\".");
  if (options.uikit && !options.platform.empty() &&
      options.platform != "macosx")
    report.error("\"--ui-framework-family uikit\" is for the platform "
                 "macosx.");
}

// A platform none of whose devices is asked for would get a catalog without
// the entries for every device. macOS does not look at the devices.
void checkDevices(const Options &options, report::Report &report) {
  std::vector<std::string> fitting;
  if (options.platform != "macosx")
    fitting = {"iphone", "ipad", "car"};
  else if (options.uikit)
    fitting = {"ipad", "mac"};
  else
    return;

  for (const std::string &device : options.devices)
    if (std::find(fitting.begin(), fitting.end(), device) != fitting.end())
      return;
  report.error(
      "No target device fits the platform; give " +
      std::string(options.uikit ? "ipad or mac." : "iphone, ipad or car."));
}

void setDefaultDevices(Options &options) {
  if (!options.devices.empty())
    return;
  if (options.platform != "macosx")
    options.devices = {"iphone", "ipad"};
  else if (options.uikit)
    options.devices = {"ipad", "mac"};
  else
    options.devices = {"mac"};
}

// The paths of the outputs that the options name; those of catalogs without
// one are empty.
std::vector<std::string> getOutputPaths(const Options &options) {
  std::vector<std::string> paths;
  if (!options.compileDirectory.empty())
    paths.push_back(util::joinPath(
        platform::getAbsolutePath(options.compileDirectory), "Assets.car"));
  for (const std::string *path :
       {&options.partialPlist, &options.dependencyInfo})
    if (!path->empty())
      paths.push_back(platform::getAbsolutePath(*path));
  return paths;
}

std::vector<std::string> getCatalogPaths(const Options &options) {
  std::vector<std::string> catalogs;
  for (const std::string &catalog : options.catalogs)
    catalogs.push_back(platform::getAbsolutePath(catalog));
  return catalogs;
}

bool hasSymbolOutputs(const Options &options) {
  return !options.swiftSymbols.empty() || !options.objcSymbols.empty() ||
         !options.symbolIndex.empty();
}

// Nothing is written into or removed from a catalog.
util::Publisher makePublisher(const std::vector<std::string> &catalogs,
                              const std::vector<std::string> &inputs) {
  return util::Publisher(catalogs, inputs, "a catalog");
}

// Writes all files or none, and reports why.
bool publish(const util::Publisher &publisher,
             const std::vector<util::Publisher::File> &files,
             report::Report &report) {
  std::string error;
  if (publisher.publish(files, error))
    return true;
  report.error(util::toSentence(error));
  return false;
}

bool checkDistinct(const util::Publisher &publisher,
                   const std::vector<std::string> &paths,
                   report::Report &report) {
  std::string error;
  if (publisher.checkDistinct(paths, error))
    return true;
  report.error(util::toSentence(error));
  return false;
}

// Writes the files with the asset symbols, which actool does instead of
// compiling.
void writeSymbols(const Options &options,
                  const std::vector<std::string> &catalogs,
                  report::Report &report, std::vector<std::string> &written) {
  compile::Compilation compilation;
  compile::compileCatalogs(options, catalogs, report, compilation);

  const util::Publisher publisher = makePublisher(catalogs, compilation.inputs);
  const std::vector<std::string> &names = options.symbolFrameworks;
  const auto has = [&](const char *name) {
    return names.empty() ||
           std::find(names.begin(), names.end(), name) != names.end();
  };

  std::vector<util::Publisher::File> files;
  std::vector<std::string> paths;
  const auto add = [&](const std::string &path, const std::string &text) {
    paths.push_back(platform::getAbsolutePath(path));
    files.push_back({paths.back(), util::Bytes(text.begin(), text.end())});
  };
  if (!options.symbolIndex.empty()) {
    std::vector<std::string> skipped;
    add(options.symbolIndex,
        compile::makeSymbolIndex(compilation.assets, &skipped));
    for (const std::string &name : skipped)
      report.notice("", "The asset \"" + util::escape(name) +
                            "\" is left out of the symbol index: its path "
                            "has characters that XML cannot hold.");
  }
  if (!options.objcSymbols.empty())
    add(options.objcSymbols,
        compile::makeObjcSymbols(compilation.assets, options.bundleIdentifier));
  if (!options.swiftSymbols.empty()) {
    std::vector<std::string> dropped;
    add(options.swiftSymbols,
        compile::makeSwiftSymbols(
            compilation.assets, options.symbolExtensions,
            {has("AppKit"), has("UIKit"), has("SwiftUI")},
            options.targetMajor <
                (options.platform == "macosx" && !options.uikit ? 14u : 17u),
            &dropped));
    for (const std::string &name : dropped)
      report.notice("", "The asset \"" + util::escape(name) +
                            "\" has no Swift symbol: a namespace has the "
                            "same name.");
  }

  if (!report.failed() && checkDistinct(publisher, paths, report) &&
      publish(publisher, files, report))
    written = paths;
  if (report.failed())
    publisher.removeStale(paths);
}

// Returns whether the output files were compiled and written.
void compileAndWrite(Options &options, report::Report &report,
                     std::vector<std::string> &written) {
  const std::string directory =
      platform::getAbsolutePath(options.compileDirectory);

  const std::vector<std::string> catalogs = getCatalogPaths(options);

  if (hasSymbolOutputs(options)) {
    // Apple's actool compiles as usual without the identifier.
    if (!options.bundleIdentifier.empty()) {
      writeSymbols(options, catalogs, report, written);
      return;
    }
    report.notice("", "Asset symbols are generated only with "
                      "--bundle-identifier.");
  }

  if (!util::isDirectory(directory)) {
    report.error("The output directory \"" + util::escape(directory) +
                 "\" does not exist.");
    makePublisher(catalogs, {}).removeStale(getOutputPaths(options));
    return;
  }

  const std::string car = util::joinPath(directory, "Assets.car");
  std::string partial, dependencies;
  if (!options.partialPlist.empty())
    partial = platform::getAbsolutePath(options.partialPlist);
  if (!options.dependencyInfo.empty())
    dependencies = platform::getAbsolutePath(options.dependencyInfo);

  compile::Compilation compilation;
  compile::compileCatalogs(options, catalogs, report, compilation);

  const util::Publisher publisher = makePublisher(catalogs, compilation.inputs);
  std::vector<std::string> paths = {car};
  if (!partial.empty())
    paths.push_back(partial);

  std::vector<std::string> all = getOutputPaths(options);
  for (const compile::LooseFile &file : compilation.loose)
    all.push_back(util::joinPath(directory, file.name));

  if (!report.failed() && checkDistinct(publisher, all, report)) {
    std::vector<util::Publisher::File> files;
    if (!partial.empty()) {
      const std::string text = plist::writeXML(compilation.partialPlist);
      files.push_back({partial, util::Bytes(text.begin(), text.end())});
      written.push_back(partial);
    }
    if (!compilation.car.empty()) {
      files.push_back({car, std::move(compilation.car)});
      written.push_back(car);
    } else {
      // A catalog of an earlier run is not the one of this run.
      publisher.removeStale({car});
    }
    // An icon that an earlier run wrote is not the one of this run.
    std::vector<std::string> stale;
    for (const std::string &name : compilation.iconNames) {
      const auto same = [&](const compile::LooseFile &file) {
        return file.name == name;
      };
      if (name.find('/') == std::string::npos &&
          std::none_of(compilation.loose.begin(), compilation.loose.end(),
                       same))
        stale.push_back(util::joinPath(directory, name));
    }
    publisher.removeStale(stale);
    // actool keeps the icon of an earlier run with another --app-icon, and so
    // does this: the file can be anyone's.
    for (const std::string &name : compilation.otherIconNames)
      if (util::pathExists(util::joinPath(directory, name)))
        report.notice("", "\"" + util::escape(name) +
                              "\" in the output directory is named after an "
                              "app icon that is not selected; it is not "
                              "removed.");
    for (compile::LooseFile &file : compilation.loose) {
      const std::string path = util::joinPath(directory, file.name);
      files.push_back({path, std::move(file.data)});
      written.push_back(path);
    }
    if (!dependencies.empty())
      files.push_back(
          {dependencies, makeDependencies(compilation.inputs, written)});
    publish(publisher, files, report);
  }

  if (report.failed()) {
    written.clear();
    for (const std::string &name : compilation.looseNames)
      if (name.find('/') == std::string::npos)
        paths.push_back(util::joinPath(directory, name));
    if (!dependencies.empty())
      paths.push_back(dependencies);
    publisher.removeStale(paths);
  }
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::istream &, std::ostream &out,
        std::ostream &) {
  report::Report report;
  Options options;
  parseOptions(args, options, report);

  if (options.version && !report.failed()) {
    out << formatVersion(options);
    return 0;
  }

  checkRequired(options, report);
  if (!report.failed()) {
    setDefaultDevices(options);
    checkDevices(options, report);
  }

  std::vector<std::string> written;
  const bool compiled = !report.failed();
  if (compiled)
    compileAndWrite(options, report, written);
  else
    // The files of an earlier run are not those of this one.
    makePublisher(getCatalogPaths(options), {})
        .removeStale(getOutputPaths(options));

  out << report.format({options.xml, options.warnings}, compiled, written);
  return report.failed() ? 1 : 0;
}

} // namespace program

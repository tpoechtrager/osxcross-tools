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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/lion.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/gzip-cpio.h"
#include "common/formats/archive/hashing-source.h"
#include "common/formats/archive/xar.h"
#include "extract/index.h"
#include "extract/plan-run.h"
#include "sdk/path.h"

namespace extract {

namespace {

const char *const AppPath = "Applications/Install Xcode.app";
const char *const PackagesPath =
    "Applications/Install Xcode.app/Contents/Resources/Packages/";
// How many entries are looked at to tell an installer from other packages.
const size_t ProbeEntries = 16;
// How many names are tried for the temporary file of a package.
const unsigned MaxPartialAttempts = 100;

// A package that was found in the payload.
struct FoundPackage {
  FoundPackage() : size(0) {}

  std::string name;
  uint64_t size;
  std::string partial; // where its data was written, or empty
};

// The files that were written while the payload was read, under names that
// the plan has not seen yet. A file is renamed to its final name by the
// writer; what is left is deleted, so that an error or a plan without the
// package leaves nothing in the output directory.
class PartialFiles {
public:
  PartialFiles() {}
  ~PartialFiles() {
    for (const std::string &path : paths)
      platform::removeFile(path);
  }

  PartialFiles(const PartialFiles &) = delete;
  PartialFiles &operator=(const PartialFiles &) = delete;

  void add(const std::string &path) { paths.push_back(path); }

  void release(const std::string &path) {
    paths.erase(std::remove(paths.begin(), paths.end(), path), paths.end());
  }

private:
  std::vector<std::string> paths;
};

// Looks at the first entries: is Install Xcode.app in the payload?
class Probe : public archive::CpioHandler {
public:
  Probe() : count(0), found(false) {}

  Action entry(const archive::CpioEntry &e) override {
    const std::string path = sdk::stripDotSlash(e.name);

    if (path == AppPath) {
      found = true;
      return STOP;
    }

    return ++count >= ProbeEntries ? STOP : SKIP_DATA;
  }

  size_t count;
  bool found;
};

// Takes the installer packages of the SDKs out of the payload. With an output
// directory it writes each of them to a file of its own as the data comes, so
// that no package is held in memory.
class Scan : public archive::CpioHandler {
public:
  Scan(const std::string &outputDir, PartialFiles &partials)
      : outputDir(outputDir), partials(partials), current(nullptr) {}

  Action entry(const archive::CpioEntry &e) override {
    current = nullptr;
    const std::string path = sdk::stripDotSlash(e.name);
    const size_t prefix = strlen(PackagesPath);

    if (!e.isRegular() || path.compare(0, prefix, PackagesPath) != 0 ||
        path.find('/', prefix) != std::string::npos ||
        !sdk::isSdkPackageName(path.substr(prefix)))
      return SKIP_DATA;

    // The names are the packages of the SDKs; there are two in the
    // installers that exist. Entries are counted as they arrive, as the
    // payload is large and a package can be empty.
    if (packages.size() >= MaxInstallerPackages) {
      error = "more installer packages than this tool handles";
      return STOP;
    }

    packages.emplace_back();
    FoundPackage &package = packages.back();
    package.name = path.substr(prefix);
    package.size = e.size;

    if (outputDir.empty())
      return SKIP_DATA;

    if (!createPartial(package.name, package.partial)) {
      error = "cannot create a file for " + package.name + " in " + outputDir;
      return STOP;
    }

    current = &package;
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    if (writer.write(bytes, size))
      return true;

    error = "cannot write " + current->partial;
    return false;
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (current == nullptr)
      return true;

    const std::string partial = current->partial;
    current = nullptr;

    if (writer.close())
      return true;

    error = "cannot write " + partial;
    return false;
  }

  std::vector<FoundPackage> packages;
  std::string error;

private:
  // Creates a file that did not exist before and keeps it open in 'writer'.
  // Only the files that this call made are registered for deletion, so a
  // file of the same name (or a symbolic link) in the directory is never
  // truncated, followed or removed.
  bool createPartial(const std::string &name, std::string &path) {
    for (unsigned attempt = 0; attempt < MaxPartialAttempts; attempt++) {
      const std::string suffix =
          attempt == 0 ? std::string() : "." + std::to_string(attempt);
      const std::string candidate =
          util::joinPath(outputDir, "." + name + suffix + ".part");

      if (writer.create(candidate)) {
        partials.add(candidate);
        path = candidate;
        return true;
      }

      if (errno != EEXIST)
        return false;
    }

    return false;
  }

  std::string outputDir;
  PartialFiles &partials;
  FoundPackage *current;
  platform::FileWriter writer;
};

std::string lowerCase(std::string text) {
  for (char &c : text)
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

  return text;
}

// Puts the packages that the plan has under their names.
class LionWriter : public SdkWriter {
public:
  LionWriter(const std::vector<FoundPackage> &packages, PartialFiles &partials,
             bool force, const std::string &checked)
      : packages(packages), partials(partials), force(force),
        checked(checked), files(0), bytes(0) {}

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override {
    began = std::chrono::steady_clock::now();
    std::vector<std::string> replaced;

    for (const OutputPlan &output : plan.outputs) {
      const FoundPackage *package = nullptr;

      for (const FoundPackage &candidate : packages) {
        if (candidate.name == output.fileName)
          package = &candidate;
      }

      if (package == nullptr || package->partial.empty()) {
        error = "the package " + output.fileName + " was not written";
        return false;
      }

      const std::string path =
          util::joinPath(options.outputDir, output.fileName);

      if (!publish(package->partial, path, created, replaced, error))
        return false;

      partials.release(package->partial);
      bytes += package->size;
      files++;

      if (options.reporter != nullptr)
        options.reporter->line(NORMAL,
                               "Wrote " + path + " (" +
                                   util::formatBytes(package->size) +
                                   ", copied as it is)");
    }

    // Files that replaced others are not deleted if the run fails later.
    created.insert(created.end(), replaced.begin(), replaced.end());
    return true;
  }

  void report(Reporter &reporter) override {
    if (!checked.empty())
      reporter.line(NORMAL, "Checksum of the installer payload (SHA-1): " +
                                checked);

    reporter.line(VERBOSE,
                  "  Installer: " + util::plural(files, "package", "packages") +
                      ", " + util::formatBytes(bytes) + " written, " +
                      util::formatSeconds(secondsSince(began)));
  }

private:
  // Gives 'partial' the name 'path'. Without -f the name is taken first, by
  // creating an empty file, which fails if anything is there (runPlan()
  // checked before, but the directory may have changed since); with -f the
  // file is replaced by a rename, so the old one is never missing. A file
  // that did not exist before goes into 'created', which a failed run
  // deletes, a replaced one into 'replaced', which it keeps: its old content
  // is gone, and the new file is complete and verified.
  bool publish(const std::string &partial, const std::string &path,
               std::vector<std::string> &created,
               std::vector<std::string> &replaced, std::string &error) {
    bool existed = true;

    if (!force) {
      platform::FileWriter reserve;

      if (!reserve.create(path) || !reserve.close()) {
        error = errno == EEXIST ? path + " exists (use -f to overwrite it)"
                                : "cannot create " + path;
        return false;
      }

      existed = false;
      created.push_back(path);
    } else if (!util::pathExists(path)) {
      existed = false;
      created.push_back(path);
    }

    if (!platform::renameFileOver(partial, path)) {
      error = "cannot create " + path;
      return false;
    }

    if (existed)
      replaced.push_back(path);

    return true;
  }

  const std::vector<FoundPackage> &packages;
  PartialFiles &partials;
  bool force;
  std::string checked;
  uint64_t files;
  uint64_t bytes;
  std::chrono::steady_clock::time_point began;
};

} // unnamed namespace

bool processLionInstaller(const image::HfsVolume &volume,
                          const std::vector<image::HfsEntry> &candidates,
                          const archive::FileSource &file,
                          const std::string &path,
                          const RunOptions &options, std::ostream &out,
                          Reporter &report,
                          std::chrono::steady_clock::time_point started,
                          bool &recognized, std::string &error) {
  recognized = false;

  for (const image::HfsEntry &candidate : candidates) {
    image::HfsFileSource package(volume, candidate);
    archive::XarReader xar;
    std::string ignored;

    if (!xar.open(package, ignored))
      continue;

    const archive::XarFile *payload = nullptr;

    for (const archive::XarFile &member : xar.files()) {
      if (member.hasData && member.encoding == archive::XarFile::STORED &&
          (member.path == "Payload" || util::endsWith(member.path, "/Payload")))
        payload = &member;
    }

    uint64_t offset, length;

    if (payload == nullptr || !xar.dataRange(*payload, offset, length, ignored))
      continue;

    archive::SliceSource content(package, offset, length);
    Probe probe;

    if (!archive::readGzipCpio(content, probe, ignored) || !probe.found)
      continue;

    recognized = true;
    report.line(VERBOSE, "  " + candidate.path + ": the installer of Xcode, " +
                             util::formatBytes(length) + " of payload (gzip)");

    // A check that was asked for must be possible: the checksum of the
    // gzip stream does not say that the payload is the one that was
    // archived.
    const bool checkable = payload->archivedChecksum.size() == 40 &&
                           lowerCase(payload->archivedChecksumStyle) == "sha1";

    if (options.verify && !checkable) {
      error = path + ": the installer payload has no SHA-1 checksum that "
                     "can be verified (use --no-verify to read it anyway)";
      return false;
    }

    // One pass over the payload: the sizes of the packages, and their data if
    // they are going to be written (each into a file of its own, which gets
    // its name when the plan is known). The SHA-1 of the payload is computed
    // from the bytes that are read.
    archive::HashingSource hashed(content, crypto::SHA1);
    PartialFiles partials;
    bool wanted = false;

    for (const std::string &platform : options.platforms)
      wanted = wanted || platform == "MacOSX";

    const bool writing = !options.list && wanted;

    if (writing && !util::makeDirectories(options.extract.outputDir)) {
      error = path + ": cannot make the directory " +
              options.extract.outputDir;
      return false;
    }

    Scan scan(writing ? options.extract.outputDir : std::string(), partials);
    {
      PhaseNotice notice(report, "Reading the installer",
                         archive::bytesReadFromNow(file), file.size());

      if (!archive::readGzipCpio(hashed, scan, error)) {
        error = path + ": " + (scan.error.empty() ? error : scan.error);
        return false;
      }
    }

    if (!scan.error.empty()) {
      error = path + ": " + scan.error;
      return false;
    }

    std::string checked;

    if (options.verify) {
      std::string digest;

      if (!hashed.finish(digest, error)) {
        error = path + ": " + error;
        return false;
      }

      if (digest != lowerCase(payload->archivedChecksum)) {
        error = path + ": the checksum of the installer payload is wrong";
        return false;
      }

      checked = "ok";
    } else {
      report.line(NORMAL, "Checksum of the installer payload: not checked "
                          "(--no-verify)");
    }

    Index index;

    for (const FoundPackage &found : scan.packages) {
      PackageFile entry;
      entry.name = found.name;
      entry.size = found.size;
      index.packages.push_back(entry);
    }

    LionWriter writer(scan.packages, partials, options.force, checked);
    return runPlan(path, index, options, out, report, started, writer, error);
  }

  return false;
}

} // namespace extract

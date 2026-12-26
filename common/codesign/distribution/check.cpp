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

#include "common/codesign/distribution/check.h"

#include <algorithm>
#include <cerrno>
#include <initializer_list>
#include <map>
#include <set>
#include <vector>

#include "common/base/macho/file.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/bundle/bundle.h"
#include "common/codesign/bundle/verify.h"
#include "common/codesign/distribution/code.h"

namespace distribution {

namespace {

// More lines than these about one bundle do not help.
constexpr size_t MaxDetails = 20;

bool failWithErrno(const std::string &path, std::string &error) {
  error = path + ": " + platform::getErrorMessage(errno);
  return false;
}

bool hasExtension(const std::string &path,
                  std::initializer_list<const char *> extensions) {
  const std::string name = util::asciiLower(util::getBaseName(path));

  for (const char *extension : extensions) {
    if (util::endsWith(name, extension))
      return true;
  }

  return false;
}

// Directories with an Info.plist are no bundles of code everywhere, so a
// bundle without Contents/ and Versions/ is recognized by its name, too.
bool isBundle(const std::string &path) {
  return util::isRegularFile(util::joinPath(path, "Contents/Info.plist")) ||
         util::isDirectory(util::joinPath(path, "Versions/Current")) ||
         (hasExtension(path, {".app", ".appex", ".framework", ".bundle",
                              ".xpc", ".plugin", ".kext", ".dext",
                              ".systemextension"}) &&
          (util::isRegularFile(util::joinPath(path, "Info.plist")) ||
           util::isRegularFile(
               util::joinPath(path, "Resources/Info.plist"))));
}

// The statuses that checkMachO() reports for the main executable.
bool isAboutExecutable(verify::Status status) {
  switch (status) {
  case verify::NOT_SIGNED:
  case verify::INVALID:
  case verify::UNSUPPORTED_SIGNATURE:
  case verify::UNTRUSTED:
  case verify::EXPIRED:
  case verify::INVALID_INFO_PLIST:
  case verify::BAD_MAIN_EXECUTABLE:
  case verify::UNSUITABLE:
    return true;
  default:
    return false;
  }
}

struct BundleItem {
  std::string path;
  bool nested; // in another bundle
  bool hasCode; // the main code is a Mach-O file
};

struct FileItem {
  std::string path;
  bool inMacOS;
};

class Checker {
public:
  Checker(const std::string &root, const verify::RootPredicate &isAppleRoot,
          Report &report)
      : root(root), realRoot(util::getRealPath(root)),
        isAppleRoot(isAppleRoot), report(report) {}

  bool run(std::string &error) {
    platform::FileInfo info;

    if (!platform::getFileInfo(root, true, info))
      return failWithErrno(root, error);

    if (info.type == platform::FILE_DIRECTORY) {
      if (!walk(root, /*nested=*/false, /*inMacOS=*/false, error))
        return false;
    } else if (info.type == platform::FILE_REGULAR) {
      findBundleOfFile();
      files.push_back(FileItem{root, false});
    } else {
      error = root + ": not a file or directory";
      return false;
    }

    for (const FileItem &file : files) {
      if (!checkFile(file, error))
        return false;
    }

    report.bundles += bundles.size();

    for (size_t i = 0; i < bundles.size(); ++i) {
      if (!bundles[i].nested)
        checkOuterBundle(i);
    }

    return true;
  }

private:
  bool walk(const std::string &dir, bool nested, bool inMacOS,
            std::string &error) {
    if (hasExtension(dir, {".dsym"})) {
      report.add(DebugInformation, dir);
      return true;
    }

    bundle::Bundle bundle;
    std::string ignored;

    if (isBundle(dir) && bundle::openBundle(dir, "", bundle, ignored)) {
      bundles.push_back(BundleItem{dir, nested, !bundle.detached});
      nested = true;
      inMacOS = false;
      addMainCode(bundle);
      addVersions(bundle);

      if (!bundle.shallow && !bundle.versioned)
        macOSDirs.insert(util::joinPath(bundle.contentDir, "MacOS"));
    }

    std::vector<platform::DirectoryEntry> entries;

    if (!platform::listDirectory(dir, entries))
      return failWithErrno(dir, error);

    for (const platform::DirectoryEntry &entry : entries) {
      const std::string path = util::joinPath(dir, entry.name);

      if (entry.type == platform::FILE_REGULAR) {
        files.push_back(FileItem{path, inMacOS});
      } else if (entry.type == platform::FILE_DIRECTORY) {
        if (!walk(path, nested, inMacOS || macOSDirs.count(path) != 0, error))
          return false;
      }
    }

    return true;
  }

  void addMainCode(const bundle::Bundle &bundle) {
    if (!bundle.detached && !bundle.executablePath.empty())
      mainCode[util::getRealPath(bundle.executablePath)] =
          bundle.infoPlistData;
  }

  void addVersions(const bundle::Bundle &bundle) {
    if (!bundle.versioned)
      return;

    std::vector<std::string> names;
    util::listDirectory(util::joinPath(bundle.root, "Versions"), names);

    for (const std::string &name : names) {
      bundle::Bundle version;
      std::string ignored;

      if (bundle::openBundle(bundle.root, name, version, ignored))
        addMainCode(version);
    }
  }

  // The signature of the main executable of an app seals its Info.plist,
  // also when only the executable is checked.
  void findBundleOfFile() {
    const std::string dir = util::getDirName(realRoot);

    for (const std::string &path :
         {dir, util::getDirName(util::getDirName(dir))}) {
      bundle::Bundle bundle;
      std::string ignored;

      if (isBundle(path) && bundle::openBundle(path, "", bundle, ignored))
        addMainCode(bundle);
    }
  }

  bool checkFile(const FileItem &file, std::string &error) {
    platform::FileReader reader;
    util::Bytes head(4096);
    size_t count = 0;

    if (!reader.open(file.path) ||
        !reader.read(0, head.data(), head.size(), count))
      return failWithErrno(file.path, error);

    head.resize(count);
    const std::string start = util::toString(head);

    if (macho::isMachO(head)) {
      util::Bytes data;

      if (!util::readRegularFile(file.path, data))
        return failWithErrno(file.path, error);

      const auto main = mainCode.find(util::getRealPath(file.path));
      checkMachO(file.path, data,
                 main == mainCode.end() ? nullptr : &main->second, isAppleRoot,
                 report);
    } else if (util::startsWith(start, "!<arch>\n")) {
      report.add(StaticLibraries, file.path);
    } else if (util::startsWith(start, "#!")) {
      report.add(Scripts, file.path);
    } else if (util::startsWith(start, "xar!") ||
               hasExtension(file.path, {".jar", ".war", ".zip", ".whl",
                                        ".dmg", ".pkg", ".tar", ".tgz",
                                        ".tar.gz", ".tar.xz", ".tar.bz2",
                                        ".7z"})) {
      report.add(Archives, file.path);
    } else if (file.inMacOS) {
      report.add(FileInMacOS, file.path);
    }

    return true;
  }

  // Shows paths as they were given, not as real paths.
  std::string showPath(const std::string &text) const {
    const size_t position = text.find(realRoot);

    if (position == std::string::npos)
      return text;

    return text.substr(0, position) + root +
           text.substr(position + realRoot.size());
  }

  void addBrokenSeal(const std::string &path,
                     const std::vector<std::string> &problems) {
    std::vector<std::string> details;

    for (const std::string &problem : problems) {
      if (details.size() == MaxDetails) {
        details.push_back(std::to_string(problems.size() - MaxDetails) +
                          " more");
        break;
      }

      details.push_back(showPath(problem));
    }

    report.add(BrokenSeal, path, std::string(), details);
  }

  // Checks a bundle that is in no other one, with all nested code. The
  // check stops at the first nested code that is wrong. In this case, each
  // bundle is checked for itself to name all of them.
  void checkOuterBundle(size_t index) {
    const BundleItem &outer = bundles[index];
    bundle::VerifyResult result;
    std::string error;
    const bool valid =
        bundle::verifyBundle(outer.path, /*deep=*/true, "", getVerifyOptions(),
                             result, error) &&
        result.isValid();
    std::set<std::string> checked;

    if (valid) {
      checked.insert(util::getRealPath(outer.path));

      for (const std::string &line : result.progress) {
        static const std::string Prefix = "--validated:";

        if (util::startsWith(line, Prefix))
          checked.insert(util::getRealPath(line.substr(Prefix.size())));
      }
    }

    for (size_t i = index; i < bundles.size() &&
                           (i == index || bundles[i].nested);
         ++i) {
      const std::string &path = bundles[i].path;

      if (!checked.count(util::getRealPath(path)) &&
          !checked.count(
              util::getRealPath(util::joinPath(path, "Versions/Current"))))
        checkBundle(bundles[i]);
    }

    // A bundle whose main code is a script or missing need not be signed:
    // Apple's service accepted PowerShell.app of PowerShell 7.
    const bool unsignedScript = !outer.hasCode && error.empty() &&
                                result.subcomponent.empty() &&
                                result.code.status == verify::NOT_SIGNED;

    if (valid || unsignedScript || hasSignatureErrors(outer.path))
      return;

    // The reason was not found again.
    std::string message = error;

    if (message.empty()) {
      const char *text = verify::getMessage(result.code.status);
      message = text ? text : "a sealed resource is missing or invalid";
    }

    if (!result.subcomponent.empty())
      message = result.subcomponent + ": " + message;

    addBrokenSeal(outer.path, {message});
  }

  void checkBundle(const BundleItem &item) {
    bundle::VerifyResult result;
    std::string error;

    if (!bundle::verifyBundle(item.path, /*deep=*/false, "",
                              getVerifyOptions(), result, error)) {
      addBrokenSeal(item.path, splitLines(error));
      return;
    }

    if (!result.ownProblems.empty()) {
      addBrokenSeal(item.path, result.ownProblems);
      return;
    }

    if (result.isValid() || !result.subcomponent.empty() ||
        (isAboutExecutable(result.code.status) &&
         (item.hasCode || result.code.status == verify::NOT_SIGNED)))
      return;

    const char *text = verify::getMessage(result.code.status);
    std::vector<std::string> details(1, text ? text : "");

    if (!result.code.detail.empty())
      details.push_back(result.code.detail);

    addBrokenSeal(item.path, details);
  }

  static std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    size_t start = 0;

    while (start < text.size()) {
      const size_t end = std::min(text.find('\n', start), text.size());
      lines.push_back(text.substr(start, end - start));
      start = end + 1;
    }

    return lines;
  }

  // Whether something below 'path' was reported that makes a signature
  // invalid.
  bool hasSignatureErrors(const std::string &path) const {
    for (const Finding &finding : report.findings) {
      if ((finding.rule == &Unsigned || finding.rule == &InvalidSignature ||
           finding.rule == &CertificateExpired ||
           finding.rule == &WrongCertificate ||
           finding.rule == &BrokenSeal) &&
          (finding.path == path ||
           util::startsWith(finding.path, path + "/")))
        return true;
    }

    return false;
  }

  const std::string root;
  const std::string realRoot;
  const verify::RootPredicate &isAppleRoot;
  Report &report;
  std::vector<BundleItem> bundles; // an outer one before those in it
  std::vector<FileItem> files;
  std::set<std::string> macOSDirs; // Contents/MacOS of each bundle
  // The Info.plist of the bundle for each main executable, by real path.
  std::map<std::string, util::Bytes> mainCode;
};

} // unnamed namespace

bool check(const std::string &path, Report &report, std::string &error,
           const verify::RootPredicate &isAppleRoot) {
  // "Foo.app/" is shown as "Foo.app/Contents/...".
  std::string root = path;

  while (root.size() > 1 && root.back() == '/')
    root.pop_back();

  return Checker(root, isAppleRoot, report).run(error);
}

} // namespace distribution

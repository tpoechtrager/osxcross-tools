/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "bundle/resources.h"

#include <strings.h>

#if defined(__APPLE__) || defined(__linux__)
#include <sys/xattr.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/extattr.h>
#endif

#include <algorithm>
#include <iterator>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "bundle/changes.h"
#include "bundle/detached.h"
#include "bundle/structure.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/stream-hash.h"
#include "common/crypto/crypto.h"
#include "common/base/macho/file.h"

namespace bundle {

namespace {

// The budget for the patterns of a CodeResources file. The default rules
// need about 700.
constexpr size_t MaxPatternBudget = 1 << 17;

// A rule without a compiled expression if the pattern is invalid.
Rule makeRule(const std::string &pattern, double weight, bool omit,
              bool optional, bool nested, size_t &budget) {
  Rule rule;
  rule.pattern = pattern;
  rule.weight = weight;
  rule.omit = omit;
  rule.optional = optional;
  rule.nested = nested;
  std::shared_ptr<util::Regex> regex = std::make_shared<util::Regex>();

  if (regex->compile(pattern, budget))
    rule.regex = regex;

  return rule;
}

Rule makeRule(const std::string &pattern, double weight, bool omit,
              bool optional, bool nested) {
  size_t budget = util::Regex::DefaultBudget;
  return makeRule(pattern, weight, omit, optional, nested, budget);
}

// The resource rules of Apple's codesign (ResourceBuilder in
// libsecurity_codesigning, and TN2206).
const char *const NestedDirs =
    "^(Frameworks|SharedFrameworks|PlugIns|Plug-ins|XPCServices|Helpers|"
    "MacOS|Library/(Automator|Spotlight|LoginItems))/";

} // unnamed namespace

Rules getDefaultRules(const std::string &resources) {
  Rules result;

  if (resources.empty()) {
    result.rules = {
        makeRule("^.*", 1, false, false, false),
        makeRule("^.*\\.lproj/", 1000, false, true, false),
        makeRule("^.*\\.lproj/locversion.plist$", 1100, true, false, false),
        makeRule("^Base\\.lproj/", 1010, false, false, false),
        makeRule("^version.plist$", 1, false, false, false),
    };
    result.rules2 = {
        makeRule(".*\\.dSYM($|/)", 11, false, false, false),
        makeRule("^(.*/)?\\.DS_Store$", 2000, true, false, false),
        makeRule("^.*", 1, false, false, false),
        makeRule("^.*\\.lproj/", 1000, false, true, false),
        makeRule("^.*\\.lproj/locversion.plist$", 1100, true, false, false),
        makeRule("^Base\\.lproj/", 1010, false, false, false),
        makeRule("^Info\\.plist$", 20, true, false, false),
        makeRule("^PkgInfo$", 20, true, false, false),
        makeRule("^embedded\\.provisionprofile$", 20, false, false, false),
        makeRule("^version\\.plist$", 20, false, false, false),
    };
    return result;
  }

  result.rules = {
      makeRule("^" + resources, 1, false, false, false),
      makeRule("^" + resources + ".*\\.lproj/", 1000, false, true, false),
      makeRule("^" + resources + ".*\\.lproj/locversion.plist$", 1100, true,
               false, false),
      makeRule("^" + resources + "Base\\.lproj/", 1010, false, false, false),
      makeRule("^version.plist$", 1, false, false, false),
  };
  result.rules2 = {
      makeRule(".*\\.dSYM($|/)", 11, false, false, false),
      makeRule("^(.*/)?\\.DS_Store$", 2000, true, false, false),
      makeRule(NestedDirs, 10, false, false, true),
      makeRule("^.*", 1, false, false, false),
      makeRule("^Info\\.plist$", 20, true, false, false),
      makeRule("^PkgInfo$", 20, true, false, false),
      makeRule("^" + resources, 20, false, false, false),
      makeRule("^" + resources + ".*\\.lproj/", 1000, false, true, false),
      makeRule("^" + resources + ".*\\.lproj/locversion.plist$", 1100, true,
               false, false),
      makeRule("^" + resources + "Base\\.lproj/", 1010, false, false, false),
      makeRule("^[^/]+$", 10, false, false, true),
      makeRule("^embedded\\.provisionprofile$", 20, false, false, false),
      makeRule("^version\\.plist$", 20, false, false, false),
  };
  return result;
}

const Rule *matchRule(const std::vector<Rule> &rules,
                      const std::string &path) {
  const Rule *best = nullptr;

  for (const Rule &rule : rules) {
    if ((!best || rule.weight > best->weight) && rule.regex &&
        rule.regex->search(path))
      best = &rule;
  }

  return best;
}

namespace {

enum EntryKind { FILE_ENTRY, SYMLINK_ENTRY, NESTED_ENTRY };

struct Entry {
  EntryKind kind;
  std::string path;     // relative to the content directory
  std::string fullPath;
  const Rule *rule;
};

// The exclusions of BundleDiskRep::adjustResources() in Apple's
// libsecurity_codesigning: the signature, CodeResources (a link into it in
// old bundles; the stapled notarization ticket now), the receipt of the
// Mac App Store, and the main executable, which is the Info.plist of a
// bundle without one.
bool isExcluded(const Bundle &bundle, const std::string &path) {
  const std::string &code = bundle.executablePath.empty()
                                ? bundle.infoPlistPath
                                : bundle.executablePath;
  return path == "_CodeSignature" || path == "CodeResources" ||
         path == "_MASReceipt" ||
         util::joinPath(bundle.contentDir, path) == code;
}

bool startsAsMachO(const std::string &path) {
  platform::FileReader reader;
  util::Bytes start(8);
  size_t count = 0;

  if (!reader.open(path) ||
      !reader.read(0, start.data(), start.size(), count))
    return false;

  start.resize(count);
  return macho::isMachO(start);
}

// Apple's codesign takes objects and static archives as other files.
bool isMachOFile(const std::string &path) {
  util::Bytes data;
  // Not the whole file unless it starts like Mach-O: it can be very large.
  return util::isRegularFile(path) && startsAsMachO(path) &&
         util::readRegularFile(path, data) && macho::isMachO(data) &&
         !isObjectOrArchive(data);
}

// Walks the content directory with the rules of files2 (nestedAware) or of
// files. With 'strict', a FIFO, a socket or a device is an error, whatever the
// rules say; else it is ignored.
bool walk(const Bundle &bundle, const std::vector<Rule> &rules,
          bool nestedAware, bool strict, const std::string &dir,
          std::vector<Entry> &out, std::string &error) {
  std::vector<std::string> names;
  const std::string fullDir =
      dir.empty() ? bundle.contentDir : util::joinPath(bundle.contentDir, dir);

  if (!util::listDirectory(fullDir, names)) {
    error = fullDir + ": cannot read the directory";
    return false;
  }

  for (const std::string &name : names) {
    const std::string path = dir.empty() ? name : dir + "/" + name;
    const std::string fullPath = util::joinPath(fullDir, name);

    if (isExcluded(bundle, path))
      continue;

    const Rule *rule = matchRule(rules, path);

    platform::FileInfo info;

    if (!platform::getFileInfo(fullPath, /*followLinks=*/false, info)) {
      error = fullPath + ": " + platform::getErrorMessage(errno);
      return false;
    }

    if (info.type == platform::FILE_OTHER) {
      if (!strict)
        continue;

      error = "unsupported resource found (something not a directory, file or "
              "symlink)";
      return false;
    }

    if (info.type == platform::FILE_SYMLINK) {
      // The rules omit .DS_Store, so nothing would seal the link.
      if (!strcasecmp(name.c_str(), ".DS_Store")) {
        error = ".DS_Store files cannot be a symlink";
        return false;
      }

      if (nestedAware && rule && !rule->omit)
        out.push_back({SYMLINK_ENTRY, path, fullPath, rule});

      continue;
    }

    if (info.type == platform::FILE_DIRECTORY) {
      // Apple's codesign takes any directory with a dot in its name as a
      // nested bundle (ResourceBuilder::scan()), such as Xcode's
      // .dvtplugin and .xrplugin bundles.
      if (nestedAware && rule && rule->nested &&
          name.find('.') != std::string::npos) {
        out.push_back({NESTED_ENTRY, path, fullPath, rule});
        continue;
      }

      if (!walk(bundle, rules, nestedAware, strict, path, out, error))
        return false;

      continue;
    }

    if (!rule || rule->omit)
      continue;

    const bool nested = nestedAware && rule->nested && isMachOFile(fullPath);
    out.push_back({nested ? NESTED_ENTRY : FILE_ENTRY, path, fullPath, rule});
  }

  return true;
}

// The digests of the files, so that each file is read once for both "files"
// and "files2".
struct FileDigests {
  std::vector<uint8_t> types; // all types that either of the two needs
  std::map<std::string, std::vector<util::Bytes>> files; // by full path
};

// The entry of a file with its hash of each type, as Apple's codesign on macOS
// 26 writes it. SHA-1 alone needs no dictionary. digests[i] is of types[i].
plist::Value makeFileEntry(const std::vector<uint8_t> &types,
                           const std::vector<util::Bytes> &digests,
                           const std::vector<uint8_t> &hashTypes,
                           bool optional) {
  const auto hash = [&](uint8_t type) {
    const size_t i = static_cast<size_t>(
        std::find(types.begin(), types.end(), type) - types.begin());
    return plist::makeData(util::toString(digests[i]));
  };

  if (!optional && hashTypes.size() == 1 &&
      hashTypes.front() == signature::HashTypeSHA1)
    return hash(signature::HashTypeSHA1);

  plist::Value value = plist::makeDict();

  for (uint8_t type : {signature::HashTypeSHA1, signature::HashTypeSHA256,
                       signature::HashTypeSHA256Truncated,
                       signature::HashTypeSHA384}) {
    if (std::find(hashTypes.begin(), hashTypes.end(), type) != hashTypes.end())
      value.set(type == signature::HashTypeSHA1
                    ? "hash"
                    : "hash" + std::to_string(type),
                hash(type));
  }

  if (optional)
    value.set("optional", plist::makeBoolean(true));

  return value;
}

bool makeEntry(const Entry &entry, const std::vector<uint8_t> &hashTypes,
               const NestedCodeInfo &nested, FileDigests &digests,
               plist::Value &value, std::string &error) {
  if (entry.kind == SYMLINK_ENTRY) {
    std::string target;

    if (!util::readLink(entry.fullPath, target)) {
      error = entry.fullPath + ": cannot read the symbolic link";
      return false;
    }

    if (!util::isUTF8(target)) {
      error = entry.fullPath + ": the target of the link is not UTF-8";
      return false;
    }

    value = plist::makeDict();
    value.set("symlink", plist::makeString(target));

    if (entry.rule->optional)
      value.set("optional", plist::makeBoolean(true));

    return true;
  }

  if (entry.kind == NESTED_ENTRY) {
    util::Bytes cdHash;
    std::string requirement;

    if (!nested || !nested(entry.fullPath, cdHash, requirement, error))
      return false;

    value = plist::makeDict();
    value.set("cdhash", plist::makeData(util::toString(cdHash)));
    value.set("requirement", plist::makeString(requirement));

    if (entry.rule->optional)
      value.set("optional", plist::makeBoolean(true));

    return true;
  }

  auto found = digests.files.find(entry.fullPath);

  if (found == digests.files.end()) {
    std::vector<util::Bytes> result;

    if (!signature::hashFile(entry.fullPath, digests.types, result, error))
      return false;

    found = digests.files.emplace(entry.fullPath, std::move(result)).first;
  }

  value = makeFileEntry(digests.types, found->second, hashTypes,
                        entry.rule->optional);
  return true;
}

plist::Value rulesToPlist(const std::vector<Rule> &rules) {
  plist::Value dict = plist::makeDict();

  for (const Rule &rule : rules) {
    if (rule.weight == 1 && !rule.omit && !rule.optional && !rule.nested) {
      dict.set(rule.pattern, plist::makeBoolean(true));
      continue;
    }

    plist::Value value = plist::makeDict();

    if (rule.nested)
      value.set("nested", plist::makeBoolean(true));

    if (rule.omit)
      value.set("omit", plist::makeBoolean(true));

    if (rule.optional)
      value.set("optional", plist::makeBoolean(true));

    plist::Value weight;
    weight.type = plist::Value::REAL;
    weight.string = std::to_string(static_cast<long long>(rule.weight));
    value.set("weight", weight);
    dict.set(rule.pattern, value);
  }

  return dict;
}

// Apple's codesign takes signed and unsigned 32-bit integers and compares
// them unsigned; other numbers are an error.
bool readWeight(const plist::Value &value, double &weight) {
  if (value.type != plist::Value::INTEGER && value.type != plist::Value::REAL)
    return false;

  const double number = strtod(value.string.c_str(), nullptr);

  if (!(number >= INT32_MIN && number <= UINT32_MAX) ||
      number != std::floor(number))
    return false;

  weight = static_cast<uint32_t>(static_cast<int64_t>(number));
  return true;
}

bool readFlag(const plist::Value &value, bool &flag) {
  flag = value.boolean;
  return value.type == plist::Value::NONE ||
         value.type == plist::Value::BOOLEAN;
}

// False if a rule is one that Apple's codesign does not accept.
bool rulesFromPlist(const plist::Value &dict, std::vector<Rule> &rules,
                    std::string &detail) {
  size_t budget = MaxPatternBudget;

  for (size_t i = 0; i < dict.keys.size(); ++i) {
    const plist::Value &value = dict.values[i];
    double weight = 1;
    bool omit = false, optional = false, nested = false;
    bool ok = true;

    if (value.type == plist::Value::BOOLEAN) {
      omit = !value.boolean;
    } else {
      const plist::Value &number = value["weight"];
      ok = value.isDict() &&
           (number.type == plist::Value::NONE || readWeight(number, weight)) &&
           readFlag(value["omit"], omit) &&
           readFlag(value["optional"], optional) &&
           readFlag(value["nested"], nested);
    }

    if (ok)
      rules.push_back(makeRule(dict.keys[i], weight, omit, optional, nested,
                               budget));

    if (!ok || !rules.back().regex) {
      detail = "invalid resource rule " + dict.keys[i];
      return false;
    }
  }

  return true;
}

bool buildFiles(const Bundle &bundle, const std::vector<Rule> &rules,
                bool version2, const std::vector<uint8_t> &hashTypes,
                const NestedCodeInfo &nested, FileDigests &digests,
                plist::Value &files, bool strict, std::string &error,
                Sideband sideband = IGNORE_XATTRS) {
  std::vector<Entry> entries;

  if (!walk(bundle, rules, version2, strict, std::string(), entries, error))
    return false;

  files = plist::makeDict();

  for (const Entry &entry : entries) {
    plist::Value value;

    // CodeResources is UTF-8.
    if (!util::isUTF8(entry.path)) {
      error = entry.fullPath + ": the file name is not UTF-8";
      return false;
    }

    if (Changes::isTemporary(entry.fullPath, error))
      return false;

    if (sideband.mode != IGNORE_XATTRS && entry.kind != SYMLINK_ENTRY &&
        !checkSideband(entry.fullPath, sideband, error))
      return false;

    if (!makeEntry(entry, hashTypes, nested, digests, value, error))
      return false;

    // Value::set() searches all keys, and every path is new.
    files.keys.push_back(entry.path);
    files.values.push_back(std::move(value));
  }

  return true;
}

bool collectNested(const Bundle &bundle, bool strict,
                   std::vector<std::string> &paths, std::string &error) {
  // The rules of shallow bundles have no nested code: they seal it as
  // plain files, and Apple's codesign --deep does not sign it.
  if (bundle.resources.empty())
    return true;

  // The nested code of the seal: in NestedDirs, and directly in the content
  // directory.
  const std::vector<Rule> rules = getDefaultRules(bundle.resources).rules2;
  std::vector<Entry> entries;

  if (!walk(bundle, rules, /*nestedAware=*/true, strict, std::string(),
            entries, error))
    return false;

  for (const Entry &entry : entries) {
    if (entry.kind != NESTED_ENTRY)
      continue;

    if (Changes::isTemporary(entry.fullPath, error))
      return false;

    if (util::isDirectory(entry.fullPath)) {
      Bundle inner;
      bool ok = openBundle(entry.fullPath, std::string(), inner, error);

      if (ok && !hasOwnContents(inner)) {
        error = verify::getMessage(inner.versioned
                                       ? verify::UNSEALED_FRAMEWORK_ROOT
                                       : verify::UNSEALED_ROOT);
        ok = false;
      }

      if (!ok) {
        error += "\nIn subcomponent: " + entry.fullPath;
        return false;
      }

      if (!collectNested(inner, strict, paths, error))
        return false;
    }

    paths.push_back(entry.fullPath);
  }

  return true;
}

// SecStaticCode::validateSymlinkResource() of Apple's
// libsecurity_codesigning: an absolute link must resolve into /System/ or
// /Library/; a relative one into the innermost bundle of 'scopes' (the
// last one first) whose content directory contains the destination, to a
// path that its rules include (ResourceBuilder::includes()). Apple's
// codesign on macOS 26 accepts links to files of nested code and, with
// --deep, links of nested code into the bundle that contains it.
// getRealPath returns its input on failure. A resolved link cannot name
// itself, so this also rejects broken links and cycles.
bool validDestination(const Bundle &bundle, const std::string &path,
                      const std::string &target,
                      const std::vector<ResourceScope> &scopes) {
  const std::string link = util::joinPath(bundle.contentDir, path);
  const std::string destination = util::getRealPath(link);

  if (destination == link)
    return false;

  if (platform::isAbsolutePath(target)) {
    for (const char *allowed : {"/System/", "/Library/"}) {
      const std::string prefix = allowed;

      if (destination.size() > prefix.size() &&
          destination.compare(0, prefix.size(), prefix) == 0)
        return true;
    }

    return false;
  }

  for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
    if (destination == scope->root)
      return true;

    if (destination.compare(0, scope->root.size() + 1, scope->root + "/"))
      continue;

    // The exclusions of BundleDiskRep::adjustResources().
    const std::string relative = destination.substr(scope->root.size() + 1);

    if (relative == "_CodeSignature" ||
        relative.compare(0, 15, "_CodeSignature/") == 0 ||
        relative == "CodeResources" || relative == "_MASReceipt" ||
        relative.compare(0, 12, "_MASReceipt/") == 0)
      return false;

    const Rule *rule = matchRule(scope->rules, relative);
    return rule && !rule->omit;
  }

  return false;
}

} // unnamed namespace

bool findNestedCode(const Bundle &bundle, bool strict,
                    std::vector<std::string> &paths, std::string &error) {
  paths.clear();
  return collectNested(bundle, strict, paths, error);
}

bool findUnsignedFile(const Bundle &bundle, bool strict, std::string &path,
                      std::string &error) {
  path.clear();

  if (bundle.resources.empty())
    return true;

  // The entries point into the rules.
  const std::vector<Rule> rules = getDefaultRules(bundle.resources).rules2;
  std::vector<Entry> entries;

  if (!walk(bundle, rules, /*nestedAware=*/true, strict, std::string(),
            entries, error))
    return false;

  for (const Entry &entry : entries) {
    signature::EmbeddedSignature embedded;
    std::string ignored;

    if (entry.kind == FILE_ENTRY && entry.rule->nested &&
        readAttributeSignature(entry.fullPath, embedded, ignored) !=
            verify::VALID) {
      path = entry.fullPath;
      break;
    }
  }

  return true;
}

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
namespace {

#ifdef __linux__
const int MissingAttribute = ENODATA;
#else
const int MissingAttribute = ENOATTR;
#endif

// Never follow a resource link when inspecting or changing metadata.
ssize_t readAttribute(const char *path, const char *name, void *data,
                      size_t size) {
#ifdef __APPLE__
  return getxattr(path, name, data, size, 0, XATTR_NOFOLLOW);
#elif defined(__linux__)
  return lgetxattr(path, name, data, size);
#else
  return extattr_get_link(path, EXTATTR_NAMESPACE_USER, name, data, size);
#endif
}

bool removeAttribute(const char *path, const char *name) {
#ifdef __APPLE__
  return !removexattr(path, name, XATTR_NOFOLLOW);
#elif defined(__linux__)
  return !lremovexattr(path, name);
#else
  return !extattr_delete_link(path, EXTATTR_NAMESPACE_USER, name);
#endif
}

bool restoreAttribute(const Attribute &saved) {
  const char *path = saved.path.c_str();
  const char *name = saved.name.c_str();
  const void *data = saved.value.data();
  const size_t size = saved.value.size();
#ifdef __APPLE__
  return !setxattr(path, name, data, size, 0, XATTR_NOFOLLOW);
#elif defined(__linux__)
  return !lsetxattr(path, name, data, size, 0);
#else
  return extattr_set_link(path, EXTATTR_NAMESPACE_USER, name, data, size) ==
         static_cast<ssize_t>(size);
#endif
}

} // unnamed namespace
#endif

bool stripAttributes(const std::vector<Attribute> &attributes,
                     std::string &error) {
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
  std::vector<const Attribute *> removed;

  for (const Attribute &item : attributes) {
    if (removeAttribute(item.path.c_str(), item.name.c_str())) {
      removed.push_back(&item);
    } else if (errno != MissingAttribute) {
      error = item.path + ": " + platform::getErrorMessage(errno);

      for (const Attribute *old : removed) {
        if (!restoreAttribute(*old))
          error += "\ncannot restore " + old->name + " on " + old->path;
      }

      return false;
    }
  }
#else
  (void)attributes;
  (void)error;
#endif
  return true;
}

bool checkSideband(const std::string &path, Sideband sideband,
                   std::string &error) {
#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
  if (sideband.mode == IGNORE_XATTRS)
    return true;

#ifdef __linux__
  const char *names[] = {"user.com.apple.FinderInfo",
                         "user.com.apple.ResourceFork"};
#else
  const char *names[] = {"com.apple.FinderInfo", "com.apple.ResourceFork"};
#endif

  for (const char *name : names) {
    const ssize_t size = readAttribute(path.c_str(), name, nullptr, 0);

    if (size < 0) {
      if (errno == MissingAttribute || errno == ENOTSUP)
        continue;

      error = path + ": " + platform::getErrorMessage(errno);
      return false;
    }

    if (sideband.mode == CHECK_XATTRS) {
      error = "resource fork, Finder information, or similar detritus "
              "not allowed\nfile with invalid attached data: Disallowed "
              "xattr " +
              std::string(name) + " found on " + util::getRealPath(path);
      return false;
    }

    if (sideband.pending) {
      util::Bytes data(static_cast<size_t>(size));

      if (readAttribute(path.c_str(), name, data.data(), data.size()) != size) {
        error = path + ": cannot save " + name;
        return false;
      }

      sideband.pending->push_back({path, name, std::move(data)});
    } else if (!removeAttribute(path.c_str(), name) &&
               errno != MissingAttribute) {
      error = path + ": " + platform::getErrorMessage(errno);
      return false;
    }
  }
#else
  (void)path;
  (void)sideband;
  (void)error;
#endif
  return true;
}

bool checkMainSideband(const Bundle &bundle, Sideband sideband,
                       std::string &error) {
  return checkSideband(bundle.root, sideband, error) &&
         (bundle.executablePath.empty() ||
          checkSideband(bundle.executablePath, sideband, error));
}

bool buildCodeResources(const Bundle &bundle,
                        const std::vector<uint8_t> &hashTypes, bool strict,
                        const NestedCodeInfo &nested, util::Bytes &data,
                        std::string &error, Sideband sideband) {
  const Rules rules = getDefaultRules(bundle.resources);
  plist::Value files, files2;

  FileDigests digests;
  digests.types = hashTypes;

  if (std::find(hashTypes.begin(), hashTypes.end(),
                signature::HashTypeSHA1) == hashTypes.end())
    digests.types.push_back(signature::HashTypeSHA1);

  if (!buildFiles(bundle, rules.rules, /*version2=*/false,
                  {signature::HashTypeSHA1}, nested, digests, files, strict,
                  error) ||
      !buildFiles(bundle, rules.rules2, /*version2=*/true, hashTypes,
                  nested, digests, files2, strict, error, sideband))
    return false;

  plist::Value root = plist::makeDict();
  root.set("files", files);
  root.set("files2", files2);
  root.set("rules", rulesToPlist(rules.rules));
  root.set("rules2", rulesToPlist(rules.rules2));
  data = util::toBytes(plist::writeXML(root));
  return true;
}

bool hasWeakRules(const plist::Value &rules, bool version1,
                  const std::string &resources) {
  // BundleDiskRep::allowedResourceOmissions().
  const std::string allowed[] = {"^(.*/)?\\.DS_Store$", "^Info\\.plist$",
                                 "^PkgInfo$",
                                 "^" + resources +
                                     ".*\\.lproj/locversion.plist$"};
  const char *const all = version1 ? "^Resources/" : "^.*";
  bool coversAll = false;

  for (size_t i = 0; i < rules.keys.size(); ++i) {
    const std::string &pattern = rules.keys[i];
    const plist::Value &value = rules.values[i];

    if (pattern == all && value.type == plist::Value::BOOLEAN &&
        value.boolean) {
      coversAll = true;
      continue;
    }

    const bool omit = value.type == plist::Value::BOOLEAN
                          ? !value.boolean
                          : value["omit"].boolean;

    if (omit && std::find(std::begin(allowed), std::end(allowed),
                          pattern) == std::end(allowed))
      return true;
  }

  return !coversAll;
}

namespace {

// How an entry of files or files2 seals what it names.
enum SealKind { HASH_SEAL, SYMLINK_SEAL, NESTED_SEAL };

struct Seal {
  SealKind kind;
  const plist::Value *value;
  util::Bytes requirement; // of NESTED_SEAL
  bool optional;
};

// The entries of files or files2 as ResourceSeal of Apple's
// libsecurity_codesigning reads them. The CDHash of nested code is not looked
// at: code that satisfies the requirement may have been signed again.
bool readSeals(const plist::Value &files, std::map<std::string, Seal> &seals,
               std::string &detail) {
  for (size_t i = 0; i < files.keys.size(); ++i) {
    const plist::Value &value = files.values[i];
    const plist::Value &requirement = value["requirement"];
    const plist::Value &symlink = value["symlink"];
    const plist::Value &optional = value["optional"];
    Seal seal = {HASH_SEAL, &value, util::Bytes(), optional.boolean};
    bool ok = (value.isDict() || value.type == plist::Value::DATA) &&
              (optional.type == plist::Value::NONE ||
               optional.type == plist::Value::BOOLEAN);

    if (requirement.type != plist::Value::NONE) {
      std::string ignored;
      seal.kind = NESTED_SEAL;
      ok = ok && requirement.isString() &&
           requirements::compileExpression(requirement.string,
                                           seal.requirement, ignored);
    } else if (symlink.type != plist::Value::NONE) {
      seal.kind = SYMLINK_SEAL;
      ok = ok && symlink.isString();
    }

    if (!ok) {
      detail = "invalid entry for " + files.keys[i];
      return false;
    }

    seals[files.keys[i]] = seal;
  }

  return true;
}

// Compares the file with its hash of each type. 'valid' is false if the seal
// does not have one of them.
bool matchesHashes(const Entry &entry, const plist::Value &seal,
                   const std::vector<uint8_t> &hashTypes, bool &matches,
                   bool &valid, std::string &error) {
  std::vector<util::Bytes> digests;
  matches = !hashTypes.empty();
  valid = true;

  if (!signature::hashFile(entry.fullPath, hashTypes, digests, error))
    return false;

  for (size_t i = 0; i < hashTypes.size(); ++i) {
    const uint8_t type = hashTypes[i];
    const std::string name = "hash" + std::to_string(type);
    const plist::Value *hash = &seal[name.c_str()];

    // SHA-1 has no number, and the other types may use its name.
    if (hash->type == plist::Value::NONE || type == signature::HashTypeSHA1)
      hash = seal.type == plist::Value::DATA ? &seal : &seal["hash"];

    if (hash->type != plist::Value::DATA) {
      valid = false;
      return true;
    }

    if (hash->string != util::toString(digests[i]))
      matches = false;
  }

  return true;
}

} // unnamed namespace

bool checkCodeResources(const Bundle &bundle, const util::Bytes &data,
                        const ResourceOptions &options,
                        const NestedCodeCheck &nested, ResourceResult &result,
                        std::string &error) {
  plist::Value stored;

  if (!plist::parse(util::toString(data), stored) || !stored.isDict()) {
    error = "invalid CodeResources";
    return false;
  }

  // The order of these checks is that of Apple's codesign, which wants
  // version 1 in every file (SecStaticCode::loadResources() and
  // validateResources()).
  if (!stored["rules"].isDict() || !stored["files"].isDict()) {
    result.status = verify::NO_RESOURCES;
    return true;
  }

  const bool version1 = stored["files2"].type == plist::Value::NONE;
  const plist::Value &storedRules = stored[version1 ? "rules" : "rules2"];
  const plist::Value &files = stored[version1 ? "files" : "files2"];

  if (!storedRules.isDict() || !files.isDict()) {
    result.status = verify::INVALID_SEALED_RESOURCES;
    return true;
  }

  if (options.strict) {
    if (hasWeakRules(storedRules, version1, bundle.resources))
      result.status = verify::WEAK_RESOURCE_RULES;
    else if (version1)
      result.status = verify::WEAK_RESOURCE_ENVELOPE;

    if (result.status != verify::VALID)
      return true;
  }

  std::vector<Rule> rules;

  if (!rulesFromPlist(storedRules, rules, result.detail)) {
    result.status = verify::INVALID_RESOURCE_RULES;
    return true;
  }

  std::map<std::string, Seal> seals;

  if (!readSeals(files, seals, result.detail)) {
    result.status = verify::INVALID_SEALED_RESOURCES;
    return true;
  }

  // This bundle is the innermost scope while its nested code is checked.
  std::vector<ResourceScope> ownScopes;
  std::vector<ResourceScope> &stack =
      options.scopes ? *options.scopes : ownScopes;
  stack.push_back({util::getRealPath(bundle.contentDir), rules});
  struct Pop {
    std::vector<ResourceScope> &stack;
    ~Pop() { stack.pop_back(); }
  } pop{stack};
  std::vector<Entry> entries;

  if (!walk(bundle, rules, /*nestedAware=*/true, options.strict, std::string(),
            entries, error))
    return false;

  for (const Entry &entry : entries) {
    if (!options.strictSideband)
      break;

    // Apple's codesign on macOS 26 reads the attributes of the destination
    // of a symbolic link, and a broken link ends the check with "No such
    // file or directory". Signing does not check links.
    platform::FileInfo info;

    if (entry.kind == SYMLINK_ENTRY &&
        !platform::getFileInfo(entry.fullPath, /*followLinks=*/true, info)) {
      error = platform::getErrorMessage(errno) +
              "\nIn symbolic link: " + entry.fullPath;
      return false;
    }

    if (!checkSideband(entry.kind == SYMLINK_ENTRY
                           ? util::getRealPath(entry.fullPath)
                           : entry.fullPath,
                       CHECK_XATTRS, error))
      return false;
  }

  std::vector<std::string> added, modified, missing;

  for (const Entry &entry : entries) {
    const auto found = seals.find(entry.path);
    const bool first = added.empty() && modified.empty();

    if (found == seals.end()) {
      // Version 1 does not know symbolic links.
      if (version1 && entry.kind == SYMLINK_ENTRY)
        continue;

      added.push_back("file added: " + entry.path);
      continue;
    }

    const Seal seal = found->second;
    seals.erase(found);
    const bool isLink = entry.kind == SYMLINK_ENTRY;
    bool matches = false;

    if (isLink != (seal.kind == SYMLINK_SEAL)) {
      matches = false;
    } else if (isLink) {
      std::string target;

      if (!util::readLink(entry.fullPath, target)) {
        error = entry.fullPath + ": cannot read the symbolic link";
        return false;
      }

      matches = target == (*seal.value)["symlink"].string;

      if (matches && options.strictSymlinks &&
          !validDestination(bundle, entry.path, target, stack)) {
        matches = false;
        result.invalidSymlink = first;
      }
    } else if (seal.kind == NESTED_SEAL) {
      if (!nested(entry.fullPath, seal.requirement, matches, error))
        return false;

      if (!matches && first)
        result.nestedCodeModified = true;
    } else if (!util::isDirectory(entry.fullPath)) {
      bool valid = false;

      if (!matchesHashes(entry, *seal.value, options.hashTypes, matches, valid,
                         error))
        return false;

      if (!valid) {
        result.status = verify::INVALID_SEALED_RESOURCES;
        result.detail = "invalid entry for " + entry.path;
        return true;
      }
    }

    if (!matches)
      modified.push_back("file modified: " + entry.path);
  }

  for (const auto &seal : seals) {
    if (!seal.second.optional)
      missing.push_back("file missing: " + seal.first);
  }

  for (const std::vector<std::string> *list : {&added, &modified, &missing})
    result.problems.insert(result.problems.end(), list->begin(), list->end());

  return true;
}

} // namespace bundle

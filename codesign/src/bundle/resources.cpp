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

#if defined(__APPLE__) || defined(__linux__)
#include <sys/xattr.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/extattr.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "bundle/changes.h"
#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/codesign/bundle/detached.h"
#include "common/codesign/bundle/structure.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/stream-hash.h"

namespace bundle {

namespace {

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

bool buildFiles(const Bundle &bundle, const std::vector<Rule> &rules,
                bool version2, const std::vector<uint8_t> &hashTypes,
                const NestedCodeInfo &nested, FileDigests &digests,
                plist::Value &files, bool strict, std::string &error,
                Sideband sideband = IGNORE_XATTRS) {
  std::vector<Entry> entries;

  if (!listEntries(bundle, rules, version2, strict, entries, error))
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

  if (!listEntries(bundle, rules, /*nestedAware=*/true, strict, entries, error))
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

  if (!listEntries(bundle, rules, /*nestedAware=*/true, strict, entries, error))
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
  if (sideband.mode == IGNORE_XATTRS)
    return true;

  if (sideband.mode == CHECK_XATTRS)
    return checkSideband(path, error);

#if defined(__APPLE__) || defined(__linux__) || defined(__FreeBSD__)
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

} // namespace bundle

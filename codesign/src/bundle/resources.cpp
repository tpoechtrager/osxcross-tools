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

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "common/util/file.h"
#include "crypto/crypto.h"
#include "macho/file.h"

namespace bundle {

namespace {

void freeRegex(regex_t *regex) {
  regfree(regex);
  delete regex;
}

// glibc's regcomp copies the operand of "+" and of an interval once for each
// repetition, and it needs time and memory that grow quickly with the depth
// of nested groups: 20 stacked "+" or 150 nested groups take hundreds of
// megabytes. A pattern in a CodeResources file comes from whoever signed
// the bundle, so patterns that no real rule needs are rejected before
// regcomp sees them.
constexpr size_t MaxRegexDepth = 32;
constexpr uint64_t MaxRegexCopies = 1 << 14;

uint64_t multiplyCopies(uint64_t a, uint64_t b) {
  return b && a > MaxRegexCopies / b ? MaxRegexCopies + 1 : a * b;
}

// The number of copies that "+" and intervals make of the atom before them;
// 1 for anything else.
uint64_t getRepeatFactor(const std::string &pattern, size_t &pos) {
  const char c = pattern[pos];

  if (c == '+')
    return 2;

  if (c != '{')
    return 1;

  // "{n}", "{n,}" or "{n,m}"; without that form the brace is a literal.
  uint64_t numbers[2] = {0, 0};
  size_t at = pos + 1, count = 0;

  while (at < pattern.size() && count < 2) {
    if (pattern[at] >= '0' && pattern[at] <= '9') {
      numbers[count] = std::min<uint64_t>(
          numbers[count] * 10 + static_cast<uint64_t>(pattern[at] - '0'),
          MaxRegexCopies + 1);
      ++at;
    } else if (pattern[at] == ',' && count == 0) {
      ++count;
      ++at;
    } else {
      break;
    }
  }

  if (at >= pattern.size() || pattern[at] != '}')
    return 1;

  pos = at;
  return std::max<uint64_t>(1, std::max(numbers[0], numbers[1]));
}

bool isRegexExpensive(const std::string &pattern) {
  // For each open group: the copies of the atoms before the last one, and
  // of the last one, which a repetition multiplies.
  struct Level {
    Level() : done(0), last(0) {}

    uint64_t done;
    uint64_t last;
  };

  std::vector<Level> levels(1);

  for (size_t pos = 0; pos < pattern.size(); ++pos) {
    Level &level = levels.back();
    const char c = pattern[pos];

    if (c == '(') {
      if (levels.size() > MaxRegexDepth)
        return true;

      level.done += level.last;
      level.last = 0;
      levels.push_back(Level());
    } else if (c == ')' && levels.size() > 1) {
      const uint64_t inner = level.done + level.last;
      levels.pop_back();
      levels.back().last = std::max<uint64_t>(1, inner);
    } else if (c == '*' || c == '?' || c == '+' || c == '{') {
      // "{" is a literal if it does not start an interval.
      const size_t start = pos;
      const uint64_t factor = getRepeatFactor(pattern, pos);

      if (pos == start && c == '{') {
        level.done += level.last;
        level.last = 1;
      } else {
        level.last = multiplyCopies(level.last, factor);
      }
    } else if (c == '|') {
      level.done += level.last;
      level.last = 0;
    } else {
      level.done += level.last;
      level.last = 1;

      if (c == '\\') {
        ++pos;
      } else if (c == '[') {
        // A bracket expression ends at the first "]" after its first
        // character, which may be "]" itself, as in "[]a]" or "[^]a]".
        size_t at = pos + 1;

        if (at < pattern.size() && pattern[at] == '^')
          ++at;

        if (at < pattern.size() && pattern[at] == ']')
          ++at;

        while (at < pattern.size() && pattern[at] != ']') {
          if (pattern[at] == '[' && at + 1 < pattern.size() &&
              pattern[at + 1] && strchr(":.=", pattern[at + 1])) {
            const size_t close =
                pattern.find(std::string(1, pattern[at + 1]) + "]", at + 2);
            at = close == std::string::npos ? pattern.size() : close + 1;
          }

          ++at;
        }

        pos = at;
      }
    }

    if (levels.back().done + levels.back().last > MaxRegexCopies)
      return true;
  }

  return false;
}

// A rule without a compiled expression if the pattern is invalid.
Rule makeRule(const std::string &pattern, double weight, bool omit,
              bool optional, bool nested) {
  Rule rule;
  rule.pattern = pattern;
  rule.weight = weight;
  rule.omit = omit;
  rule.optional = optional;
  rule.nested = nested;
  if (isRegexExpensive(pattern))
    return rule;

  regex_t *regex = new regex_t;

  if (regcomp(regex, pattern.c_str(), REG_EXTENDED | REG_NOSUB)) {
    delete regex;
    return rule;
  }

  rule.regex.reset(regex, freeRegex);
  return rule;
}

// The resource rules of Apple's codesign (ResourceBuilder in
// libsecurity_codesigning, and TN2206).
const char *const NestedDirs =
    "^(Frameworks|SharedFrameworks|PlugIns|Plug-ins|XPCServices|Helpers|"
    "MacOS|Library/(Automator|Spotlight|LoginItems))/";

} // unnamed namespace

Rules getDefaultRules(bool shallow) {
  Rules result;

  if (shallow) {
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
      makeRule("^Resources/", 1, false, false, false),
      makeRule("^Resources/.*\\.lproj/", 1000, false, true, false),
      makeRule("^Resources/.*\\.lproj/locversion.plist$", 1100, true, false,
               false),
      makeRule("^Resources/Base\\.lproj/", 1010, false, false, false),
      makeRule("^version.plist$", 1, false, false, false),
  };
  result.rules2 = {
      makeRule(".*\\.dSYM($|/)", 11, false, false, false),
      makeRule("^(.*/)?\\.DS_Store$", 2000, true, false, false),
      makeRule(NestedDirs, 10, false, false, true),
      makeRule("^.*", 1, false, false, false),
      makeRule("^Info\\.plist$", 20, true, false, false),
      makeRule("^PkgInfo$", 20, true, false, false),
      makeRule("^Resources/", 20, false, false, false),
      makeRule("^Resources/.*\\.lproj/", 1000, false, true, false),
      makeRule("^Resources/.*\\.lproj/locversion.plist$", 1100, true, false,
               false),
      makeRule("^Resources/Base\\.lproj/", 1010, false, false, false),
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
        !regexec(rule.regex.get(), path.c_str(), 0, nullptr, 0))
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

bool isMachOFile(const std::string &path) {
  util::Bytes data;
  return util::readFile(path, data) && macho::isMachO(data);
}

// Walks the content directory with the rules of files2 (nestedAware) or of
// files.
bool walk(const Bundle &bundle, const std::vector<Rule> &rules,
          bool nestedAware, const std::string &dir, std::vector<Entry> &out,
          std::string &error) {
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

    if (util::isSymlink(fullPath)) {
      if (nestedAware && rule && !rule->omit)
        out.push_back({SYMLINK_ENTRY, path, fullPath, rule});

      continue;
    }

    if (util::isDirectory(fullPath)) {
      if (nestedAware && rule && rule->nested && hasBundleExtension(name)) {
        out.push_back({NESTED_ENTRY, path, fullPath, rule});
        continue;
      }

      if (!walk(bundle, rules, nestedAware, path, out, error))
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

plist::Value hashData(crypto::HashAlgorithm algorithm,
                      const util::Bytes &data) {
  return plist::makeData(util::toString(crypto::hash(algorithm, data)));
}

bool makeEntry(const Entry &entry, bool sha1, bool version2,
               const NestedCodeInfo &nested, plist::Value &value,
               std::string &error) {
  if (entry.kind == SYMLINK_ENTRY) {
    std::string target;

    if (!util::readLink(entry.fullPath, target)) {
      error = entry.fullPath + ": cannot read the symbolic link";
      return false;
    }

    value = plist::makeDict();
    value.set("symlink", plist::makeString(target));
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
    return true;
  }

  util::Bytes data;

  if (!util::readFile(entry.fullPath, data)) {
    error = entry.fullPath + ": cannot read the file";
    return false;
  }

  if (!version2) {
    value = hashData(crypto::SHA1, data);

    if (entry.rule->optional) {
      plist::Value dict = plist::makeDict();
      dict.set("hash", value);
      dict.set("optional", plist::makeBoolean(true));
      value = dict;
    }

    return true;
  }

  value = plist::makeDict();

  if (sha1)
    value.set("hash", hashData(crypto::SHA1, data));

  value.set("hash2", hashData(crypto::SHA256, data));

  if (entry.rule->optional)
    value.set("optional", plist::makeBoolean(true));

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

bool rulesFromPlist(const plist::Value &dict, std::vector<Rule> &rules,
                    std::string &error) {
  if (!dict.isDict()) {
    error = "the resource rules are missing";
    return false;
  }

  for (size_t i = 0; i < dict.keys.size(); ++i) {
    const plist::Value &value = dict.values[i];
    double weight = 1;
    bool omit = false, optional = false, nested = false;

    if (value.isDict()) {
      if (!value["weight"].string.empty())
        weight = atof(value["weight"].string.c_str());

      omit = value["omit"].boolean;
      optional = value["optional"].boolean;
      nested = value["nested"].boolean;
    } else if (value.type != plist::Value::BOOLEAN || !value.boolean) {
      continue;
    }

    rules.push_back(makeRule(dict.keys[i], weight, omit, optional, nested));

    if (!rules.back().regex) {
      error = "invalid resource rule " + dict.keys[i];
      return false;
    }
  }

  return true;
}

bool buildFiles(const Bundle &bundle, const std::vector<Rule> &rules,
                bool version2, bool sha1, const NestedCodeInfo &nested,
                plist::Value &files, std::string &error) {
  std::vector<Entry> entries;

  if (!walk(bundle, rules, version2, std::string(), entries, error))
    return false;

  files = plist::makeDict();

  for (const Entry &entry : entries) {
    plist::Value value;

    if (!makeEntry(entry, sha1, version2, nested, value, error))
      return false;

    files.set(entry.path, value);
  }

  return true;
}

bool collectNested(const Bundle &bundle, std::vector<std::string> &paths,
                   std::string &error) {
  // The rules of shallow bundles have no nested code: they seal it as
  // plain files, and Apple's codesign --deep does not sign it.
  if (bundle.shallow)
    return true;

  const std::vector<Rule> rules = {makeRule(NestedDirs, 10, false, false,
                                            true)};
  std::vector<Entry> entries;

  if (!walk(bundle, rules, /*nestedAware=*/true, std::string(), entries,
            error))
    return false;

  for (const Entry &entry : entries) {
    if (entry.kind != NESTED_ENTRY)
      continue;

    if (util::isDirectory(entry.fullPath)) {
      Bundle inner;

      if (!openBundle(entry.fullPath, std::string(), inner, error)) {
        error = entry.fullPath + ": " + error;
        return false;
      }

      if (!collectNested(inner, paths, error))
        return false;
    }

    paths.push_back(entry.fullPath);
  }

  return true;
}

} // unnamed namespace

bool findNestedCode(const Bundle &bundle, std::vector<std::string> &paths,
                    std::string &error) {
  paths.clear();
  return collectNested(bundle, paths, error);
}

bool buildCodeResources(const Bundle &bundle, bool sha1,
                        const NestedCodeInfo &nested, util::Bytes &data,
                        std::string &error) {
  const Rules rules = getDefaultRules(bundle.shallow);
  plist::Value files, files2;

  if (!buildFiles(bundle, rules.rules, /*version2=*/false, sha1, nested,
                  files, error) ||
      !buildFiles(bundle, rules.rules2, /*version2=*/true, sha1, nested,
                  files2, error))
    return false;

  plist::Value root = plist::makeDict();
  root.set("files", files);
  root.set("files2", files2);
  root.set("rules", rulesToPlist(rules.rules));
  root.set("rules2", rulesToPlist(rules.rules2));
  data = util::toBytes(plist::writeXML(root));
  return true;
}

bool checkCodeResources(const Bundle &bundle, const util::Bytes &data,
                        const NestedCodeInfo &nested,
                        std::vector<std::string> &problems,
                        std::string &error) {
  plist::Value stored;

  if (!plist::parse(util::toString(data), stored) || !stored.isDict() ||
      !stored["files2"].isDict()) {
    error = "invalid CodeResources";
    return false;
  }

  std::vector<Rule> rules;

  if (!rulesFromPlist(stored["rules2"], rules, error))
    return false;

  const plist::Value &storedFiles = stored["files2"];
  bool sha1 = false;

  for (const plist::Value &value : storedFiles.values)
    sha1 = sha1 || value["hash"].type == plist::Value::DATA;

  plist::Value actual;
  std::string nestedError;
  const NestedCodeInfo tolerant = [&](const std::string &path,
                                      util::Bytes &cdHash,
                                      std::string &requirement,
                                      std::string &message) {
    // Nested code that cannot be read is reported as modified.
    if (!nested(path, cdHash, requirement, message)) {
      cdHash.clear();
      requirement.clear();
    }

    return true;
  };

  if (!buildFiles(bundle, rules, /*version2=*/true, sha1, tolerant, actual,
                  error))
    return false;

  std::map<std::string, const plist::Value *> expected, found;

  for (size_t i = 0; i < storedFiles.keys.size(); ++i)
    expected[storedFiles.keys[i]] = &storedFiles.values[i];

  for (size_t i = 0; i < actual.keys.size(); ++i)
    found[actual.keys[i]] = &actual.values[i];

  for (const auto &entry : expected) {
    const auto other = found.find(entry.first);

    if (other == found.end()) {
      if (!(*entry.second)["optional"].boolean)
        problems.push_back("file missing: " + entry.first);

      continue;
    }

    const plist::Value &a = *entry.second;
    const plist::Value &b = *other->second;
    const bool same = a["hash2"].string == b["hash2"].string &&
                      a["cdhash"].string == b["cdhash"].string &&
                      a["symlink"].string == b["symlink"].string &&
                      a["hash2"].type == b["hash2"].type &&
                      a["cdhash"].type == b["cdhash"].type;

    if (!same)
      problems.push_back("file modified: " + entry.first);
  }

  for (const auto &entry : found) {
    if (!expected.count(entry.first))
      problems.push_back("file added: " + entry.first);
  }

  return true;
}

} // namespace bundle

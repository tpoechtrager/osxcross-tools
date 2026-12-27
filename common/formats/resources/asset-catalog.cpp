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

#include "common/formats/resources/asset-catalog.h"

#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <set>
#include <utility>

#include "common/base/json/json.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace resources {
namespace {

constexpr int MaxDepth = 64;                      // folders below a catalog
constexpr uint64_t MaxContentsSize = 16u << 20;   // one Contents.json
constexpr size_t MaxJsonValues = 1u << 16;        // in one Contents.json
constexpr size_t MaxFiles = 200000;               // in all catalogs

const char *const ContentsName = "Contents.json";

// "image set", as in the messages of actool.
const char *getTypeName(CatalogSetType type) {
  switch (type) {
  case SET_COLOR:
    return "color set";
  case SET_IMAGE:
    return "image set";
  case SET_APP_ICON:
    return "app icon set";
  case SET_DATA:
    return "data set";
  case SET_ICONSET:
    return "icon set";
  case SET_UNSUPPORTED:
    break;
  }

  return "set";
}

CatalogSetType getSetType(const std::string &suffix) {
  if (suffix == "colorset")
    return SET_COLOR;

  if (suffix == "imageset")
    return SET_IMAGE;

  if (suffix == "appiconset")
    return SET_APP_ICON;

  if (suffix == "dataset")
    return SET_DATA;

  if (suffix == "iconset")
    return SET_ICONSET;

  return SET_UNSUPPORTED;
}

std::string getSuffix(const std::string &name) {
  const size_t dot = name.rfind('.');

  if (dot == std::string::npos || dot + 1 == name.size())
    return std::string();

  for (size_t i = dot + 1; i < name.size(); ++i) {
    const char c = name[i];

    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
      return std::string();
  }

  return name.substr(dot + 1);
}

bool isDesignTimeFile(const std::string &name) {
  return name == ".DS_Store" || util::startsWith(name, "._");
}

// The names come from the catalog and are opened as files.
bool isFileName(const std::string &name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find_first_of(std::string("/\\\0", 3)) == std::string::npos;
}

bool isDigits(const std::string &text, size_t from, size_t to) {
  if (from >= to)
    return false;

  for (size_t i = from; i < to; ++i) {
    if (text[i] < '0' || text[i] > '9')
      return false;
  }

  return true;
}

// "18", "1.5", "-0.1" or "0x1F".
CatalogNumberForm getNumberForm(const std::string &text) {
  if (util::startsWith(text, "0x") || util::startsWith(text, "0X")) {
    const bool valid =
        text.size() > 2 && text.size() <= 10 &&
        text.find_first_not_of("0123456789abcdefABCDEF", 2) ==
            std::string::npos;
    return valid ? NUMBER_HEX : NUMBER_ABSENT;
  }

  const size_t start = !text.empty() && text[0] == '-' ? 1 : 0;
  const size_t dot = text.find('.', start);

  if (text.size() > 32)
    return NUMBER_ABSENT;

  if (dot == std::string::npos)
    return isDigits(text, start, text.size()) ? NUMBER_INTEGER : NUMBER_ABSENT;

  const bool whole = dot == start || isDigits(text, start, dot);
  const bool fraction =
      dot + 1 == text.size() || isDigits(text, dot + 1, text.size());

  return whole && fraction && text.size() > start + 1 ? NUMBER_DECIMAL
                                                      : NUMBER_ABSENT;
}

// "16x16" or "83.5x83.5".
bool isSize(const std::string &text) {
  const size_t x = text.find('x');

  if (x == std::string::npos)
    return false;

  for (const std::string &part : {text.substr(0, x), text.substr(x + 1)}) {
    const CatalogNumberForm form = getNumberForm(part);

    if ((form != NUMBER_INTEGER && form != NUMBER_DECIMAL) || part[0] == '-')
      return false;
  }

  return true;
}

// Where the problems of one catalog or set go.
struct Reporter {
  std::vector<CatalogProblem> &problems;
  std::string location; // of the catalog, set or group
  std::string set;      // the name of the set; empty otherwise

  void add(CatalogProblemClass type, const std::string &message,
           const std::string &file = std::string(),
           const std::string &key = std::string(),
           const std::string &value = std::string()) {
    problems.push_back({type, location, message, set, file, key, value});
  }

  void addKey(CatalogProblemClass type, const std::string &what,
              const std::string &key, const std::string &value) {
    add(type,
        what + " \"" + util::escape(key) + "\"" +
            (value.empty() ? std::string()
                           : ": \"" + util::escape(value) + "\"") +
            ".",
        std::string(), key, value);
  }
};

std::string getText(const json::Value &value) {
  switch (value.type) {
  case json::Value::STRING:
  case json::Value::NUMBER:
    return value.string;
  case json::Value::BOOLEAN:
    return value.boolean ? "true" : "false";
  case json::Value::OBJECT:
    return "{...}";
  case json::Value::ARRAY:
    return "[...]";
  case json::Value::NONE:
    break;
  }

  return "null";
}

// The members of one JSON object. finish() reports those that were not taken.
class Members {
public:
  Members(Reporter &reporter, const json::Value &object,
          const std::string &prefix)
      : reporter(reporter), object(object), prefix(prefix),
        taken(object.size(), false) {
    std::set<std::string> names;

    for (size_t i = 0; i < object.keys.size(); ++i) {
      if (!names.insert(object.keys[i]).second)
        reporter.addKey(PROBLEM_DAMAGED, "Repeated key", getKey(object.keys[i]),
                        std::string());
    }
  }

  std::string getKey(const std::string &name) const { return prefix + name; }

  // The last one if the key repeats.
  const json::Value *take(const std::string &name) {
    const json::Value *value = nullptr;

    for (size_t i = 0; i < object.keys.size(); ++i) {
      if (object.keys[i] == name) {
        taken[i] = true;
        value = &object.values[i];
      }
    }

    return value;
  }

  // The member if it has this type; a problem if it has another one.
  const json::Value *take(const std::string &name, json::Value::Type type) {
    const json::Value *value = take(name);

    if (value && value->type != type) {
      reporter.addKey(PROBLEM_DAMAGED, "Wrong type of", getKey(name),
                      getText(*value));
      return nullptr;
    }

    return value;
  }

  void takeString(const std::string &name, std::string &out) {
    if (const json::Value *value = take(name, json::Value::STRING))
      out = value->string;
  }

  // A string that must be one of 'allowed'. Others are kept, but reported.
  void takeChoice(const std::string &name, std::string &out,
                  std::initializer_list<const char *> allowed) {
    const json::Value *value = take(name, json::Value::STRING);

    if (!value)
      return;

    out = value->string;

    if (std::find(allowed.begin(), allowed.end(), out) == allowed.end())
      reporter.addKey(PROBLEM_UNSUPPORTED_VALUE, "Unsupported value of",
                      getKey(name), out);
  }

  void takeBool(const std::string &name, bool &out) {
    if (const json::Value *value = take(name, json::Value::BOOLEAN))
      out = value->boolean;
  }

  void takeNumber(const std::string &name, CatalogNumber &out) {
    const json::Value *value = take(name);

    if (!value)
      return;

    out.text = getText(*value);

    if (value->type == json::Value::NUMBER)
      out.form = NUMBER_JSON;
    else if (value->type == json::Value::STRING)
      out.form = getNumberForm(value->string);

    if (out.form == NUMBER_ABSENT)
      reporter.addKey(PROBLEM_DAMAGED, "Not a number in", getKey(name),
                      out.text);
  }

  void takeStrings(const std::string &name, std::vector<std::string> &out) {
    const json::Value *list = take(name, json::Value::ARRAY);

    if (!list)
      return;

    for (const json::Value &value : list->values) {
      if (value.isString())
        out.push_back(value.string);
      else
        reporter.addKey(PROBLEM_DAMAGED, "Wrong type in", getKey(name),
                        getText(value));
    }
  }

  void finish() {
    for (size_t i = 0; i < object.keys.size(); ++i) {
      if (!taken[i])
        reporter.addKey(PROBLEM_UNSUPPORTED_VALUE, "Unsupported key",
                        getKey(object.keys[i]), getText(object.values[i]));
    }
  }

private:
  Reporter &reporter;
  const json::Value &object;
  std::string prefix;
  std::vector<bool> taken;
};

void parseColor(Reporter &reporter, const json::Value &value,
                const std::string &prefix, CatalogColor &color) {
  Members members(reporter, value, prefix);

  if (value["reference"].type != json::Value::NONE) {
    members.takeString("reference", color.reference);
    members.takeString("platform", color.platform);
    members.finish();
    return;
  }

  members.takeChoice("color-space", color.colorSpace,
                     {"srgb", "display-p3", "extended-srgb",
                      "extended-linear-srgb", "gray-gamma-22", "extended-gray",
                      "extended-linear-gray"});

  if (const json::Value *components =
          members.take("components", json::Value::OBJECT)) {
    Members parts(reporter, *components, members.getKey("components."));

    if (util::endsWith(color.colorSpace, "gray") ||
        color.colorSpace == "gray-gamma-22") {
      parts.takeNumber("white", color.white);
    } else {
      parts.takeNumber("red", color.red);
      parts.takeNumber("green", color.green);
      parts.takeNumber("blue", color.blue);
    }

    parts.takeNumber("alpha", color.alpha);
    parts.finish();
  }

  members.finish();
}

void parseResizing(Reporter &reporter, const json::Value &value,
                   const std::string &prefix, CatalogResizing &resizing) {
  Members members(reporter, value, prefix);
  members.takeChoice("mode", resizing.mode,
                     {"9-part", "3-part-horizontal", "3-part-vertical"});

  if (const json::Value *center =
          members.take("center", json::Value::OBJECT)) {
    Members parts(reporter, *center, members.getKey("center."));
    parts.takeChoice("mode", resizing.centerMode, {"tile", "stretch"});
    parts.takeNumber("width", resizing.centerWidth);
    parts.takeNumber("height", resizing.centerHeight);
    parts.finish();
  }

  if (const json::Value *insets =
          members.take("cap-insets", json::Value::OBJECT)) {
    Members parts(reporter, *insets, members.getKey("cap-insets."));
    parts.takeNumber("top", resizing.top);
    parts.takeNumber("left", resizing.left);
    parts.takeNumber("bottom", resizing.bottom);
    parts.takeNumber("right", resizing.right);
    parts.finish();
  }

  members.finish();
}

void parseAppearances(Reporter &reporter, const json::Value &list,
                      const std::string &key, CatalogEntry &entry) {
  for (size_t i = 0; i < list.size(); ++i) {
    const std::string prefix = key + "[" + std::to_string(i) + "]";

    if (!list.values[i].isObject()) {
      reporter.addKey(PROBLEM_DAMAGED, "Wrong type of", prefix,
                      getText(list.values[i]));
      continue;
    }

    Members members(reporter, list.values[i], prefix + ".");
    CatalogAppearance appearance;
    members.takeChoice("appearance", appearance.appearance,
                       {"luminosity", "contrast"});

    if (appearance.appearance == "contrast")
      members.takeChoice("value", appearance.value, {"high"});
    else
      members.takeChoice("value", appearance.value,
                         {"light", "dark", "tinted"});

    members.finish();
    entry.appearances.push_back(appearance);
  }
}

void parseEntry(Reporter &reporter, const json::Value &value,
                const std::string &prefix, CatalogSetType type,
                CatalogEntry &entry) {
  Members members(reporter, value, prefix);
  members.takeChoice("idiom", entry.idiom,
                     {"universal", "mac", "iphone", "ipad", "watch", "tv",
                      "car", "vision", "ios-marketing", "watch-marketing"});
  members.takeString("subtype", entry.subtype);
  members.takeChoice("display-gamut", entry.displayGamut,
                     {"sRGB", "display-P3"});
  members.takeChoice("language-direction", entry.languageDirection,
                     {"left-to-right", "right-to-left"});
  members.takeChoice("width-class", entry.widthClass, {"compact", "regular"});
  members.takeChoice("height-class", entry.heightClass, {"compact", "regular"});
  members.takeString("graphics-feature-set", entry.graphicsFeatureSet);
  members.takeString("memory", entry.memory);
  members.takeString("locale", entry.locale);
  members.takeBool("unassigned", entry.unassigned);

  if (const json::Value *list =
          members.take("appearances", json::Value::ARRAY))
    parseAppearances(reporter, *list, members.getKey("appearances"), entry);

  if (type == SET_COLOR) {
    if (const json::Value *color = members.take("color", json::Value::OBJECT)) {
      entry.hasColor = true;
      parseColor(reporter, *color, members.getKey("color."), entry.color);
    }
  } else {
    members.takeString("filename", entry.filename);
  }

  if (type == SET_IMAGE || type == SET_APP_ICON) {
    std::string scale;
    members.takeChoice("scale", scale, {"1x", "2x", "3x"});

    if (scale == "1x" || scale == "2x" || scale == "3x")
      entry.scale = scale[0] - '0';
  }

  if (type == SET_IMAGE) {
    members.takeString("screen-width", entry.screenWidth);

    if (const json::Value *resizing =
            members.take("resizing", json::Value::OBJECT)) {
      entry.hasResizing = true;
      parseResizing(reporter, *resizing, members.getKey("resizing."),
                    entry.resizing);
    }
  }

  if (type == SET_APP_ICON) {
    members.takeChoice("platform", entry.platform, {"ios", "watchos"});
    members.takeString("role", entry.role);
    members.takeString("size", entry.size);

    if (!entry.size.empty() && !isSize(entry.size))
      reporter.addKey(PROBLEM_UNSUPPORTED_VALUE, "Unsupported value of",
                      members.getKey("size"), entry.size);
  }

  if (type == SET_DATA)
    members.takeString("universal-type-identifier", entry.dataType);

  members.finish();
}

// "info", which every Contents.json may have. templateIntent is null for
// those that are not image sets.
void parseInfo(Members &root, Reporter &reporter,
               std::string *templateIntent) {
  const json::Value *info = root.take("info", json::Value::OBJECT);

  if (!info)
    return;

  Members members(reporter, *info, "info.");
  members.take("author");
  members.take("version");

  if (templateIntent)
    members.takeChoice("template-rendering-intent", *templateIntent,
                       {"template", "original"});

  members.finish();
}

void parseSetProperties(Reporter &reporter, const json::Value &value,
                        CatalogSet &set) {
  Members members(reporter, value, "properties.");
  const bool image = set.type == SET_IMAGE;

  members.takeBool("localizable", set.localizable);
  members.takeStrings("on-demand-resource-tags", set.onDemandTags);

  if (image || set.type == SET_DATA)
    members.takeChoice("compression-type", set.compressionType,
                       {"automatic", "lossless", "lossy", "basic",
                        "gpu-best-quality", "gpu-smallest-size"});

  if (image) {
    members.takeChoice("template-rendering-intent", set.templateIntent,
                       {"template", "original"});
    members.takeBool("preserves-vector-representation", set.preservesVector);
  }

  if (set.type == SET_APP_ICON)
    members.takeBool("pre-rendered", set.preRendered);

  members.finish();
}

// Reads JSON whose root is an object.
bool parseJson(const std::string &text, json::Value &root) {
  const size_t start = util::startsWith(text, "\xef\xbb\xbf") ? 3 : 0;

  return util::isUTF8(text) &&
         json::parse(text.substr(start), root, MaxJsonValues) &&
         root.isObject();
}

struct Reader {
  Reader(CatalogContents &contents, const std::vector<std::string> &catalogs)
      : contents(contents), catalogs(catalogs) {}

  CatalogContents &contents;
  const std::vector<std::string> &catalogs;
  size_t catalog = 0;
  size_t fileCount = 0;
  bool stopped = false;

  // "<catalog>:./<path>", or "<catalog>" for the catalog itself.
  std::string getLocation(const std::string &path) const {
    return path.empty() ? catalogs[catalog]
                        : catalogs[catalog] + ":./" + util::escape(path);
  }

  Reporter getReporter(const std::string &path) {
    return {contents.problems, getLocation(path), std::string()};
  }

  bool list(const std::string &folder, const std::string &path,
            std::vector<platform::DirectoryEntry> &entries) {
    if (stopped)
      return false;

    if (!platform::listDirectory(folder, entries)) {
      getReporter(path).add(PROBLEM_DAMAGED, "The folder cannot be read.");
      return false;
    }

    fileCount += entries.size();

    if (fileCount > MaxFiles) {
      getReporter(path).add(PROBLEM_LIMIT, "The catalogs have too many files.");
      stopped = true;
      return false;
    }

    for (const platform::DirectoryEntry &entry : entries) {
      if (!isDesignTimeFile(entry.name))
        contents.inputs.push_back(util::joinPath(folder, entry.name));
    }

    return true;
  }

  // Reports a symbolic link, a FIFO and the like.
  bool isUsable(Reporter &reporter, const platform::DirectoryEntry &entry) {
    if (entry.type == platform::FILE_REGULAR ||
        entry.type == platform::FILE_DIRECTORY)
      return true;

    reporter.add(PROBLEM_UNSAFE_PATH,
                 "\"" + util::escape(entry.name) + "\" is " +
                     (entry.type == platform::FILE_SYMLINK
                          ? "a symbolic link"
                          : "not a regular file") +
                     ", which is not read.",
                 entry.name);
    return false;
  }

  bool readContents(Reporter &reporter, const std::string &folder,
                    const std::string &folderName, std::string &text) {
    const std::string path = util::joinPath(folder, ContentsName);
    platform::FileInfo info;
    util::Bytes data;

    if (platform::getFileInfo(path, false, info) &&
        info.size > MaxContentsSize) {
      reporter.add(PROBLEM_LIMIT, "The Contents.json is too large.",
                   ContentsName);
      return false;
    }

    if (!util::readRegularFile(path, data)) {
      reporter.add(PROBLEM_DAMAGED,
                   "The Contents.json describing the \"" +
                       util::escape(folderName) + "\" cannot be read.",
                   ContentsName);
      return false;
    }

    text.assign(data.begin(), data.end());
    return true;
  }

  // The Contents.json of a catalog or group.
  void readGroup(const std::string &folder, const std::string &path,
                 const std::string &folderName, bool &providesNamespace,
                 std::vector<std::string> &tags) {
    Reporter reporter = getReporter(path);
    std::string text;
    json::Value root;

    if (!readContents(reporter, folder, folderName, text))
      return;

    if (!parseJson(text, root)) {
      reporter.location = getLocation(std::string());
      reporter.add(PROBLEM_DAMAGED,
                   "The Contents.json describing the \"" +
                       util::escape(folderName) + "\" is not valid JSON.",
                   ContentsName);
      return;
    }

    Members members(reporter, root, std::string());
    parseInfo(members, reporter, nullptr);

    if (const json::Value *properties =
            members.take("properties", json::Value::OBJECT)) {
      Members values(reporter, *properties, "properties.");
      values.takeBool("provides-namespace", providesNamespace);

      if (providesNamespace && path.empty())
        reporter.addKey(PROBLEM_UNSUPPORTED_VALUE,
                        "A catalog cannot be a namespace",
                        "properties.provides-namespace", "true");

      values.takeStrings("on-demand-resource-tags", tags);
      values.finish();
    }

    members.finish();
  }

  void walk(const std::string &folder, const std::string &path,
            const std::string &prefix, const std::vector<std::string> &tags,
            int depth) {
    std::vector<platform::DirectoryEntry> entries;

    if (!list(folder, path, entries))
      return;

    std::string groupPrefix = prefix;
    std::vector<std::string> groupTags = tags;
    const std::string folderName =
        util::getBaseName(path.empty() ? folder : path);

    for (const platform::DirectoryEntry &entry : entries) {
      if (entry.name != ContentsName || entry.type != platform::FILE_REGULAR)
        continue;

      bool providesNamespace = false;
      readGroup(folder, path, folderName, providesNamespace, groupTags);

      if (providesNamespace && !path.empty())
        groupPrefix += folderName + "/";
    }

    for (const platform::DirectoryEntry &entry : entries) {
      Reporter reporter = getReporter(path);

      if (isDesignTimeFile(entry.name) || !isUsable(reporter, entry))
        continue;

      const std::string child = util::joinPath(folder, entry.name);
      const std::string childPath =
          path.empty() ? entry.name : path + "/" + entry.name;

      if (entry.type == platform::FILE_REGULAR) {
        if (entry.name != ContentsName)
          reporter.add(PROBLEM_UNASSIGNED_CHILD,
                       "The file \"" + util::escape(entry.name) +
                           "\" is not in a set.",
                       entry.name);
      } else if (!util::isUTF8(entry.name)) {
        reporter.add(PROBLEM_DAMAGED,
                     "The folder name \"" + util::escape(entry.name) +
                         "\" is not UTF-8.",
                     entry.name);
      } else if (!getSuffix(entry.name).empty()) {
        readSet(child, childPath, groupPrefix, entry.name, groupTags);
      } else if (depth >= MaxDepth) {
        getReporter(childPath).add(PROBLEM_LIMIT,
                                   "The folders are nested too deeply.");
      } else {
        walk(child, childPath, groupPrefix, groupTags, depth + 1);
      }
    }
  }

  void readSet(const std::string &folder, const std::string &path,
               const std::string &prefix, const std::string &folderName,
               const std::vector<std::string> &tags) {
    CatalogSet set;
    set.suffix = getSuffix(folderName);
    set.type = getSetType(set.suffix);
    set.name = prefix + folderName.substr(0, folderName.size() -
                                                 set.suffix.size() - 1);
    set.catalog = catalog;
    set.path = path;
    set.folder = folder;
    set.onDemandTags = tags;

    Reporter reporter = getReporter(path);
    reporter.set = set.name;

    if (folderName.size() == set.suffix.size() + 1)
      reporter.add(PROBLEM_DAMAGED,
                   "\"" + util::escape(folderName) + "\" has no name.");

    if (set.type == SET_UNSUPPORTED) {
      reporter.add(PROBLEM_UNSUPPORTED_TYPE,
                   "\"" + util::escape(folderName) +
                       "\" has the unsupported type \"" + set.suffix + "\".",
                   std::string(), std::string(), set.suffix);
      contents.sets.push_back(set);
      addInputs(folder, path, 0);
      return;
    }

    std::vector<platform::DirectoryEntry> entries;

    if (!list(folder, path, entries))
      return;

    // The regular files, and whether an entry names them.
    std::map<std::string, bool> files;
    std::set<std::string> refused;
    std::vector<std::string> children;
    bool hasContents = false;

    for (const platform::DirectoryEntry &entry : entries) {
      if (isDesignTimeFile(entry.name))
        continue;

      if (!isUsable(reporter, entry)) {
        refused.insert(entry.name);
      } else if (entry.type == platform::FILE_DIRECTORY) {
        children.push_back(entry.name);
        addInputs(util::joinPath(folder, entry.name),
                  path + "/" + entry.name, 0);
      } else if (entry.name == ContentsName && set.type != SET_ICONSET) {
        hasContents = true;
      } else {
        files[entry.name] = false;
      }
    }

    if (set.type == SET_ICONSET) {
      addIconFiles(files, set);
    } else {
      std::string text;

      if (!hasContents) {
        reporter.add(PROBLEM_DAMAGED,
                     "\"" + util::escape(folderName) +
                         "\" has no Contents.json.");
        return;
      }

      if (!readContents(reporter, folder, folderName, text) ||
          !parseCatalogSet(text, catalogs[catalog], set, contents.problems))
        return;

      checkFiles(reporter, files, refused, set);
    }

    // .json files, such as copies of Contents.json, are not counted as
    // children by actool.
    for (const auto &file : files) {
      if (file.second)
        continue;

      if (util::endsWith(file.first, ".json"))
        reporter.add(PROBLEM_UNASSIGNED_CHILD,
                     "The file \"" + util::escape(file.first) +
                         "\" is not used.",
                     file.first);
      else
        children.push_back(file.first);
    }

    reportChildren(reporter, children, set);
    contents.sets.push_back(set);
  }

  // Lists what is in a folder that is not read.
  void addInputs(const std::string &folder, const std::string &path,
                 int depth) {
    std::vector<platform::DirectoryEntry> entries;

    if (depth >= MaxDepth || !list(folder, path, entries))
      return;

    for (const platform::DirectoryEntry &entry : entries) {
      if (entry.type == platform::FILE_DIRECTORY)
        addInputs(util::joinPath(folder, entry.name), path + "/" + entry.name,
                  depth + 1);
    }
  }

  // The entries of a .iconset are its files "icon_16x16@2x.png".
  void addIconFiles(std::map<std::string, bool> &files, CatalogSet &set) {
    for (auto &file : files) {
      std::string name = file.first;

      if (!util::startsWith(name, "icon_") || !util::endsWith(name, ".png"))
        continue;

      name = name.substr(5, name.size() - 9);
      CatalogEntry entry;
      entry.scale = 1;

      if (util::endsWith(name, "@2x")) {
        entry.scale = 2;
        name.resize(name.size() - 3);
      }

      if (!isSize(name))
        continue;

      entry.filename = file.first;
      entry.idiom = "mac";
      entry.size = name;
      file.second = true;
      set.entries.push_back(entry);
    }
  }

  void checkFiles(Reporter &reporter, std::map<std::string, bool> &files,
                  const std::set<std::string> &refused, CatalogSet &set) {
    for (CatalogEntry &entry : set.entries) {
      if (entry.filename.empty())
        continue;

      const auto found = files.find(entry.filename);

      if (found != files.end()) {
        found->second = true;
        continue;
      }

      const std::string name = entry.filename;
      entry.filename.clear();

      if (!isFileName(name)) {
        reporter.add(PROBLEM_UNSAFE_PATH,
                     "The file name \"" + util::escape(name) +
                         "\" leaves the folder of the set.",
                     name);
        continue;
      }

      // A refused link or special file is reported already.
      if (refused.count(name))
        continue;

      Reporter missing = reporter;

      // The position that actool gives an image.
      if (set.type == SET_IMAGE)
        missing.location +=
            "/[" + util::escape(entry.idiom) + "][][][" +
            (entry.scale ? std::to_string(entry.scale) + "x" : std::string()) +
            "][][][][][][][][][][]";

      missing.add(PROBLEM_MISSING_FILE,
                  "The file \"" + util::escape(name) + "\" for the " +
                      getTypeName(set.type) + " \"" + util::escape(set.name) +
                      "\" does not exist.",
                  name);
    }
  }

  void reportChildren(Reporter reporter, std::vector<std::string> &children,
                      const CatalogSet &set) {
    if (children.empty())
      return;

    std::sort(children.begin(), children.end());

    if (set.type == SET_IMAGE)
      reporter.location += "/(null)[2d][" + util::escape(children[0]) + "]";

    const std::string count = std::to_string(children.size());
    reporter.add(PROBLEM_UNASSIGNED_CHILD,
                 std::string("The ") + getTypeName(set.type) + " \"" +
                     util::escape(set.name) + "\" has " +
                     (children.size() == 1
                          ? std::string("an unassigned child.")
                          : count + " unassigned children."),
                 children[0]);
  }

  // actool warns about each set of a name that is used twice.
  void reportDuplicates() {
    std::map<std::pair<int, std::string>, size_t> counts;

    for (const CatalogSet &set : contents.sets)
      ++counts[{set.type, set.name}];

    for (const CatalogSet &set : contents.sets) {
      if (set.type == SET_UNSUPPORTED || counts[{set.type, set.name}] < 2)
        continue;

      const std::string type = getTypeName(set.type);
      contents.problems.push_back(
          {PROBLEM_DUPLICATE_NAME,
           catalogs[set.catalog] + ":./" + util::escape(set.path),
           "The " + type + " name \"" + util::escape(set.name) +
               "\" is used by multiple " + type + "s.",
           set.name, std::string(), std::string(), std::string()});
    }
  }
};

} // unnamed namespace

bool parseCatalogSet(const std::string &text, const std::string &location,
                     CatalogSet &set, std::vector<CatalogProblem> &problems) {
  Reporter reporter = {problems, location + ":./" + util::escape(set.path),
                       set.name};
  const std::string folderName = util::getBaseName(set.path);
  json::Value root;

  if (!parseJson(text, root)) {
    reporter.location = location;
    reporter.add(PROBLEM_DAMAGED,
                 "The Contents.json describing the \"" +
                     util::escape(folderName) + "\" is not valid JSON.",
                 ContentsName);
    return false;
  }

  Members members(reporter, root, std::string());
  std::string infoIntent;
  parseInfo(members, reporter,
            set.type == SET_IMAGE ? &infoIntent : nullptr);

  if (const json::Value *properties =
          members.take("properties", json::Value::OBJECT))
    parseSetProperties(reporter, *properties, set);

  if (set.templateIntent.empty())
    set.templateIntent = infoIntent;

  const std::string list = set.type == SET_COLOR  ? "colors"
                           : set.type == SET_DATA ? "data"
                                                  : "images";

  if (const json::Value *entries = members.take(list, json::Value::ARRAY)) {
    for (size_t i = 0; i < entries->size(); ++i) {
      const std::string key = list + "[" + std::to_string(i) + "]";

      if (!entries->values[i].isObject()) {
        reporter.addKey(PROBLEM_DAMAGED, "Wrong type of", key,
                        getText(entries->values[i]));
        continue;
      }

      CatalogEntry entry;
      parseEntry(reporter, entries->values[i], key + ".", set.type, entry);

      if (entry.unassigned)
        reporter.add(PROBLEM_UNASSIGNED_CHILD,
                     std::string("The ") + getTypeName(set.type) + " \"" +
                         util::escape(set.name) + "\" has an unassigned entry.",
                     entry.filename, key);

      set.entries.push_back(entry);
    }
  }

  members.finish();
  return true;
}

void readAssetCatalogs(const std::vector<std::string> &catalogs,
                       CatalogContents &contents) {
  contents = CatalogContents();
  Reader reader(contents, catalogs);

  for (size_t i = 0; i < catalogs.size(); ++i) {
    reader.catalog = i;
    platform::FileInfo info;
    const bool found = platform::getFileInfo(catalogs[i], true, info);

    if (!found || info.type != platform::FILE_DIRECTORY) {
      reader.getReporter(std::string())
          .add(PROBLEM_MISSING_INPUT,
               "Failed to read file attributes for \"" + catalogs[i] + "\"" +
                   (found ? ": not a folder." : "."));
      continue;
    }

    contents.inputs.push_back(catalogs[i]);
    reader.walk(catalogs[i], std::string(), std::string(),
                std::vector<std::string>(), 0);
  }

  reader.reportDuplicates();
}

} // namespace resources

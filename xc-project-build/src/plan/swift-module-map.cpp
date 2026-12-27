/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "plan/swift-module-map.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <utility>

#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/swift-flags.h"

namespace plan {
namespace {

std::string formatSubmodule(const settings::Table &table, const char *name,
                            const char *header) {
  return "\nmodule " + table.get("PRODUCT_MODULE_NAME") + "." + name +
         " {\n  " + header + " \"" + getSwiftHeaderName(table) + "\"\n}\n";
}

Step makeStep(const settings::Table &table, const char *kind,
              const std::string &output) {
  Step step;
  step.kind = kind;
  step.title = getTitlePath(output);
  step.dir = table.get("SRCROOT");
  step.outputs = {output};
  return step;
}

plist::Value makeDirectory(const std::string &dir, const std::string &name,
                           const std::string &file) {
  plist::Value entry = plist::makeDict();
  entry.set("type", plist::makeString("file"));
  entry.set("name", plist::makeString(name));
  entry.set("external-contents", plist::makeString(file));
  plist::Value contents = plist::makeArray();
  contents.append(entry);
  plist::Value directory = plist::makeDict();
  directory.set("type", plist::makeString("directory"));
  directory.set("name", plist::makeString(dir));
  directory.set("contents", contents);
  return directory;
}

std::string getFramework(const settings::Table &table) {
  return util::joinPath(table.get("BUILT_PRODUCTS_DIR"),
                        table.get("WRAPPER_NAME"));
}

// The overlay hides the header with a file that does not exist.
std::string formatOverlay(const settings::Table &table,
                          const std::string &unextended) {
  const std::string framework = getFramework(table);
  plist::Value roots = plist::makeArray();
  roots.append(makeDirectory(framework + "/Modules", "module.modulemap",
                           unextended));
  roots.append(makeDirectory(framework + "/Headers", getSwiftHeaderName(table),
                           util::joinPath(table.get("TARGET_TEMP_DIR"),
                                          "unextended-interface-header.h")));
  plist::Value overlay = plist::makeDict();
  overlay.set("version", plist::makeInteger(0));
  overlay.set("use-external-names", plist::makeBoolean(false));
  overlay.set("case-sensitive", plist::makeBoolean(false));
  overlay.set("roots", roots);
  return json::write(overlay);
}

// The words, punctuation and strings of a module map, without comments. A
// string keeps its opening quote.
std::vector<std::string> getTokens(const std::string &text) {
  std::vector<std::string> tokens;

  for (size_t i = 0; i < text.size();) {
    const size_t start = i;

    if (text.compare(i, 2, "//") == 0) {
      i = std::min(text.find('\n', i), text.size());
    } else if (text.compare(i, 2, "/*") == 0) {
      const size_t end = text.find("*/", i + 2);
      i = end == std::string::npos ? text.size() : end + 2;
    } else if (text[i] == '"') {
      const size_t end = std::min(text.find('"', i + 1), text.size());
      tokens.push_back(text.substr(i, end - i));
      i = end + 1;
    } else if (std::isalnum(static_cast<unsigned char>(text[i])) ||
               text[i] == '_') {
      while (i < text.size() &&
             (std::isalnum(static_cast<unsigned char>(text[i])) ||
              text[i] == '_'))
        ++i;

      tokens.push_back(text.substr(start, i - start));
    } else {
      if (!std::isspace(static_cast<unsigned char>(text[i])))
        tokens.push_back(std::string(1, text[i]));

      ++i;
    }
  }

  return tokens;
}

// A header that a module map or a header names. It is not sure that the
// compiler reads that of the framework if maybe is true.
struct Reference {
  std::string name;
  bool maybe;
};

// The headers that a module map names: not the excluded ones, nor the textual
// ones, which are read where a header includes them. A submodule with
// "requires" can be left out. complete is false for an umbrella directory and
// for another module map.
std::vector<Reference> parseModuleMap(const std::string &text,
                                      bool &complete) {
  const std::vector<std::string> tokens = getTokens(text);
  const bool conditional =
      std::find(tokens.begin(), tokens.end(), "requires") != tokens.end();
  std::vector<Reference> references;

  for (size_t i = 1; i < tokens.size(); ++i) {
    if (tokens[i][0] != '"')
      continue;

    const std::string &before = tokens[i - 1];
    const std::string first = i > 1 ? tokens[i - 2] : std::string();

    if (before == "header") {
      if (first != "exclude" && first != "textual")
        references.push_back({tokens[i].substr(1), conditional});
    } else if (before == "umbrella" ||
               (i > 2 && first == "module" && tokens[i - 3] == "extern")) {
      complete = false;
    }
  }

  return references;
}

// The headers in the #include and #import lines of a header that can be those
// of the framework with this name.
std::vector<Reference> parseIncludes(const std::string &text,
                                     const std::string &framework) {
  std::vector<Reference> references;
  std::istringstream lines(text);
  std::string line;

  while (std::getline(lines, line)) {
    line = util::trimSpace(line);

    if (line.empty() || line[0] != '#')
      continue;

    line = util::trimSpace(line.substr(1));
    const size_t start = line.find_first_of("\"<");

    if (start == std::string::npos || (!util::startsWith(line, "import") &&
                                       !util::startsWith(line, "include")))
      continue;

    const size_t end = line.find_first_of("\">", start + 1);

    if (end == std::string::npos)
      continue;

    const std::string name = line.substr(start + 1, end - start - 1);
    const size_t slash = name.find('/');
    const bool own = slash != std::string::npos &&
                     name.compare(0, slash, framework) == 0;

    // <Other/Name.h> is the header of another framework. "dir/Name.h" and
    // <Name.h> can be another file with that name.
    if (line[start] == '<') {
      if (slash == std::string::npos || own)
        references.push_back({name, !own});
    } else {
      references.push_back({name, slash != std::string::npos && !own});
    }
  }

  return references;
}

} // unnamed namespace

std::string formatSwiftOnlyModuleMap(const settings::Table &table) {
  return "framework module " + table.get("PRODUCT_MODULE_NAME") +
         " {\n  header \"" + getSwiftHeaderName(table) + "\"\n}\n";
}

SwiftModuleMap planSwiftModuleMap(const settings::Table &table,
                                  const std::string &map,
                                  const std::string &source) {
  const std::string base = table.get("TARGET_TEMP_DIR") + "/";
  SwiftModuleMap result;
  result.overlay = base + "unextended-module-overlay.yaml";
  result.unextended = base + "unextended-module.modulemap";
  result.mapped = getFramework(table) + "/Modules/module.modulemap";
  const struct {
    std::string output;
    std::string submodule;
    const char *partName;
  } maps[] = {
      {base + "module.modulemap", formatSubmodule(table, "Swift", "header"),
       "module-swiftextension.modulemap"},
      {result.unextended, formatSubmodule(table, "__Swift", "exclude header"),
       "unextended-module-swiftunextension.modulemap"},
  };

  for (const auto &each : maps) {
    if (source.empty()) {
      Step step = makeStep(table, "WriteAuxiliaryFile", each.output);
      step.content = map + each.submodule;
      result.steps.push_back(step);
      continue;
    }

    Step part = makeStep(table, "WriteAuxiliaryFile", base + each.partName);
    part.content = each.submodule;
    result.steps.push_back(part);
    Step step = makeStep(table, "Concatenate", each.output);
    step.title += " " + getTitlePath(source) + " " + part.title;
    step.inputs = {source, part.outputs[0]};
    step.command = {"builtin-concatenate", each.output, source,
                    part.outputs[0]};
    result.steps.push_back(step);
  }

  Step overlay = makeStep(table, "WriteAuxiliaryFile", result.overlay);
  overlay.content = formatOverlay(table, result.unextended);
  result.steps.push_back(overlay);
  return result;
}

ModuleHeaders
findModuleHeaders(const std::string &file, const std::string &framework,
                  const std::map<std::string, std::string> &headers) {
  ModuleHeaders module;
  // With whether it is only maybe read.
  std::vector<std::pair<std::string, bool>> pending = {{file, false}};

  while (!pending.empty()) {
    const std::string path = pending.back().first;
    const bool maybe = pending.back().second;
    pending.pop_back();
    util::Bytes data;

    if (!util::readFile(path, data)) {
      module.complete = false;
      continue;
    }

    const std::string text = util::toString(data);

    for (const Reference &reference :
         util::endsWith(path, ".modulemap")
             ? parseModuleMap(text, module.complete)
             : parseIncludes(text, framework)) {
      const auto header = headers.find(util::getBaseName(reference.name));

      if (header == headers.end() || module.files.count(header->second))
        continue;

      const bool unsure = maybe || reference.maybe;

      // Found again for sure, its includes are followed again.
      if (unsure) {
        if (!module.maybe.insert(header->second).second)
          continue;
      } else {
        module.maybe.erase(header->second);
        module.files.insert(header->second);
      }

      pending.push_back({header->second, unsure});
    }
  }

  return module;
}

} // namespace plan

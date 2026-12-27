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

#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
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

} // namespace plan

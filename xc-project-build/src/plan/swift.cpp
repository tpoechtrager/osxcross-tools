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


#include "plan/swift.h"

#include <algorithm>
#include <map>
#include <utility>

#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/swift-compiler.h"
#include "plan/swift-flags.h"

namespace plan {
namespace {

void append(std::vector<std::string> &to,
            const std::vector<std::string> &items) {
  to.insert(to.end(), items.begin(), items.end());
}

bool isFramework(const settings::Table &table) {
  return table.get("WRAPPER_EXTENSION") == "framework";
}

// What swiftc writes for the module of an architecture, next to its objects.
struct ModuleFiles {
  explicit ModuleFiles(const settings::Table &archTable) {
    const std::string dir = archTable.get("PER_ARCH_OBJECT_FILE_DIR");
    const std::string base =
        util::joinPath(dir, getSwiftModuleName(archTable));
    const std::string name = getSwiftHeaderName(archTable);
    module = base + ".swiftmodule";
    documentation = base + ".swiftdoc";
    sourceInfo = base + ".swiftsourceinfo";
    descriptor = base + ".abi.json";

    if (emitsSwiftInterface(archTable)) {
      interface = base + ".swiftinterface";
      privateInterface = base + ".private.swiftinterface";
    }

    header = name.empty() ? name : util::joinPath(dir, name);
  }

  std::string module;
  std::string documentation;
  std::string sourceInfo;
  std::string descriptor; // of the ABI
  // Empty without a module interface.
  std::string interface;
  std::string privateInterface;
  std::string header; // empty without a name for it
};

// The files of a run of swiftc that have no option of their own.
struct OutputFiles {
  // base is <object directory>/<target>, without ending. A source must
  // not have the name of these files: see getSwiftModuleStems().
  OutputFiles(const std::string &base, bool wholeModule)
      : map(base + "-OutputFileMap.json"), primary(base + "-primary"),
        dependencies(primary + (wholeModule ? ".d" : "-emit-module.d")) {}

  std::string map;
  std::string primary;
  // Lists what the module was made from. One job of a whole module build
  // makes everything; otherwise, that of the module has all imports.
  std::string dependencies;
};

std::string formatOutputFileMap(const OutputFiles &files,
                                const std::vector<SwiftSource> &sources,
                                bool wholeModule) {
  plist::Value module = plist::makeDict();
  const std::pair<const char *, const char *> entries[] = {
      {"dependencies", ".d"},
      {"diagnostics", ".dia"},
      {"emit-module-dependencies", "-emit-module.d"},
      {"emit-module-diagnostics", "-emit-module.dia"},
      {"swift-dependencies", ".swiftdeps"},
  };

  for (const auto &entry : entries)
    module.set(entry.first, plist::makeString(files.primary + entry.second));

  plist::Value map = plist::makeDict();
  map.set("", module);

  for (const SwiftSource &source : sources) {
    const std::string base = source.object.substr(0, source.object.size() - 2);
    plist::Value outputs = plist::makeDict();
    outputs.set("object", plist::makeString(source.object));

    if (!wholeModule) {
      outputs.set("dependencies", plist::makeString(base + ".d"));
      outputs.set("diagnostics", plist::makeString(base + ".dia"));
      outputs.set("swift-dependencies", plist::makeString(base + ".swiftdeps"));
    }

    map.set(source.path, outputs);
  }

  return json::write(map);
}

Step makeFileStep(const settings::Table &table, const std::string &path,
                  const std::string &content) {
  Step step;
  step.kind = "WriteAuxiliaryFile";
  step.title = getTitlePath(path);
  step.dir = table.get("SRCROOT");
  step.content = content;
  step.outputs = {path};
  return step;
}

// Whether the archive or universal file at path has objects of Swift: their
// autolink entries or their sections.
bool hasSwiftObjects(const std::string &path) {
  static std::map<std::string, bool> found;
  const auto known = found.find(path);

  if (known != found.end())
    return known->second;

  util::Bytes data;
  bool swift = false;
  const std::string archive = "!<arch>\n";

  // A universal file starts with 0xcafebabe or 0xcafebabf.
  if (util::isRegularFile(path) && util::readFile(path, data) &&
      data.size() > archive.size() &&
      (std::equal(archive.begin(), archive.end(), data.begin()) ||
       (data[0] == 0xca && data[1] == 0xfe && data[2] == 0xba))) {
    for (const std::string &entry :
         {std::string("-lswiftCore"), std::string("_swift_FORCE_LOAD_"),
          std::string("__swift5_")})
      swift |= std::search(data.begin(), data.end(), entry.begin(),
                           entry.end()) != data.end();
  }

  return found[path] = swift;
}

} // unnamed namespace

const char *const SwiftCompileKind = "SwiftDriver\\ Compilation";
const char *const SwiftHeaderKind = "SwiftMergeGeneratedHeaders";

std::vector<std::string> getSwiftModuleStems(const std::string &targetName) {
  return {targetName + "-primary", targetName + "-primary-emit-module"};
}

std::vector<Step> planSwiftCompile(const settings::Table &archTable,
                                   const SwiftInputs &inputs) {
  const std::string dir = archTable.get("PER_ARCH_OBJECT_FILE_DIR");
  const std::string fileList =
      util::joinPath(dir, archTable.get("PRODUCT_NAME") + ".SwiftFileList");
  const bool wholeModule = isSwiftWholeModule(archTable);
  const bool incremental =
      !wholeModule &&
      isYesByDefault(archTable, "SWIFT_ENABLE_INCREMENTAL_COMPILATION");
  const OutputFiles files(util::joinPath(dir, archTable.get("TARGET_NAME")),
                          wholeModule);
  const ModuleFiles module(archTable);
  const SwiftCompiler compiler = getSwiftCompiler(archTable, inputs.arch);
  std::vector<std::string> paths;
  std::string list;

  for (const SwiftSource &source : inputs.sources) {
    paths.push_back(source.path);
    // The driver takes the quoting of a shell in the list.
    list += getTitlePath(source.path) + "\n";
  }

  const SwiftOptions options = getSwiftOptions(archTable, paths);
  Step step;
  step.kind = SwiftCompileKind;
  step.title = getTitlePath(archTable.get("TARGET_NAME")) + " normal " +
               inputs.arch + " com.apple.xcode.tools.swift.compiler";
  step.dir = archTable.get("SRCROOT");
  step.usesSwift = true;
  step.swiftArch = inputs.arch;
  step.toolIdentity = compiler.version;
  step.checksOutputs = true;
  step.dependencyFile = files.dependencies;

  std::vector<std::string> &c = step.command;
  c = compiler.command;

  if (!inputs.bridgingHeader.empty() &&
      !isYesByDefault(archTable, "SWIFT_PRECOMPILE_BRIDGING_HEADER"))
    c.push_back("-disable-bridging-pch");

  append(c, options.module);
  c.push_back("@" + fileList);
  append(c, options.language);
  append(c, {"-sdk", archTable.get("SDKROOT"), "-target", inputs.triple});
  append(c, options.codegen);
  append(c, getSwiftSearchPaths(archTable));

  for (const std::string &moduleDir : inputs.moduleDirs)
    append(c, {"-I", moduleDir, "-F", moduleDir});

  c.push_back("-c");

  // Without -num-threads, a whole module has a single object.
  if (wholeModule) {
    append(c, {"-num-threads", std::to_string(inputs.jobs)});
  } else {
    c.push_back("-j" + std::to_string(inputs.jobs));

    if (isYesByDefault(archTable, "SWIFT_ENABLE_BATCH_MODE"))
      c.push_back("-enable-batch-mode");
  }

  if (incremental)
    c.push_back("-incremental");

  append(c, {"-output-file-map", files.map, "-no-color-diagnostics",
             "-emit-dependencies", "-emit-module", "-emit-module-path",
             module.module, "-serialize-diagnostics"});

  if (!module.interface.empty())
    append(c, {"-emit-module-interface-path", module.interface,
               "-emit-private-module-interface-path", module.privateInterface});

  append(c, getSwiftClangOptions(archTable, inputs.headerArguments));

  if (!module.header.empty())
    append(c, {"-emit-objc-header", "-emit-objc-header-path", module.header});

  if (!inputs.bridgingHeader.empty())
    append(c, {"-import-objc-header", inputs.bridgingHeader});

  if (inputs.underlyingModule.importsObjC)
    c.push_back("-import-underlying-module");

  if (!inputs.underlyingModule.overlay.empty())
    append(c, {"-Xcc", "-ivfsoverlay", "-Xcc",
               inputs.underlyingModule.overlay});

  // Xcode compiles the interfaces in a step of their own, after the module.
  if (!module.interface.empty())
    c.push_back("-verify-emitted-module-interface");

  append(c, {"-working-directory", step.dir});

  if (!wholeModule)
    append(c, {"-experimental-emit-module-separately", "-disable-cmo"});
  else if (isSwiftLibraryEvolution(archTable))
    append(c, {"-emit-module-separately-wmo", "-disable-cmo"});
  else
    c.push_back("-no-emit-module-separately-wmo");

  step.inputs = paths;
  append(step.inputs, {fileList, files.map});

  if (!inputs.bridgingHeader.empty())
    step.inputs.push_back(inputs.bridgingHeader);

  if (!inputs.underlyingModule.overlay.empty())
    append(step.inputs, {inputs.underlyingModule.overlay,
                         inputs.underlyingModule.unextended});

  if (!compiler.file.empty())
    step.inputs.push_back(compiler.file);

  for (const SwiftSource &source : inputs.sources)
    step.outputs.push_back(source.object);

  append(step.outputs, {module.module, module.documentation, module.sourceInfo,
                        module.descriptor});

  if (!module.interface.empty())
    append(step.outputs, {module.interface, module.privateInterface});

  if (!module.header.empty())
    step.outputs.push_back(module.header);

  // The build record of the driver, which it names after the entry
  // "swift-dependencies" of the module.
  if (incremental)
    step.incrementalState = {files.primary + ".priors"};

  return {makeFileStep(archTable, fileList, list),
          makeFileStep(archTable, files.map,
                       formatOutputFileMap(files, inputs.sources,
                                           wholeModule)),
          step};
}

std::string getSwiftHeaderPath(const settings::Table &table) {
  const std::string name = getSwiftHeaderName(table);

  // Measured with Xcode 27.3: without the module, the header is not merged
  // either.
  if (name.empty() || !isYesByDefault(table, "SWIFT_INSTALL_MODULE"))
    return std::string();

  if (installsSwiftHeader(table))
    return util::joinPath(
        util::joinPath(table.get("TARGET_BUILD_DIR"),
                       table.get("PUBLIC_HEADERS_FOLDER_PATH")),
        name);

  const std::string dir = table.get("SWIFT_OBJC_INTERFACE_HEADER_DIR");
  return util::joinPath(dir.empty() ? table.get("DERIVED_FILE_DIR") : dir,
                        name);
}

Step planSwiftHeader(const settings::Table &table,
                     const std::vector<std::string> &archs,
                     const std::string &path) {
  Step step;
  step.kind = SwiftHeaderKind;
  step.title = getTitlePath(path);
  step.dir = table.get("SRCROOT");
  step.usesSwift = true;
  step.command = {"builtin-swiftHeaderTool"};

  for (const std::string &arch : archs) {
    const std::string header =
        ModuleFiles(getArchSettings(table, arch)).header;
    step.title += " " + getTitlePath(header);
    append(step.command, {"-arch", arch, header});
    step.inputs.push_back(header);
  }

  append(step.command, {"-o", path});
  step.outputs = {path};
  return step;
}

std::string getSwiftModuleDir(const settings::Table &table) {
  if (!isYesByDefault(table, "SWIFT_INSTALL_MODULE"))
    return std::string();

  const std::string dir =
      isFramework(table) ? util::joinPath(table.get("TARGET_BUILD_DIR"),
                                          table.get("MODULES_FOLDER_PATH"))
                         : table.get("BUILT_PRODUCTS_DIR");
  return util::joinPath(dir, getSwiftModuleName(table) + ".swiftmodule");
}

std::vector<SwiftModuleFile>
getSwiftModuleFiles(const settings::Table &table,
                    const std::vector<std::string> &archs,
                    const std::string &dir) {
  std::vector<SwiftModuleFile> files;

  for (const std::string &arch : archs) {
    const settings::Table archTable = getArchSettings(table, arch);
    const ModuleFiles module(archTable);
    const std::string base = util::joinPath(
        dir, getSwiftCompiler(archTable, arch).moduleTriple);
    files.push_back({module.module, base + ".swiftmodule"});
    files.push_back({module.documentation, base + ".swiftdoc"});

    if (isYesByDefault(table, "SWIFT_INSTALL_MODULE_ABI_DESCRIPTOR"))
      files.push_back({module.descriptor, base + ".abi.json"});

    if (!module.interface.empty()) {
      files.push_back({module.interface, base + ".swiftinterface"});
      files.push_back(
          {module.privateInterface, base + ".private.swiftinterface"});
    }

    // The locations of the sources are not for others.
    if (!table.isYes("DEPLOYMENT_POSTPROCESSING"))
      files.push_back(
          {module.sourceInfo,
           util::joinPath(dir, "Project/" + util::getBaseName(base) +
                                   ".swiftsourceinfo")});
  }

  return files;
}

std::vector<std::string>
getSwiftLibraryDirs(const settings::Table &archTable, const std::string &arch) {
  std::vector<std::string> dirs;
  const SwiftCompiler compiler = getSwiftCompiler(archTable, arch);

  // Its own directory for the platform comes first. The others are those of
  // the system, which are relative to the SDK.
  if (!compiler.runtimeLibraryPaths.empty())
    dirs.push_back(compiler.runtimeLibraryPaths[0]);

  dirs.push_back(archTable.get("SDKROOT") + "/usr/lib/swift");
  return dirs;
}

settings::Table getSwiftLinkSettings(const settings::Table &archTable) {
  settings::Table table = archTable;
  const std::vector<std::string> runpaths =
      table.getList("LD_RUNPATH_SEARCH_PATHS");

  if (std::find(runpaths.begin(), runpaths.end(), "/usr/lib/swift") ==
      runpaths.end())
    table.push("LD_RUNPATH_SEARCH_PATHS", "/usr/lib/swift $(inherited)");

  return table;
}

std::vector<std::string>
getSwiftLinkOptions(const settings::Table &archTable, const std::string &arch,
                    bool ownSources, const std::vector<std::string> &command) {
  std::vector<std::string> options;

  if (ownSources && std::find(command.begin(), command.end(),
                              "-fobjc-link-runtime") == command.end())
    options.push_back("-fobjc-link-runtime");

  for (const std::string &dir : getSwiftLibraryDirs(archTable, arch))
    options.push_back("-L" + dir);

  if (ownSources)
    append(options, {"-Xlinker", "-add_ast_path", "-Xlinker",
                     ModuleFiles(archTable).module});

  return options;
}

bool linksSwiftLibrary(const settings::Table &table,
                       const std::vector<std::string> &command,
                       const std::vector<std::string> &files) {
  const std::string root = table.get("SRCROOT");
  const auto getPath = [&root](const std::string &path) {
    return path[0] == '/' ? path : util::joinPath(root, path);
  };
  std::vector<std::string> skipped;

  for (const char *name :
       {"BUILT_PRODUCTS_DIR", "OBJROOT", "SYMROOT", "SDKROOT"}) {
    if (!table.get(name).empty())
      skipped.push_back(getPath(table.get(name)) + "/");
  }

  const auto isSwiftLibrary = [&](const std::string &name) {
    const std::string path = getPath(name);

    for (const std::string &dir : skipped) {
      if (util::startsWith(path, dir))
        return false;
    }

    return hasSwiftObjects(path);
  };

  // What -l and -framework name, in the search paths of the settings and of
  // the command.
  const auto isFound = [&](const std::string &setting, const char *option,
                           const std::string &name) {
    std::vector<std::string> dirs = getSearchPaths(table, setting);

    for (const std::string &arg : command) {
      if (util::startsWith(arg, option) && arg.size() > 2)
        dirs.push_back(arg.substr(2));
    }

    for (const std::string &dir : dirs) {
      if (isSwiftLibrary(util::joinPath(dir, name)))
        return true;
    }

    return false;
  };

  for (const std::string &file : files) {
    if (!file.empty() && isSwiftLibrary(file))
      return true;
  }

  for (size_t i = 0; i < command.size(); ++i) {
    const std::string &arg = command[i];

    if (util::startsWith(arg, "-l") && arg.size() > 2) {
      if (isFound("LIBRARY_SEARCH_PATHS", "-L",
                  "lib" + arg.substr(2) + ".a"))
        return true;
    } else if ((arg == "-framework" || arg == "-weak_framework") &&
               i + 1 < command.size()) {
      const std::string &name = command[++i];

      if (isFound("FRAMEWORK_SEARCH_PATHS", "-F",
                  name + ".framework/" + name))
        return true;
    } else if (util::endsWith(arg, ".a") && arg[0] != '-') {
      if (isSwiftLibrary(arg))
        return true;
    }
  }

  return false;
}

} // namespace plan

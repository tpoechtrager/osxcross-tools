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

#include "package/translate.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "settings/table.h"
#include "xcframework/xcframework.h"

namespace package {

namespace {

// As Xcode: a package is built for debugging in every configuration whose
// name has "debug" in it, and for release in all others.
bool isDebug(const std::string &configuration) {
  std::string lower;

  for (char c : configuration)
    lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

  return lower.find("debug") != std::string::npos;
}

const char *const Platforms =
    "macosx iphoneos iphonesimulator appletvos appletvsimulator watchos "
    "watchsimulator xros xrsimulator";

// A list item of a setting, quoted if it has to be, with '$' kept literal.
std::string item(const std::string &text) {
  if (text.find_first_of(" \t\"'\\") == std::string::npos)
    return settings::escapeValue(text);

  std::string quoted = "\"";

  for (char c : text) {
    if (c == '"' || c == '\\')
      quoted += '\\';

    quoted += c;
  }

  return settings::escapeValue(quoted + "\"");
}

// The same for a path below a directory that a setting names.
std::string below(const char *setting, const std::string &path) {
  return "\"$(" + std::string(setting) + ")/" +
         settings::escapeValue(path) + "\"";
}

plist::Value makeString(const std::string &text) {
  plist::Value value;
  value.type = plist::Value::STRING;
  value.string = text;
  return value;
}

void set(plist::Value &dict, const std::string &name,
         const std::string &text) {
  dict.keys.push_back(name);
  dict.values.push_back(makeString(text));
}

std::string lower(std::string text) {
  for (char &c : text)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

  return text;
}

std::string getModuleName(const std::string &name) {
  std::string module = name;

  for (char &c : module) {
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
      c = '_';
  }

  if (!module.empty() && std::isdigit(static_cast<unsigned char>(module[0])))
    module[0] = '_';

  return module;
}

// A condition for each platform and configuration it names, as the
// conditions of settings: "[sdk=iphone*][config=Debug]".
std::vector<std::string>
getSuffixes(const Condition &condition,
            const std::vector<std::string> &configurations) {
  std::vector<std::string> sdks, configs;

  for (const std::string &platform : condition.platforms) {
    if (platform == "macos")
      sdks.push_back("[sdk=macosx*]");
    else if (platform == "ios")
      sdks.push_back("[sdk=iphone*]");
    else if (platform == "tvos")
      sdks.push_back("[sdk=appletv*]");
    else if (platform == "watchos")
      sdks.push_back("[sdk=watch*]");
    else if (platform == "visionos")
      sdks.push_back("[sdk=xr*]");
  }

  // Platforms that no SDK here has.
  if (!condition.platforms.empty() && sdks.empty())
    return {};

  for (const std::string &name : configurations) {
    if (!condition.configuration.empty() &&
        isDebug(name) == (condition.configuration == "debug"))
      configs.push_back("[config=" + name + "]");
  }

  if (sdks.empty())
    sdks.push_back("");

  if (condition.configuration.empty())
    configs.push_back("");

  std::vector<std::string> suffixes;

  for (const std::string &sdk : sdks) {
    for (const std::string &config : configs)
      suffixes.push_back(sdk + config);
  }

  return suffixes;
}

std::string getExtension(const std::string &path) {
  const std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');
  return dot == std::string::npos || dot == 0 ? "" : name.substr(dot + 1);
}

bool isSource(const std::string &extension) {
  static const char *const Extensions[] = {"swift", "c",  "m", "mm", "cpp",
                                           "cc",    "cxx", "s", "S"};
  return std::find(std::begin(Extensions), std::end(Extensions), extension) !=
         std::end(Extensions);
}

// The resources that SwiftPM processes without a rule.
bool isDefaultResource(const std::string &extension) {
  static const char *const Extensions[] = {
      "xib", "storyboard", "xcassets", "xcdatamodeld", "xcdatamodel",
      "xcstrings"};
  return std::find(std::begin(Extensions), std::end(Extensions), extension) !=
         std::end(Extensions);
}

std::string getFileType(const std::string &extension) {
  static const char *const Types[][2] = {
      {"swift", "sourcecode.swift"},    {"c", "sourcecode.c.c"},
      {"m", "sourcecode.c.objc"},       {"mm", "sourcecode.cpp.objcpp"},
      {"cpp", "sourcecode.cpp.cpp"},    {"cc", "sourcecode.cpp.cpp"},
      {"cxx", "sourcecode.cpp.cpp"},    {"s", "sourcecode.asm"},
      {"S", "sourcecode.asm"},          {"png", "image.png"},
      {"plist", "text.plist.xml"},      {"strings", "text.plist.strings"},
      {"xib", "file.xib"},              {"storyboard", "file.storyboard"},
      {"xcassets", "folder.assetcatalog"},
      {"xcdatamodel", "wrapper.xcdatamodel"},
      {"xcstrings", "text.json.xcstrings"},
      {"metal", "sourcecode.metal"}};

  for (const auto &type : Types) {
    if (extension == type[0])
      return type[1];
  }

  return "file";
}

// The target of a package in a project in memory.
struct Node {
  const Package *package = nullptr;
  const Target *target = nullptr;
  std::string projectPath, id;
  bool cxx = false, c = false, swift = false;
  std::string headers; // the public headers of a C target
  std::string moduleMap;
  std::string bundle;    // "Pkg_Target.bundle"
  std::string bundleID;  // the target that makes it
  std::string xcframework; // of a binary target
  bool dynamic = false;    // a dynamic XCFramework
  // The targets that this one depends on, with the conditions.
  std::vector<std::pair<Node *, Condition>> dependencies;
};

struct Use {
  Node *node;
  Condition condition;
};

class Translator {
public:
  Translator(project::Container &result, const std::vector<Package> &all,
             const std::string &generated,
             std::vector<std::string> &messages, std::string &message)
      : container(result), packages(all), generatedDir(generated),
        warnings(messages), error(message) {}

  bool run() {
    collectConfigurations();

    for (size_t i = 0; i < container.projects.size(); ++i) {
      for (auto &entry : container.projects[i].targetObjects) {
        if (!wireConsumer(i, entry.second))
          return false;
      }
    }

    for (auto &entry : projects)
      container.projects.push_back(entry.second);

    return true;
  }

private:
  project::Container &container;
  const std::vector<Package> &packages;
  const std::string generatedDir;
  std::vector<std::string> &warnings;
  std::string &error;
  std::vector<std::string> configurations;
  // The projects in memory, by package identity; appended at the end so
  // that the consumers keep their place.
  std::map<std::string, project::Project> projects;
  std::map<std::pair<const Package *, std::string>, Node> nodes;
  // The dynamic products that have a framework target.
  std::map<std::pair<const Package *, std::string>, std::string> frameworks;

  void collectConfigurations() {
    for (const project::Project &project : container.projects) {
      for (const std::string &name : project.getConfigurationNames()) {
        if (std::find(configurations.begin(), configurations.end(), name) ==
            configurations.end())
          configurations.push_back(name);
      }
    }
  }

  bool fail(const Package &package, const std::string &message) {
    error = "package '" + package.identity + "': " + message;
    return false;
  }

  // The package and product of a name, in the package of that identity or
  // manifest name if given.
  const Package *findProduct(const std::string &product,
                             const std::string &packageName,
                             const Product *&found) const {
    for (const Package &package : packages) {
      if (!packageName.empty() &&
          lower(packageName) != lower(package.identity) &&
          packageName != package.manifest.name)
        continue;

      found = package.manifest.findProduct(product);

      if (found)
        return &package;
    }

    return nullptr;
  }

  project::Project &getProject(const Package &package) {
    project::Project &project = projects[package.identity];

    if (!project.path.empty())
      return project;

    // The sources are named by absolute paths. The directory of the first
    // project makes its products go where those of the consumers go.
    const project::Project &first = container.projects[0];
    project.path = package.dir + "/" + package.manifest.name + ".xcodeproj";
    project.name = package.manifest.name;
    project.sourceDir = first.sourceDir;
    project.id = "PACKAGE";
    project.buildConfigurationList = "PROJECT-CONFIGURATIONS";
    project::ConfigurationList &list =
        project.configurationLists[project.buildConfigurationList];
    list.id = project.buildConfigurationList;
    list.defaultConfigurationName = "Release";

    for (const std::string &name : configurations) {
      project::BuildConfiguration &config =
          project.buildConfigurations["PROJECT-" + name];
      config.id = "PROJECT-" + name;
      config.name = name;
      config.buildSettings = getProjectSettings(package, name);
      list.configurations.push_back(config.id);
    }

    return project;
  }

  plist::Value getProjectSettings(const Package &package,
                                  const std::string &configuration) const {
    plist::Value settings = plist::makeDict();
    const bool debug = isDebug(configuration);
    set(settings, "SDKROOT", "macosx");
    set(settings, "SUPPORTED_PLATFORMS", Platforms);
    set(settings, "ALLOW_TARGET_PLATFORM_SPECIALIZATION", "YES");
    set(settings, "SUPPORTS_MACCATALYST", "YES");
    set(settings, "ALWAYS_SEARCH_USER_PATHS", "NO");
    set(settings, "CLANG_ENABLE_MODULES", "YES");
    set(settings, "CLANG_ENABLE_OBJC_ARC", "YES");
    set(settings, "SKIP_INSTALL", "YES");
    set(settings, "ONLY_ACTIVE_ARCH", debug ? "YES" : "NO");
    set(settings, "GCC_OPTIMIZATION_LEVEL", debug ? "0" : "s");
    set(settings, "SWIFT_OPTIMIZATION_LEVEL", debug ? "-Onone" : "-O");
    set(settings, "SWIFT_COMPILATION_MODE",
        debug ? "singlefile" : "wholemodule");
    set(settings, "ENABLE_TESTABILITY", debug ? "YES" : "NO");
    set(settings, "SWIFT_ACTIVE_COMPILATION_CONDITIONS",
        debug ? "SWIFT_PACKAGE DEBUG Xcode" : "SWIFT_PACKAGE Xcode");
    set(settings, "GCC_PREPROCESSOR_DEFINITIONS",
        debug ? "SWIFT_PACKAGE DEBUG=1" : "SWIFT_PACKAGE");

    // SwiftPM's defaults for a package that names no version.
    std::map<std::string, std::string> versions = {
        {"macos", "12.0"},  {"ios", "12.0"},      {"tvos", "12.0"},
        {"watchos", "4.0"}, {"visionos", "1.0"}};

    for (const auto &platform : package.manifest.platforms)
      versions[platform.first] = platform.second;

    set(settings, "MACOSX_DEPLOYMENT_TARGET", versions["macos"]);
    set(settings, "IPHONEOS_DEPLOYMENT_TARGET", versions["ios"]);
    set(settings, "TVOS_DEPLOYMENT_TARGET", versions["tvos"]);
    set(settings, "WATCHOS_DEPLOYMENT_TARGET", versions["watchos"]);
    set(settings, "XROS_DEPLOYMENT_TARGET", versions["visionos"]);

    // Xcode shows no warnings of packages that it fetched.
    if (package.versioned) {
      set(settings, "SWIFT_SUPPRESS_WARNINGS", "YES");
      set(settings, "GCC_WARN_INHIBIT_ALL_WARNINGS", "YES");
    }

    return settings;
  }

  // Adds a target with its configurations and phases.
  project::Target &addTarget(project::Project &project, const std::string &id,
                             const std::string &name,
                             const std::string &productType,
                             const plist::Value &settings) {
    project::Target &target = project.targetObjects[id];
    target.id = id;
    target.isa = "PBXNativeTarget";
    target.kind = project::NATIVE;
    target.name = name;
    target.productName = name;
    target.productType = productType;
    target.buildConfigurationList = id + "-CONFIGURATIONS";
    project::ConfigurationList &list =
        project.configurationLists[target.buildConfigurationList];
    list.id = target.buildConfigurationList;
    list.defaultConfigurationName = "Release";

    for (const std::string &configuration : configurations) {
      project::BuildConfiguration &config =
          project.buildConfigurations[id + "-" + configuration];
      config.id = id + "-" + configuration;
      config.name = configuration;
      config.buildSettings = settings;
      list.configurations.push_back(config.id);
    }

    project.targets.push_back(id);
    return target;
  }

  // The build file of a path in the phase of that type, which is added if
  // the target has none. An empty base: the path is absolute.
  std::string addFile(project::Project &project, project::Target &target,
                      project::PhaseType type, const std::string &path,
                      const std::string &base = std::string(),
                      const std::string &fileType = std::string()) {
    project::BuildPhase *phase = nullptr;

    for (const std::string &id : target.buildPhases) {
      auto found = project.buildPhases.find(id);

      if (found != project.buildPhases.end() && found->second.type == type &&
          (type != project::COPY_FILES || found->second.id ==
                                              target.id + "-PACKAGE-COPY"))
        phase = &found->second;
    }

    if (!phase) {
      const std::string id =
          target.id + (type == project::COPY_FILES
                           ? "-PACKAGE-COPY"
                           : "-PHASE-" + std::to_string(type));
      phase = &project.buildPhases[id];
      phase->id = id;
      phase->type = type;
      phase->isa = type == project::SOURCES      ? "PBXSourcesBuildPhase"
                   : type == project::FRAMEWORKS ? "PBXFrameworksBuildPhase"
                   : type == project::RESOURCES  ? "PBXResourcesBuildPhase"
                                                 : "PBXCopyFilesBuildPhase";
      phase->runOnlyForDeploymentPostprocessing = false;
      phase->dstSubfolderSpec = -1;
      phase->showEnvVarsInLog = true;
      phase->alwaysOutOfDate = false;
      target.buildPhases.push_back(id);
    }

    const std::string reference =
        "PACKAGE-FILE-" + std::to_string(project.fileReferences.size());
    project::FileReference &ref = project.fileReferences[reference];
    ref.id = reference;
    ref.isa = "PBXFileReference";
    ref.path = path;
    ref.sourceTree = base.empty() ? "<absolute>" : base;
    ref.lastKnownFileType =
        fileType.empty() ? getFileType(getExtension(path)) : fileType;
    const std::string build = reference + "-BUILD";
    project::BuildFile &file = project.buildFiles[build];
    file.id = build;
    file.fileRef = reference;
    phase->files.push_back(build);
    return build;
  }

  void addDependency(project::Project &project, project::Target &target,
                     const std::string &projectPath, const std::string &id,
                     const std::vector<std::string> &filters) {
    const std::string key = "PACKAGE-DEPENDENCY-" + target.id + "-" + id;

    if (project.targetDependencies.count(key))
      return;

    project::TargetDependency &dependency = project.targetDependencies[key];
    dependency.id = key;
    dependency.target = id;
    dependency.packageProject = projectPath;
    dependency.platformFilters = filters;
    target.dependencies.push_back(key);
  }

  std::string getGenerated(const Package &package, const std::string &target,
                           const std::string &name) const {
    return generatedDir + "/" + package.identity + "/" + target + "/" + name;
  }

  // Writes a generated file, only if it changes, so that builds stay as they
  // are.
  bool writeGenerated(const std::string &path, const std::string &text) {
    util::Bytes data;

    if (util::readFile(path, data) &&
        std::string(data.begin(), data.end()) == text)
      return true;

    if (!util::makeDirectories(util::getDirName(path)) ||
        !util::writeFile(path, util::Bytes(text.begin(), text.end()))) {
      error = "cannot write " + path;
      return false;
    }

    return true;
  }

  // Whether a path is below one of the entries of a manifest list.
  static bool isBelow(const std::string &path,
                      const std::vector<std::string> &list) {
    for (std::string entry : list) {
      while (entry.size() > 1 && entry.back() == '/')
        entry.pop_back();

      if (entry == "." || path == entry ||
          path.compare(0, entry.size() + 1, entry + "/") == 0)
        return true;
    }

    return false;
  }

  // The files of a target: its sources, and the resources with whether they
  // are copied as they are.
  bool listFiles(const Package &package, const Target &target,
                 const std::string &root, const std::string &relative,
                 std::vector<std::string> &sources,
                 std::vector<std::pair<std::string, bool>> &resources,
                 int depth) {
    std::vector<std::string> names;
    const std::string dir =
        relative.empty() ? root : util::joinPath(root, relative);

    if (depth > 32 || !util::listDirectory(dir, names))
      return fail(package, "cannot list " + dir);

    for (const std::string &name : names) {
      const std::string path = relative.empty() ? name : relative + "/" + name;
      const std::string full = util::joinPath(root, path);

      if (name[0] == '.' || isBelow(path, target.exclude))
        continue;

      const Resource *declared = nullptr;

      for (const Resource &resource : target.resources) {
        std::string entry = resource.path;

        while (entry.size() > 1 && entry.back() == '/')
          entry.pop_back();

        if (entry == path)
          declared = &resource;
      }

      const std::string extension = getExtension(name);
      const bool directory = util::isDirectory(full);

      if (declared && (declared->copy || !directory)) {
        resources.push_back(std::make_pair(full, declared->copy));
      } else if (declared || isBelow(path, getResourcePaths(target))) {
        if (directory && !isDefaultResource(extension) &&
            extension != "lproj") {
          if (!listFiles(package, target, root, path, sources, resources,
                         depth + 1))
            return false;
        } else {
          resources.push_back(std::make_pair(full, false));
        }
      } else if (isDefaultResource(extension) || extension == "lproj") {
        resources.push_back(std::make_pair(full, false));
      } else if (directory) {
        if (!listFiles(package, target, root, path, sources, resources,
                       depth + 1))
          return false;
      } else if (isSource(extension) &&
                 (target.sources.empty() || isBelow(path, target.sources))) {
        sources.push_back(full);
      }
    }

    return true;
  }

  static std::vector<std::string> getResourcePaths(const Target &target) {
    std::vector<std::string> paths;

    for (const Resource &resource : target.resources) {
      if (!resource.copy)
        paths.push_back(resource.path);
    }

    return paths;
  }

  std::string findTargetDir(const Package &package,
                            const Target &target) const {
    if (!target.path.empty())
      return util::joinPath(package.dir, target.path);

    for (const char *base : {"Sources", "Source", "src", "srcs"}) {
      const std::string dir = package.dir + "/" + base + "/" + target.name;

      if (util::isDirectory(dir))
        return dir;
    }

    return util::joinPath(package.dir, "Sources");
  }

  // The node of a target and of all that it depends on.
  Node *getNode(const Package &package, const std::string &name) {
    auto key = std::make_pair(&package, name);
    auto found = nodes.find(key);

    if (found != nodes.end()) {
      if (found->second.target)
        return &found->second;

      fail(package, "target '" + name + "' depends on itself");
      return nullptr;
    }

    const Target *target = package.manifest.findTarget(name);

    if (!target) {
      fail(package, "there is no target '" + name + "'");
      return nullptr;
    }

    if (target->usesPlugins) {
      fail(package, "target '" + name +
                        "' uses a build tool plugin, which is not supported");
      return nullptr;
    }

    Node &node = nodes[key];
    node.package = &package;
    std::vector<std::pair<Node *, Condition>> dependencies;

    for (const Dependency &dependency : target->dependencies) {
      if (!addTargetDependency(package, dependency, dependencies))
        return nullptr;
    }

    node.dependencies = dependencies;

    if (target->type == "binary") {
      if (!makeBinary(package, *target, node))
        return nullptr;
    } else if (target->type == "regular" || target->type == "system") {
      if (!makeTarget(package, *target, node))
        return nullptr;
    } else {
      fail(package, "target '" + name + "' is a " + target->type +
                        " target, which is not supported");
      return nullptr;
    }

    node.target = target;
    return &node;
  }

  bool addTargetDependency(
      const Package &package, const Dependency &dependency,
      std::vector<std::pair<Node *, Condition>> &result) {
    if (dependency.kind == "target" ||
        (dependency.kind == "byName" &&
         package.manifest.findTarget(dependency.name))) {
      Node *node = getNode(package, dependency.name);

      if (!node)
        return false;

      result.push_back(std::make_pair(node, dependency.condition));
      return true;
    }

    const Product *product = nullptr;
    const Package *other =
        findProduct(dependency.name, dependency.package, product);

    if (!other)
      return fail(package,
                  "cannot find the product '" + dependency.name + "'");

    for (const std::string &name : product->targets) {
      Node *node = getNode(*other, name);

      if (!node)
        return false;

      result.push_back(std::make_pair(node, dependency.condition));
    }

    return true;
  }

  bool makeBinary(const Package &package, const Target &target, Node &node) {
    // A downloaded artifact is in the artifacts of SwiftPM.
    std::string path =
        target.url.empty()
            ? util::joinPath(package.dir, target.path)
            : generatedDir + "/../artifacts/" + package.identity + "/" +
                  target.name;

    if (!util::isDirectory(path) || !util::endsWith(path, ".xcframework")) {
      std::vector<std::string> names;
      const std::string directory =
          util::isDirectory(path) ? path
                                  : generatedDir + "/../artifacts/" +
                                        package.identity + "/" + target.name;
      path.clear();

      if (util::listDirectory(directory, names)) {
        for (const std::string &name : names) {
          if (util::endsWith(name, ".xcframework"))
            path = directory + "/" + name;
        }
      }
    }

    xcframework::XCFramework framework;
    std::string message;

    if (path.empty() || !xcframework::read(path, framework, message))
      return fail(package, "cannot use the binary target '" + target.name +
                               "': " +
                               (message.empty() ? "no XCFramework" : message));

    node.xcframework = path;

    for (const xcframework::Library &library : framework.libraries) {
      if (util::endsWith(library.libraryPath, ".framework")) {
        const std::string name = util::getBaseName(library.libraryPath);
        util::Bytes data;
        // A static framework is an archive.
        if (util::readRegularFileStart(
                path + "/" + library.identifier + "/" + library.binaryPath,
                data, 8, /*followLinks=*/true) &&
            std::string(data.begin(), data.end()) != "!<arch>\n")
          node.dynamic = true;
      } else if (util::endsWith(library.libraryPath, ".dylib")) {
        node.dynamic = true;
      }
    }

    return true;
  }

  bool writeModuleMap(const Package &package, const Target &target,
                      Node &node) {
    const std::string own = node.headers + "/module.modulemap";

    if (util::isRegularFile(own)) {
      node.moduleMap = own;
      return true;
    }

    const std::string module = getModuleName(target.name);
    const std::string umbrella = node.headers + "/" + module + ".h";
    std::string text = "module " + module + " {\n";
    text += util::isRegularFile(umbrella)
                ? "  umbrella header \"" + umbrella + "\"\n"
                : "  umbrella \"" + node.headers + "\"\n";
    text += "  export *\n}\n";
    node.moduleMap = getGenerated(package, target.name, "module.modulemap");
    return writeGenerated(node.moduleMap, text);
  }

  bool makeTarget(const Package &package, const Target &target, Node &node) {
    const std::string dir = findTargetDir(package, target);

    if (!util::isDirectory(dir))
      return fail(package, "target '" + target.name +
                               "' has no directory " + dir);

    if (target.type == "system") {
      node.headers = dir;
      node.moduleMap = dir + "/module.modulemap";

      if (!util::isRegularFile(node.moduleMap))
        return fail(package, "system library target '" + target.name +
                                 "' has no module.modulemap");

      return true;
    }

    std::vector<std::string> sources;
    std::vector<std::pair<std::string, bool>> resources;

    if (!listFiles(package, target, dir, "", sources, resources, 0))
      return false;

    for (const std::string &source : sources) {
      const std::string extension = getExtension(source);
      node.swift = node.swift || extension == "swift";
      node.c = node.c || extension != "swift";
      node.cxx = node.cxx || extension == "cpp" || extension == "cc" ||
                 extension == "cxx" || extension == "mm";
    }

    if (node.swift && node.c)
      return fail(package, "target '" + target.name +
                               "' has Swift and C sources, which SwiftPM "
                               "does not allow");

    const std::string headers = util::joinPath(
        dir, target.publicHeadersPath.empty() ? "include"
                                              : target.publicHeadersPath);

    if (!node.swift && util::isDirectory(headers)) {
      node.headers = headers;

      if (!writeModuleMap(package, target, node))
        return false;
    }

    // A target of headers only still needs a library.
    if (sources.empty()) {
      sources.push_back(getGenerated(package, target.name, "empty.c"));

      if (!writeGenerated(sources.back(), ""))
        return false;
    }

    project::Project &project = getProject(package);
    node.projectPath = project.path;
    node.id = "PACKAGE-TARGET-" + target.name;
    plist::Value settings;

    if (!getTargetSettings(package, target, dir, node, settings))
      return false;

    project::Target &result =
        addTarget(project, node.id, target.name,
                  "com.apple.product-type.library.static", settings);

    if (!resources.empty()) {
      if (!addResources(package, target, resources, node, sources))
        return false;

      result.addedSettings.push_back(
          {"SWIFT_ACTIVE_COMPILATION_CONDITIONS",
           {"SWIFT_MODULE_RESOURCE_BUNDLE_AVAILABLE"}});
    }

    for (const std::string &source : sources)
      addFile(project, result, project::SOURCES, source);

    // Compile needs the headers and modules of everything below.
    std::vector<Use> uses;
    std::set<const Node *> seen;

    for (const auto &dependency : node.dependencies)
      addUses(dependency.first, dependency.second, uses, seen);

    wire(project, result, uses, /*link=*/false, /*resources=*/false);
    return true;
  }

  bool getTargetSettings(const Package &package, const Target &target,
                         const std::string &dir, const Node &node,
                         plist::Value &settings) {
    const Manifest &manifest = package.manifest;
    settings = plist::makeDict();
    set(settings, "PRODUCT_NAME", settings::escapeValue(target.name));
    set(settings, "PRODUCT_MODULE_NAME", getModuleName(target.name));
    set(settings, "CODE_SIGNING_ALLOWED", "NO");

    // The language version of the manifest, else the one of its tools
    // version.
    std::string version = std::atof(manifest.toolsVersion.c_str()) >= 6.0
                              ? "6"
                              : "5";

    if (!manifest.swiftLanguageVersions.empty()) {
      version.clear();

      for (const std::string &each : manifest.swiftLanguageVersions) {
        if (std::atof(each.c_str()) > std::atof(version.c_str()))
          version = each;
      }
    }

    if (!manifest.cLanguageStandard.empty())
      set(settings, "GCC_C_LANGUAGE_STANDARD", manifest.cLanguageStandard);

    if (!manifest.cxxLanguageStandard.empty())
      set(settings, "CLANG_CXX_LANGUAGE_STANDARD",
          manifest.cxxLanguageStandard);

    // The lists, by name and condition.
    std::map<std::string, std::vector<std::string>> lists;
    lists["OTHER_SWIFT_FLAGS"] = {"-package-name", item(package.identity)};

    if (node.headers.size())
      lists["HEADER_SEARCH_PATHS"].push_back(item(node.headers));

    for (const Setting &setting : target.settings) {
      if (setting.tool == "linker")
        continue;

      for (const std::string &suffix :
           getSuffixes(setting.condition, configurations)) {
        const bool swift = setting.tool == "swift";

        if (setting.kind == "define") {
          const std::string name =
              swift ? "SWIFT_ACTIVE_COMPILATION_CONDITIONS"
              : setting.tool == "cxx" ? "OTHER_CPLUSPLUSFLAGS"
                                      : "GCC_PREPROCESSOR_DEFINITIONS";

          for (const std::string &value : setting.values)
            lists[name + suffix].push_back(
                item(setting.tool == "cxx" ? "-D" + value : value));
        } else if (setting.kind == "headerSearchPath") {
          for (const std::string &value : setting.values)
            lists["HEADER_SEARCH_PATHS" + suffix].push_back(
                item(util::joinPath(dir, value)));
        } else if (setting.kind == "unsafeFlags") {
          const std::string name = swift ? "OTHER_SWIFT_FLAGS"
                                   : setting.tool == "cxx"
                                       ? "OTHER_CPLUSPLUSFLAGS"
                                       : "OTHER_CFLAGS";

          for (const std::string &value : setting.values)
            lists[name + suffix].push_back(item(value));
        } else if (setting.kind == "enableUpcomingFeature" ||
                   setting.kind == "enableExperimentalFeature") {
          for (const std::string &value : setting.values) {
            lists["OTHER_SWIFT_FLAGS" + suffix].push_back(
                setting.kind == "enableUpcomingFeature"
                    ? "-enable-upcoming-feature"
                    : "-enable-experimental-feature");
            lists["OTHER_SWIFT_FLAGS" + suffix].push_back(item(value));
          }
        } else if (setting.kind == "swiftLanguageMode" ||
                   setting.kind == "swiftLanguageVersion") {
          if (!setting.values.empty())
            version = setting.values[0];
        } else if (setting.kind == "strictMemorySafety") {
          lists["OTHER_SWIFT_FLAGS" + suffix].push_back(
              "-strict-memory-safety");
        } else if (setting.kind == "interoperabilityMode") {
          if (!setting.values.empty() && setting.values[0] != "C")
            return fail(package, "target '" + target.name +
                                     "' uses C++ interoperability, which is "
                                     "not supported");
        } else if (setting.kind == "defaultIsolation") {
          lists["OTHER_SWIFT_FLAGS" + suffix].push_back("-default-isolation");
          lists["OTHER_SWIFT_FLAGS" + suffix].push_back(
              setting.values.empty() ? "nonisolated" : item(setting.values[0]));
        } else {
          warnings.push_back("warning: package '" + package.identity +
                             "': the setting '" + setting.kind +
                             "' of target '" + target.name +
                             "' is not applied");
          break;
        }
      }
    }

    set(settings, "SWIFT_VERSION",
        version.find('.') == std::string::npos ? version + ".0" : version);

    for (const auto &list : lists) {
      set(settings, list.first,
          "$(inherited) " + settings::joinList(list.second));
    }

    return true;
  }

  // The bundle of the resources of a target, and the code that finds it.
  bool addResources(const Package &package, const Target &target,
                    const std::vector<std::pair<std::string, bool>> &files,
                    Node &node, std::vector<std::string> &sources) {
    const std::string name = package.manifest.name + "_" + target.name;
    project::Project &project = getProject(package);
    plist::Value settings = plist::makeDict();
    set(settings, "PRODUCT_NAME", settings::escapeValue(name));
    set(settings, "PRODUCT_BUNDLE_IDENTIFIER",
        settings::escapeValue(package.identity + "." + target.name +
                              ".resources"));
    set(settings, "GENERATE_INFOPLIST_FILE", "YES");
    set(settings, "CODE_SIGNING_ALLOWED", "NO");
    node.bundleID = "PACKAGE-BUNDLE-" + target.name;
    node.bundle = name + ".bundle";
    project::Target &bundle =
        addTarget(project, node.bundleID, name,
                  "com.apple.product-type.bundle", settings);

    for (const auto &file : files) {
      const std::string extension = getExtension(file.first);

      if (!file.second && extension == "xcdatamodeld")
        return fail(package, "target '" + target.name +
                                 "' has a versioned data model, which is not "
                                 "supported");

      addFile(project, bundle, project::RESOURCES, file.first, std::string(),
              file.second && util::isDirectory(file.first)    ? "folder"
              : extension == "lproj" ? "folder"
                                     : getFileType(extension));
    }

    project::Target &library = project.targetObjects[node.id];
    addDependency(project, library, project.path, node.bundleID, {});

    if (!node.swift) {
      warnings.push_back("warning: package '" + package.identity +
                         "': no SWIFTPM_MODULE_BUNDLE for the C target '" +
                         target.name + "'");
      return true;
    }

    const std::string accessor = getGenerated(
        package, target.name, "resource_bundle_accessor.swift");
    sources.push_back(accessor);
    return writeGenerated(accessor, getAccessor(name));
  }

  // Looks where SwiftPM's accessor looks: the resources of the program, of
  // the bundle that has the code, and next to the program.
  static std::string getAccessor(const std::string &name) {
    return "import class Foundation.Bundle\n"
           "import class Foundation.ProcessInfo\n"
           "import struct Foundation.URL\n\n"
           "private class BundleFinder {}\n\n"
           "extension Foundation.Bundle {\n"
           "  static nonisolated let module: Bundle = {\n"
           "    let name = \"" + name + ".bundle\"\n"
           "    var candidates: [URL?] = []\n"
           "    #if DEBUG\n"
           "    if let path = ProcessInfo.processInfo\n"
           "        .environment[\"PACKAGE_RESOURCE_BUNDLE_PATH\"] {\n"
           "      candidates.append(URL(fileURLWithPath: path))\n"
           "    }\n"
           "    #endif\n"
           "    candidates += [Bundle.main.resourceURL,\n"
           "                   Bundle(for: BundleFinder.self).resourceURL,\n"
           "                   Bundle.main.bundleURL]\n"
           "    for candidate in candidates {\n"
           "      if let url = candidate?.appendingPathComponent(name),\n"
           "         let bundle = Bundle(url: url) {\n"
           "        return bundle\n"
           "      }\n"
           "    }\n"
           "    fatalError(\"unable to find bundle named \\(name)\")\n"
           "  }()\n"
           "}\n";
  }

  // The dependencies of a node before it, each once. The conditions of a
  // chain are those of its first link that has some.
  void addUses(Node *node, const Condition &condition, std::vector<Use> &uses,
               std::set<const Node *> &seen) {
    if (!seen.insert(node).second)
      return;

    for (const auto &dependency : node->dependencies)
      addUses(dependency.first,
              condition.platforms.empty() && condition.configuration.empty()
                  ? dependency.second
                  : condition,
              uses, seen);

    uses.push_back({node, condition});
  }

  void addSetting(project::Target &target, const std::string &name,
                  const std::vector<std::string> &items,
                  const Condition &condition) {
    for (const std::string &suffix : getSuffixes(condition, configurations))
      target.addedSettings.push_back(std::make_pair(name + suffix, items));
  }

  // What a target needs from the package targets it uses.
  void wire(project::Project &project, project::Target &target,
            const std::vector<Use> &uses, bool link, bool resources) {
    const bool wrapper = target.productType.find(".application") !=
                             std::string::npos ||
                         target.productType.find(".framework") !=
                             std::string::npos ||
                         target.productType.find(".bundle") !=
                             std::string::npos ||
                         target.productType.find("app-extension") !=
                             std::string::npos ||
                         target.productType.find("extensionkit") !=
                             std::string::npos ||
                         target.productType.find("watchkit2-extension") !=
                             std::string::npos;
    bool cxx = false;

    for (const Use &use : uses) {
      const Node &node = *use.node;
      const std::vector<std::string> filters = use.condition.platforms;

      if (!node.id.empty())
        addDependency(project, target, node.projectPath, node.id, filters);

      if (!node.headers.empty())
        addSetting(target, "HEADER_SEARCH_PATHS", {item(node.headers)},
                   use.condition);

      if (!node.moduleMap.empty()) {
        const std::string option = "-fmodule-map-file=" + node.moduleMap;
        addSetting(target, "OTHER_CFLAGS", {item(option)}, use.condition);
        addSetting(target, "OTHER_SWIFT_FLAGS",
                   {"-Xcc", item(option), "-Xcc",
                    item("-I" + node.headers)},
                   use.condition);
      }

      if (!node.xcframework.empty()) {
        addFile(project, target, project::FRAMEWORKS, node.xcframework,
                std::string(), "wrapper.xcframework");

        if (link && wrapper && node.dynamic) {
          const std::string build =
              addFile(project, target, project::COPY_FILES, node.xcframework,
                      std::string(), "wrapper.xcframework");
          project.buildFiles[build].attributes = {"CodeSignOnCopy",
                                                  "RemoveHeadersOnCopy"};
          project.buildPhases[target.id + "-PACKAGE-COPY"].dstSubfolderSpec =
              project::FRAMEWORKS_FOLDER;
        }
      }

      if (resources && wrapper && !node.bundle.empty()) {
        addDependency(project, target, node.projectPath, node.bundleID,
                      filters);
        const std::string key = target.id + "-PACKAGE-RESOURCES";
        project::BuildPhase &phase = project.buildPhases[key];

        if (phase.id.empty()) {
          phase.id = key;
          phase.isa = "PBXCopyFilesBuildPhase";
          phase.type = project::COPY_FILES;
          phase.dstSubfolderSpec = project::RESOURCES_FOLDER;
          phase.runOnlyForDeploymentPostprocessing = false;
          phase.showEnvVarsInLog = true;
          phase.alwaysOutOfDate = false;
          target.buildPhases.push_back(key);
        }

        const std::string reference = key + "-" + node.bundle;
        project::FileReference &ref = project.fileReferences[reference];
        ref.id = reference;
        ref.isa = "PBXFileReference";
        ref.path = node.bundle;
        ref.sourceTree = "BUILT_PRODUCTS_DIR";
        ref.lastKnownFileType = "wrapper.cfbundle";
        project::BuildFile &file = project.buildFiles[reference + "-BUILD"];
        file.id = reference + "-BUILD";
        file.fileRef = reference;
        file.platformFilters = filters;
        phase.files.push_back(file.id);
      }

      if (!link)
        continue;

      cxx = cxx || node.cxx;

      if (!node.id.empty())
        addSetting(target, "OTHER_LDFLAGS",
                   {"-force_load",
                    below("BUILT_PRODUCTS_DIR",
                          "lib" + node.target->name + ".a")},
                   use.condition);

      for (const Setting &setting : node.target->settings) {
        if (setting.tool != "linker")
          continue;

        Condition condition = setting.condition;

        for (const std::string &value : setting.values) {
          if (setting.kind == "linkedLibrary")
            addSetting(target, "OTHER_LDFLAGS", {item("-l" + value)},
                       condition);
          else if (setting.kind == "linkedFramework")
            addSetting(target, "OTHER_LDFLAGS",
                       {"-framework", item(value)}, condition);
          else if (setting.kind == "unsafeFlags")
            addSetting(target, "OTHER_LDFLAGS", {item(value)}, condition);
        }
      }
    }

    if (cxx)
      addSetting(target, "OTHER_LDFLAGS", {"-lc++"}, Condition());
  }

  // A framework for a dynamic product, which the targets of the package are
  // linked into.
  bool makeFramework(const Package &package, const Product &product,
                     std::string &id) {
    auto key = std::make_pair(&package, product.name);
    auto found = frameworks.find(key);

    if (found != frameworks.end()) {
      id = found->second;
      return true;
    }

    std::vector<Use> uses;
    std::set<const Node *> seen;

    for (const std::string &name : product.targets) {
      Node *node = getNode(package, name);

      if (!node)
        return false;

      addUses(node, Condition(), uses, seen);
    }

    project::Project &project = getProject(package);
    plist::Value settings = plist::makeDict();
    set(settings, "PRODUCT_NAME", settings::escapeValue(product.name));
    set(settings, "PRODUCT_BUNDLE_IDENTIFIER",
        settings::escapeValue(package.identity + "." + product.name));
    set(settings, "GENERATE_INFOPLIST_FILE", "YES");
    set(settings, "CODE_SIGN_IDENTITY", "-");
    set(settings, "DYLIB_INSTALL_NAME_BASE", "@rpath");
    set(settings, "TARGET_BUILD_DIR",
        "$(BUILT_PRODUCTS_DIR)/PackageFrameworks");
    id = "PACKAGE-PRODUCT-" + product.name;
    project::Target &target =
        addTarget(project, id, product.name,
                  "com.apple.product-type.framework", settings);
    const std::string source =
        getGenerated(package, product.name, "product.c");

    if (!writeGenerated(source, ""))
      return false;

    addFile(project, target, project::SOURCES, source);
    wire(project, target, uses, /*link=*/true, /*resources=*/false);
    frameworks[key] = id;
    return true;
  }

  // The product dependencies of a target of the container, also those of the
  // static libraries that it depends on, which it has to link.
  bool wireConsumer(size_t index, project::Target &target) {
    std::vector<std::string> ids;
    collectProducts(container.projects[index], target, ids);

    if (ids.empty())
      return true;

    project::Project &project = container.projects[index];
    const bool link = target.productType.find("library.static") ==
                      std::string::npos;
    std::vector<Use> uses;
    std::set<const Node *> seen;
    std::set<const Node *> inFrameworks;
    std::vector<std::pair<const Package *, const Product *>> dynamic;

    for (const std::string &id : ids) {
      auto entry = project.packageProducts.find(id);

      if (entry == project.packageProducts.end())
        continue;

      const Product *product = nullptr;
      const Package *package =
          findProduct(entry->second.productName, "", product);

      if (!package) {
        error = "cannot find the package product '" +
                entry->second.productName + "' of target '" + target.name +
                "'";
        return false;
      }

      if (product->type != "library") {
        error = "package '" + package->identity + "': the product '" +
                product->name + "' is a " + product->type +
                " product, which cannot be linked";
        return false;
      }

      if (product->linkage == "dynamic") {
        if (std::find(dynamic.begin(), dynamic.end(),
                      std::make_pair(package, product)) == dynamic.end())
          dynamic.push_back(std::make_pair(package, product));

        continue;
      }

      for (const std::string &name : product->targets) {
        Node *node = getNode(*package, name);

        if (!node)
          return false;

        addUses(node, Condition(), uses, seen);
      }
    }

    for (const auto &entry : dynamic) {
      std::string id;

      if (!makeFramework(*entry.first, *entry.second, id))
        return false;

      for (const std::string &name : entry.second->targets)
        addUses(getNode(*entry.first, name), Condition(), uses, seen);

      std::set<const Node *> inside;
      std::vector<Use> insideUses;

      for (const std::string &name : entry.second->targets)
        addUses(getNode(*entry.first, name), Condition(), insideUses, inside);

      inFrameworks.insert(inside.begin(), inside.end());
      addDependency(project, target,
                    getProject(*entry.first).path, id, {});
      mapProduct(project, target, entry.second->name);

      if (link) {
        addSetting(target, "FRAMEWORK_SEARCH_PATHS",
                   {below("BUILT_PRODUCTS_DIR", "PackageFrameworks")},
                   Condition());
        addSetting(target, "OTHER_LDFLAGS",
                   {"-framework", item(entry.second->name)}, Condition());
        addSetting(target, "LD_RUNPATH_SEARCH_PATHS",
                   {below("BUILT_PRODUCTS_DIR", "PackageFrameworks")},
                   Condition());
      }
    }

    std::vector<Use> linked, others;

    for (const Use &use : uses)
      (inFrameworks.count(use.node) ? others : linked).push_back(use);

    // Those in a framework are only compiled against.
    wire(project, target, others, /*link=*/false, /*resources=*/true);
    wire(project, target, linked, link, /*resources=*/true);
    removeProducts(project, target);
    return true;
  }

  // The package products of a target and of the static libraries it links.
  void collectProducts(const project::Project &project,
                       const project::Target &target,
                       std::vector<std::string> &ids) const {
    std::set<std::string> seen;
    collectProducts(project, target, ids, seen);
  }

  void collectProducts(const project::Project &project,
                       const project::Target &target,
                       std::vector<std::string> &ids,
                       std::set<std::string> &seen) const {
    if (!seen.insert(target.id).second)
      return;

    ids.insert(ids.end(), target.packageProductDependencies.begin(),
               target.packageProductDependencies.end());

    for (const std::string &phase : target.buildPhases) {
      auto found = project.buildPhases.find(phase);

      if (found == project.buildPhases.end())
        continue;

      for (const std::string &file : found->second.files) {
        auto build = project.buildFiles.find(file);

        if (build != project.buildFiles.end() &&
            !build->second.productRef.empty())
          ids.push_back(build->second.productRef);
      }
    }

    for (const std::string &id : target.dependencies) {
      auto dependency = project.targetDependencies.find(id);

      if (dependency == project.targetDependencies.end())
        continue;

      if (!dependency->second.productRef.empty())
        ids.push_back(dependency->second.productRef);

      auto other = project.targetObjects.find(dependency->second.target);

      if (other != project.targetObjects.end() &&
          other->second.productType.find("library.static") !=
              std::string::npos)
        collectProducts(project, other->second, ids, seen);
    }
  }

  // A build file of the product in an Embed Frameworks phase takes the
  // framework that the package target makes.
  void mapProduct(project::Project &project, const project::Target &target,
                  const std::string &name) {
    for (const std::string &phase : target.buildPhases) {
      auto found = project.buildPhases.find(phase);

      if (found == project.buildPhases.end() ||
          found->second.type != project::COPY_FILES)
        continue;

      for (const std::string &id : found->second.files) {
        auto build = project.buildFiles.find(id);

        if (build == project.buildFiles.end() ||
            build->second.productRef.empty())
          continue;

        auto product =
            project.packageProducts.find(build->second.productRef);

        if (product == project.packageProducts.end() ||
            product->second.productName != name)
          continue;

        const std::string reference = "PACKAGE-FRAMEWORK-" + id;
        project::FileReference &ref = project.fileReferences[reference];
        ref.id = reference;
        ref.isa = "PBXFileReference";
        ref.path = "PackageFrameworks/" + name + ".framework";
        ref.sourceTree = "BUILT_PRODUCTS_DIR";
        ref.lastKnownFileType = "wrapper.framework";
        build->second.fileRef = reference;
        build->second.productRef.clear();
      }
    }
  }

  // What is left of the products is what the plan would warn about.
  void removeProducts(project::Project &project, project::Target &target) {
    target.packageProductDependencies.clear();
    std::vector<std::string> &ids = target.dependencies;
    ids.erase(std::remove_if(ids.begin(), ids.end(),
                             [&project](const std::string &id) {
                               auto entry =
                                   project.targetDependencies.find(id);
                               return entry !=
                                          project.targetDependencies.end() &&
                                      !entry->second.productRef.empty();
                             }),
              ids.end());

    for (const std::string &phase : target.buildPhases) {
      auto found = project.buildPhases.find(phase);

      if (found == project.buildPhases.end())
        continue;

      std::vector<std::string> &files = found->second.files;
      files.erase(std::remove_if(files.begin(), files.end(),
                                 [&project](const std::string &id) {
                                   auto file = project.buildFiles.find(id);
                                   return file != project.buildFiles.end() &&
                                          !file->second.productRef.empty();
                                 }),
                  files.end());
    }
  }
};

} // unnamed namespace

bool translate(project::Container &container,
               const std::vector<Package> &packages,
               const std::string &generatedDir,
               std::vector<std::string> &warnings, std::string &error) {
  return Translator(container, packages, generatedDir, warnings, error).run();
}

} // namespace package

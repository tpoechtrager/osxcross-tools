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


#include "project/project.h"

#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/plist/openstep.h"
#include "project/sync-folders.h"

namespace project {
namespace {

const std::string &getString(const plist::Value &dict, const char *key) {
  static const std::string Empty;
  const plist::Value &value = dict[key];
  return value.isString() ? value.string : Empty;
}

// An array of strings; a single string counts as an array with one element.
std::vector<std::string> getStrings(const plist::Value &dict,
                                    const char *key) {
  const plist::Value &value = dict[key];
  std::vector<std::string> strings;

  if (value.isString()) {
    strings.push_back(value.string);
  } else if (value.isArray()) {
    for (const plist::Value &element : value.values) {
      if (element.isString())
        strings.push_back(element.string);
    }
  }

  return strings;
}

// A dictionary of strings. The members that are not strings are skipped.
std::map<std::string, std::string> getStringMap(const plist::Value &dict,
                                                const char *key) {
  const plist::Value &value = dict[key];
  std::map<std::string, std::string> map;

  if (!value.isDict())
    return map;

  for (size_t i = 0; i < value.keys.size(); ++i) {
    if (value.values[i].isString())
      map[value.keys[i]] = value.values[i].string;
  }

  return map;
}

// A dictionary of arrays of strings; see getStrings.
std::map<std::string, std::vector<std::string>>
getStringsMap(const plist::Value &dict, const char *key) {
  const plist::Value &value = dict[key];
  std::map<std::string, std::vector<std::string>> map;

  if (!value.isDict())
    return map;

  for (size_t i = 0; i < value.keys.size(); ++i) {
    std::vector<std::string> &strings = map[value.keys[i]];
    const plist::Value &element = value.values[i];

    if (element.isString()) {
      strings.push_back(element.string);
    } else if (element.isArray()) {
      for (const plist::Value &entry : element.values) {
        if (entry.isString())
          strings.push_back(entry.string);
      }
    }
  }

  return map;
}

// Numbers are strings in OpenStep property lists and integers in XML.
long long getNumber(const plist::Value &dict, const char *key,
                    long long fallback) {
  const plist::Value &value = dict[key];

  if ((value.isString() || value.type == plist::Value::INTEGER) &&
      !value.string.empty()) {
    char *end = nullptr;
    const long long number = strtoll(value.string.c_str(), &end, 10);

    if (end && !*end)
      return number;
  }

  if (value.type == plist::Value::BOOLEAN)
    return value.boolean;

  return fallback;
}

bool getBool(const plist::Value &dict, const char *key, bool fallback) {
  return getNumber(dict, key, fallback) != 0;
}

std::string joinRelative(const std::string &dir, const std::string &path) {
  if (dir.empty())
    return path;

  if (path.empty())
    return dir;

  if (path[0] == '/')
    return path;

  return util::joinPath(dir, path);
}

PhaseType getPhaseType(const std::string &isa) {
  static const struct {
    const char *isa;
    PhaseType type;
  } Types[] = {
      {"PBXSourcesBuildPhase", SOURCES},
      {"PBXFrameworksBuildPhase", FRAMEWORKS},
      {"PBXHeadersBuildPhase", HEADERS},
      {"PBXResourcesBuildPhase", RESOURCES},
      {"PBXCopyFilesBuildPhase", COPY_FILES},
      {"PBXShellScriptBuildPhase", SHELL_SCRIPT},
      {"PBXRezBuildPhase", REZ},
      {"PBXAppleScriptBuildPhase", APPLE_SCRIPT},
  };

  for (const auto &entry : Types) {
    if (isa == entry.isa)
      return entry.type;
  }

  return UNKNOWN_PHASE_TYPE;
}

bool isFileReferenceType(const std::string &isa) {
  return isa == "PBXFileReference" || isa == "PBXGroup" ||
         isa == "PBXVariantGroup" || isa == "XCVersionGroup" ||
         isa == "PBXReferenceProxy" ||
         isa == "PBXFileSystemSynchronizedRootGroup";
}

void readFileReference(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  FileReference &ref = project.fileReferences[object.id];
  ref.id = object.id;
  ref.isa = object.isa;
  ref.name = getString(fields, "name");
  ref.path = getString(fields, "path");
  ref.sourceTree = getString(fields, "sourceTree");
  ref.lastKnownFileType = getString(fields, "lastKnownFileType");
  ref.explicitFileType = getString(fields, "explicitFileType");
  ref.children = getStrings(fields, "children");
  ref.remoteRef = getString(fields, "remoteRef");
  ref.currentVersion = getString(fields, "currentVersion");
  ref.exceptions = getStrings(fields, "exceptions");
  ref.explicitFileTypes = getStringMap(fields, "explicitFileTypes");
  ref.explicitFolders = getStrings(fields, "explicitFolders");

  // Xcode reads a missing sourceTree as relative to the group.
  if (ref.sourceTree.empty())
    ref.sourceTree = "<group>";
}

// The platform filters of a build file or a target dependency.
std::vector<std::string> getPlatformFilters(const plist::Value &fields) {
  std::vector<std::string> filters = getStrings(fields, "platformFilters");

  // The older single platformFilter keeps to iOS with "ios", but Apple's
  // xcodebuild ignores "macos" there: a file and a dependency count for every
  // platform, while platformFilters = (macos, ) limits them to macOS
  // (measured with filters). Other values than ios and maccatalyst are taken
  // to be ignored as well.
  const std::string single = getString(fields, "platformFilter");

  if (filters.empty() && (single == "ios" || single == "maccatalyst"))
    filters.push_back(single);

  return filters;
}

void readBuildFile(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  BuildFile &file = project.buildFiles[object.id];
  file.id = object.id;
  file.fileRef = getString(fields, "fileRef");
  file.productRef = getString(fields, "productRef");
  file.compilerFlags = getString(fields["settings"], "COMPILER_FLAGS");
  file.attributes = getStrings(fields["settings"], "ATTRIBUTES");
  file.platformFilters = getPlatformFilters(fields);
}

void readSyncExceptionSet(const Object &object, SyncExceptionKind kind,
                          Project &project) {
  const plist::Value &fields = object.fields;
  SyncExceptionSet &set = project.syncExceptionSets[object.id];
  set.id = object.id;
  set.kind = kind;
  set.target = getString(fields, "target");
  set.buildPhase = getString(fields, "buildPhase");
  set.membershipExceptions = getStrings(fields, "membershipExceptions");
  set.publicHeaders = getStrings(fields, "publicHeaders");
  set.privateHeaders = getStrings(fields, "privateHeaders");
  set.additionalCompilerFlagsByRelativePath =
      getStringMap(fields, "additionalCompilerFlagsByRelativePath");
  set.attributesByRelativePath =
      getStringsMap(fields, "attributesByRelativePath");
  set.platformFiltersByRelativePath =
      getStringsMap(fields, "platformFiltersByRelativePath");
}

void readBuildPhase(const Object &object, PhaseType type, Project &project) {
  const plist::Value &fields = object.fields;
  BuildPhase &phase = project.buildPhases[object.id];
  phase.id = object.id;
  phase.isa = object.isa;
  phase.type = type;
  phase.name = getString(fields, "name");
  phase.files = getStrings(fields, "files");
  phase.runOnlyForDeploymentPostprocessing =
      getBool(fields, "runOnlyForDeploymentPostprocessing", false);
  phase.dstPath = getString(fields, "dstPath");
  phase.dstSubfolderSpec =
      static_cast<int>(getNumber(fields, "dstSubfolderSpec", -1));
  phase.shellPath = getString(fields, "shellPath");
  phase.shellScript = getString(fields, "shellScript");
  phase.inputPaths = getStrings(fields, "inputPaths");
  phase.outputPaths = getStrings(fields, "outputPaths");
  phase.inputFileListPaths = getStrings(fields, "inputFileListPaths");
  phase.outputFileListPaths = getStrings(fields, "outputFileListPaths");
  phase.dependencyFile = getString(fields, "dependencyFile");
  phase.showEnvVarsInLog = getBool(fields, "showEnvVarsInLog", true);
  phase.alwaysOutOfDate = getBool(fields, "alwaysOutOfDate", false);
}

void readBuildConfiguration(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  BuildConfiguration &config = project.buildConfigurations[object.id];
  config.id = object.id;
  config.name = getString(fields, "name");
  config.baseConfigurationReference =
      getString(fields, "baseConfigurationReference");
  config.baseConfigurationReferenceAnchor =
      getString(fields, "baseConfigurationReferenceAnchor");
  config.baseConfigurationReferenceRelativePath =
      getString(fields, "baseConfigurationReferenceRelativePath");
  config.buildSettings = fields["buildSettings"];

  if (!config.buildSettings.isDict())
    config.buildSettings = plist::makeDict();
}

void readConfigurationList(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  ConfigurationList &list = project.configurationLists[object.id];
  list.id = object.id;
  list.configurations = getStrings(fields, "buildConfigurations");
  list.defaultConfigurationName = getString(fields,
                                            "defaultConfigurationName");
  list.defaultConfigurationIsVisible =
      getBool(fields, "defaultConfigurationIsVisible", false);
}

void readTargetDependency(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  TargetDependency &dependency = project.targetDependencies[object.id];
  dependency.id = object.id;
  dependency.name = getString(fields, "name");
  dependency.target = getString(fields, "target");
  dependency.targetProxy = getString(fields, "targetProxy");
  dependency.productRef = getString(fields, "productRef");
  dependency.platformFilters = getPlatformFilters(fields);
}

void readItemProxy(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  ItemProxy &proxy = project.itemProxies[object.id];
  proxy.id = object.id;
  proxy.containerPortal = getString(fields, "containerPortal");
  proxy.proxyType = static_cast<int>(getNumber(fields, "proxyType", 0));
  proxy.remoteGlobalIDString = getString(fields, "remoteGlobalIDString");
  proxy.remoteInfo = getString(fields, "remoteInfo");
}

void readPackageReference(const Object &object, bool remote,
                          Project &project) {
  const plist::Value &fields = object.fields;
  PackageReference &reference = project.packageReferences[object.id];
  reference.id = object.id;
  reference.remote = remote;
  reference.location =
      getString(fields, remote ? "repositoryURL" : "relativePath");

  if (remote)
    reference.requirement = getStringMap(fields, "requirement");
}

void readPackageProduct(const Object &object, Project &project) {
  PackageProduct &product = project.packageProducts[object.id];
  product.id = object.id;
  product.productName = getString(object.fields, "productName");
  product.package = getString(object.fields, "package");
}

void readBuildRule(const Object &object, Project &project) {
  const plist::Value &fields = object.fields;
  BuildRule &rule = project.buildRules[object.id];
  rule.id = object.id;
  rule.name = getString(fields, "name");
  rule.compilerSpec = getString(fields, "compilerSpec");
  rule.fileType = getString(fields, "fileType");
  rule.filePatterns = getString(fields, "filePatterns");
  rule.script = getString(fields, "script");
  rule.inputFiles = getStrings(fields, "inputFiles");
  rule.outputFiles = getStrings(fields, "outputFiles");
  rule.outputFilesCompilerFlags = getStrings(fields,
                                             "outputFilesCompilerFlags");
  rule.runOncePerArchitecture = getBool(fields, "runOncePerArchitecture",
                                        true);
}

void readTarget(const Object &object, TargetKind kind, Project &project) {
  const plist::Value &fields = object.fields;
  Target &target = project.targetObjects[object.id];
  target.id = object.id;
  target.isa = object.isa;
  target.kind = kind;
  target.name = getString(fields, "name");
  target.productName = getString(fields, "productName");
  target.productType = getString(fields, "productType");
  target.productReference = getString(fields, "productReference");
  target.buildConfigurationList = getString(fields,
                                            "buildConfigurationList");
  target.buildPhases = getStrings(fields, "buildPhases");
  target.dependencies = getStrings(fields, "dependencies");
  target.buildRules = getStrings(fields, "buildRules");
  target.packageProductDependencies =
      getStrings(fields, "packageProductDependencies");
  target.fileSystemSynchronizedGroups =
      getStrings(fields, "fileSystemSynchronizedGroups");
  target.buildToolPath = getString(fields, "buildToolPath");
  target.buildArgumentsString = getString(fields, "buildArgumentsString");
  target.buildWorkingDirectory = getString(fields, "buildWorkingDirectory");
  target.passBuildSettingsInEnvironment =
      getBool(fields, "passBuildSettingsInEnvironment", false);
}

void readRoot(const plist::Value &fields, Project &project) {
  project.buildConfigurationList = getString(fields,
                                             "buildConfigurationList");
  project.compatibilityVersion = getString(fields, "compatibilityVersion");
  project.developmentRegion = getString(fields, "developmentRegion");
  project.knownRegions = getStrings(fields, "knownRegions");
  project.mainGroup = getString(fields, "mainGroup");
  project.productRefGroup = getString(fields, "productRefGroup");
  project.projectDirPath = getString(fields, "projectDirPath");
  project.projectRoot = getString(fields, "projectRoot");
  project.targets = getStrings(fields, "targets");
  project.packageReferenceIDs = getStrings(fields, "packageReferences");
  project.attributes = fields["attributes"];

  for (const plist::Value &entry : fields["projectReferences"].values) {
    ProjectReference reference;
    reference.productGroup = getString(entry, "ProductGroup");
    reference.projectRef = getString(entry, "ProjectRef");
    project.projectReferences.push_back(reference);
  }
}

// Sorts an object into the map of its type; false for an unknown type.
bool readObject(const Object &object, Project &project) {
  const std::string &isa = object.isa;
  const PhaseType phaseType = getPhaseType(isa);

  if (isFileReferenceType(isa))
    readFileReference(object, project);
  else if (isa == "PBXBuildFile")
    readBuildFile(object, project);
  else if (isa == "PBXFileSystemSynchronizedBuildFileExceptionSet")
    readSyncExceptionSet(object, SYNC_TARGET_EXCEPTIONS, project);
  else if (isa ==
           "PBXFileSystemSynchronizedGroupBuildPhaseMembershipExceptionSet")
    readSyncExceptionSet(object, SYNC_PHASE_EXCEPTIONS, project);
  else if (phaseType != UNKNOWN_PHASE_TYPE)
    readBuildPhase(object, phaseType, project);
  else if (isa == "XCBuildConfiguration")
    readBuildConfiguration(object, project);
  else if (isa == "XCConfigurationList")
    readConfigurationList(object, project);
  else if (isa == "PBXTargetDependency")
    readTargetDependency(object, project);
  else if (isa == "PBXContainerItemProxy")
    readItemProxy(object, project);
  else if (isa == "PBXBuildRule")
    readBuildRule(object, project);
  else if (isa == "XCRemoteSwiftPackageReference")
    readPackageReference(object, /*remote=*/true, project);
  else if (isa == "XCLocalSwiftPackageReference")
    readPackageReference(object, /*remote=*/false, project);
  else if (isa == "XCSwiftPackageProductDependency")
    readPackageProduct(object, project);
  else if (isa == "PBXNativeTarget")
    readTarget(object, NATIVE, project);
  else if (isa == "PBXAggregateTarget")
    readTarget(object, AGGREGATE, project);
  else if (isa == "PBXLegacyTarget")
    readTarget(object, LEGACY, project);
  else if (isa != "PBXProject")
    return false;

  return true;
}

// Sets the parent of the children of every group. A child that does not
// exist is reported.
void linkGroups(Project &project) {
  for (auto &entry : project.fileReferences) {
    const FileReference &group = entry.second;

    for (const std::string &child : group.children) {
      auto it = project.fileReferences.find(child);

      if (it == project.fileReferences.end()) {
        project.warnings.push_back("group " + group.id +
                                   " lists the missing object " + child);
        continue;
      }

      if (it->second.parent.empty())
        it->second.parent = group.id;
    }
  }
}

// Reports references from targets and phases to objects that do not exist.
void checkReferences(Project &project) {
  std::vector<std::string> &warnings = project.warnings;

  auto check = [&](const std::string &from, const std::string &to,
                   bool exists) {
    if (!to.empty() && !exists)
      warnings.push_back(from + " refers to the missing object " + to);
  };

  for (const std::string &id : project.targets)
    check("the project", id, project.targetObjects.count(id) != 0);

  for (const auto &entry : project.targetObjects) {
    const Target &target = entry.second;
    const std::string from = "target " + target.name;

    for (const std::string &id : target.buildPhases)
      check(from, id, project.buildPhases.count(id) != 0);

    for (const std::string &id : target.dependencies)
      check(from, id, project.targetDependencies.count(id) != 0);

    check(from, target.buildConfigurationList,
          project.configurationLists.count(target.buildConfigurationList) !=
              0);
  }

  for (const auto &entry : project.buildPhases) {
    for (const std::string &id : entry.second.files)
      check("build phase " + entry.first, id,
            project.buildFiles.count(id) != 0);
  }

  for (const auto &entry : project.buildFiles) {
    check("build file " + entry.first, entry.second.fileRef,
          project.fileReferences.count(entry.second.fileRef) != 0);
  }

  for (const auto &entry : project.configurationLists) {
    for (const std::string &id : entry.second.configurations)
      check("configuration list " + entry.first, id,
            project.buildConfigurations.count(id) != 0);
  }
}

bool isPropertyListXMLOrBinary(const std::string &text) {
  size_t start = 0;

  if (text.compare(0, 6, "bplist") == 0)
    return true;

  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
    start = 3;

  while (start < text.size() &&
         (text[start] == ' ' || text[start] == '\t' || text[start] == '\n' ||
          text[start] == '\r'))
    ++start;

  return text.compare(start, 5, "<?xml") == 0 ||
         text.compare(start, 9, "<!DOCTYPE") == 0 ||
         text.compare(start, 6, "<plist") == 0;
}

} // unnamed namespace

bool FileReference::isGroup() const {
  return isa == "PBXGroup" || isa == "PBXVariantGroup" ||
         isa == "XCVersionGroup" || isa == "PBXFileSystemSynchronizedRootGroup";
}

const std::string &FileReference::fileType() const {
  return explicitFileType.empty() ? lastKnownFileType : explicitFileType;
}

std::string FileReference::displayName() const {
  if (!name.empty())
    return name;

  return util::getBaseName(path);
}

std::string Project::sourceRoot() const {
  const std::string root = joinRelative(sourceDir, projectDirPath);
  return platform::isAbsolutePath(root) ? platform::getAbsolutePath(root)
                                        : root;
}

std::vector<const Target *> Project::getTargets() const {
  std::vector<const Target *> list;

  for (const std::string &id : targets) {
    auto it = targetObjects.find(id);

    if (it != targetObjects.end())
      list.push_back(&it->second);
  }

  return list;
}

const Target *Project::findTarget(const std::string &targetName) const {
  for (const Target *target : getTargets()) {
    if (target->name == targetName)
      return target;
  }

  return nullptr;
}

std::vector<const BuildConfiguration *>
Project::getConfigurations(const std::string &listID) const {
  std::vector<const BuildConfiguration *> list;
  auto it = configurationLists.find(listID);

  if (it == configurationLists.end())
    return list;

  for (const std::string &id : it->second.configurations) {
    auto config = buildConfigurations.find(id);

    if (config != buildConfigurations.end())
      list.push_back(&config->second);
  }

  return list;
}

const BuildConfiguration *
Project::findConfiguration(const std::string &listID,
                           const std::string &configName) const {
  for (const BuildConfiguration *config : getConfigurations(listID)) {
    if (config->name == configName)
      return config;
  }

  return nullptr;
}

std::vector<std::string> Project::getConfigurationNames() const {
  std::vector<std::string> names;

  for (const BuildConfiguration *config :
       getConfigurations(buildConfigurationList))
    names.push_back(config->name);

  return names;
}

bool locate(const Project &project, const std::string &id,
            Location &location) {
  auto it = project.fileReferences.find(id);

  if (it == project.fileReferences.end())
    return false;

  const FileReference *ref = &it->second;
  std::string path = ref->path;
  std::set<std::string> seen;

  while (ref->sourceTree == "<group>") {
    if (!seen.insert(ref->id).second)
      return false;

    if (ref->parent.empty()) {
      location.base = "SOURCE_ROOT";
      location.path = path;
      return true;
    }

    ref = &project.fileReferences.find(ref->parent)->second;
    path = joinRelative(ref->path, path);
  }

  location.base = ref->sourceTree == "<absolute>" ? "" : ref->sourceTree;
  location.path = path;

  // An absolute reference without a path names nothing. As a path it would
  // be the current directory.
  return !location.base.empty() || !location.path.empty();
}

bool parseProject(const std::string &text, const std::string &xcodeprojPath,
                  Project &project, std::string &error) {
  project = Project();
  plist::Value root;

  if (isPropertyListXMLOrBinary(text)) {
    if (!plist::parse(text, root)) {
      error = "not a valid property list";
      return false;
    }
  } else if (!plist::parseOpenStep(text, root, error)) {
    return false;
  }

  if (!root.isDict()) {
    error = "the property list is not a dictionary";
    return false;
  }

  std::string path = xcodeprojPath;

  while (path.size() > 1 && path[path.size() - 1] == '/')
    path.erase(path.size() - 1);

  project.path = path;
  project.name = util::getBaseName(path);

  const std::string suffix = ".xcodeproj";

  if (project.name.size() > suffix.size() &&
      project.name.compare(project.name.size() - suffix.size(), suffix.size(),
                           suffix) == 0)
    project.name.erase(project.name.size() - suffix.size());

  project.sourceDir = util::getDirName(path);
  project.archiveVersion = getString(root, "archiveVersion");
  project.objectVersion = getString(root, "objectVersion");
  project.id = getString(root, "rootObject");

  const plist::Value &objects = root["objects"];

  if (!objects.isDict()) {
    error = "the project has no objects";
    return false;
  }

  for (size_t i = 0; i < objects.size(); ++i) {
    Object object;
    object.id = objects.keys[i];
    object.fields = objects.values[i];
    object.isa = getString(object.fields, "isa");

    if (!object.fields.isDict()) {
      project.warnings.push_back("object " + object.id +
                                 " is not a dictionary");
      continue;
    }

    if (!readObject(object, project))
      project.warnings.push_back("object " + object.id +
                                 " has the unknown type '" + object.isa + "'");

    project.objects[object.id] = std::move(object);
  }

  auto rootObject = project.objects.find(project.id);

  if (rootObject == project.objects.end() ||
      rootObject->second.isa != "PBXProject") {
    error = "the root object is not a PBXProject";
    return false;
  }

  readRoot(rootObject->second.fields, project);
  linkGroups(project);
  checkReferences(project);
  return true;
}

bool readProject(const std::string &xcodeprojPath, Project &project,
                 std::string &error) {
  const std::string file = util::joinPath(xcodeprojPath, "project.pbxproj");
  util::Bytes data;

  if (!util::readFile(file, data)) {
    error = "cannot read " + file;
    return false;
  }

  if (!parseProject(util::toString(data), xcodeprojPath, project, error)) {
    error = file + ": " + error;
    return false;
  }

  resolveSyncFolders(project);
  return true;
}

} // namespace project

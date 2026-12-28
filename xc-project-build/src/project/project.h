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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROJECT_PROJECT_H
#define OSXCROSS_XC_PROJECT_BUILD_PROJECT_PROJECT_H

// The object model of an Xcode project (Foo.xcodeproj/project.pbxproj).
//
// project.pbxproj is a property list, normally in the OpenStep format:
// a dictionary whose "objects" map 24-digit IDs to dictionaries with an
// "isa" (the type) and the fields of that type, and whose "rootObject" is
// the ID of the PBXProject. Objects refer to each other by ID.
//
// The model has one struct per kind of object, with the fields that
// xc-project-build uses. Every object is also kept as it was read (Object), so
// that fields without a member are not lost. Objects of an unknown type
// are kept and reported in Project::warnings.

#include <map>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace project {

// Any object of the file as it was read.
struct Object {
  std::string id;
  std::string isa;
  plist::Value fields; // the dictionary, with "isa"
};

// Files and groups: PBXFileReference, PBXGroup, PBXVariantGroup (localized
// files), XCVersionGroup (versioned Core Data models), PBXReferenceProxy
// (a product of another project) and PBXFileSystemSynchronizedRootGroup
// (a folder whose files belong to targets without being listed).
struct FileReference {
  std::string id;
  std::string isa;
  std::string name;
  std::string path;
  std::string sourceTree;         // "<group>", "SOURCE_ROOT", "<absolute>",
                                  // "BUILT_PRODUCTS_DIR", "SDKROOT", ...
  std::string lastKnownFileType;  // "sourcecode.c.c"
  std::string explicitFileType;   // for products: "wrapper.application"
  std::vector<std::string> children; // groups
  std::string parent;             // the group that lists it; empty for the
                                  // main group and unlisted files
  std::string remoteRef;          // PBXReferenceProxy: a
                                  // PBXContainerItemProxy
  std::string currentVersion;     // XCVersionGroup
  // PBXFileSystemSynchronizedRootGroup
  std::vector<std::string> exceptions; // SyncExceptionSet IDs
  // Relative path in the folder -> file type, from explicitFileTypes.
  std::map<std::string, std::string> explicitFileTypes;
  // Relative paths of folders that count as one file (explicitFolders).
  std::vector<std::string> explicitFolders;

  bool isGroup() const;
  // The file type: explicitFileType, else lastKnownFileType.
  const std::string &fileType() const;
  // The name that Xcode shows: name, else the last part of path.
  std::string displayName() const;
};

// PBXBuildFile: a file or package product in a build phase.
struct BuildFile {
  std::string id;
  std::string fileRef;
  std::string productRef;          // XCSwiftPackageProductDependency
  std::string compilerFlags;       // settings = { COMPILER_FLAGS = ...; }
  std::vector<std::string> attributes; // settings = { ATTRIBUTES = (...); }
  std::vector<std::string> platformFilters; // "ios", "maccatalyst", ...
};

enum SyncExceptionKind {
  // PBXFileSystemSynchronizedBuildFileExceptionSet: applies to one target.
  SYNC_TARGET_EXCEPTIONS,
  // PBXFileSystemSynchronizedGroupBuildPhaseMembershipExceptionSet: moves
  // files to one build phase.
  SYNC_PHASE_EXCEPTIONS
};

// An exception set of a synchronized folder. All paths are relative to the
// folder.
struct SyncExceptionSet {
  std::string id;
  SyncExceptionKind kind;
  std::string target;     // SYNC_TARGET_EXCEPTIONS: the PBXNativeTarget
  std::string buildPhase; // SYNC_PHASE_EXCEPTIONS: the build phase
  std::vector<std::string> membershipExceptions;
  std::vector<std::string> publicHeaders;
  std::vector<std::string> privateHeaders;
  // Like COMPILER_FLAGS, ATTRIBUTES and platformFilters of a BuildFile.
  std::map<std::string, std::string> additionalCompilerFlagsByRelativePath;
  std::map<std::string, std::vector<std::string>> attributesByRelativePath;
  std::map<std::string, std::vector<std::string>>
      platformFiltersByRelativePath;
};

enum PhaseType {
  SOURCES,
  FRAMEWORKS,
  HEADERS,
  RESOURCES,
  COPY_FILES,
  SHELL_SCRIPT,
  REZ,
  APPLE_SCRIPT,
  UNKNOWN_PHASE_TYPE
};

// The destinations of a Copy Files phase (dstSubfolderSpec).
enum CopyDestination {
  ABSOLUTE_PATH = 0,
  WRAPPER = 1,
  EXECUTABLES = 6,
  RESOURCES_FOLDER = 7,
  FRAMEWORKS_FOLDER = 10,
  SHARED_FRAMEWORKS = 11,
  SHARED_SUPPORT = 12,
  PLUGINS = 13,
  JAVA_RESOURCES = 15,
  PRODUCTS_DIRECTORY = 16
};

struct BuildPhase {
  std::string id;
  std::string isa;
  PhaseType type;
  std::string name;
  std::vector<std::string> files; // PBXBuildFile IDs
  // Run only when installing (Xcode's "For install builds only").
  bool runOnlyForDeploymentPostprocessing;
  // Copy Files
  std::string dstPath;
  int dstSubfolderSpec;
  // Run Script
  std::string shellPath;
  std::string shellScript;
  std::vector<std::string> inputPaths;
  std::vector<std::string> outputPaths;
  std::vector<std::string> inputFileListPaths;
  std::vector<std::string> outputFileListPaths;
  std::string dependencyFile;
  bool showEnvVarsInLog;
  bool alwaysOutOfDate;
};

// XCBuildConfiguration: the build settings of one configuration of the
// project or of a target.
struct BuildConfiguration {
  std::string id;
  std::string name;
  std::string baseConfigurationReference; // an .xcconfig file reference
  // Xcode 16: the .xcconfig as a path in a synchronized folder.
  std::string baseConfigurationReferenceAnchor;
  std::string baseConfigurationReferenceRelativePath;
  // The settings in file order. A value is a string or an array of
  // strings; a key may carry conditions ("OTHER_LDFLAGS[arch=x86_64]").
  plist::Value buildSettings;
};

struct ConfigurationList {
  std::string id;
  std::vector<std::string> configurations; // XCBuildConfiguration IDs
  std::string defaultConfigurationName;
  bool defaultConfigurationIsVisible;
};

// PBXTargetDependency: the target to build before the one that lists it,
// in this project (target) or through a proxy (targetProxy).
struct TargetDependency {
  std::string id;
  std::string name;
  std::string target;
  std::string targetProxy;
  std::string productRef;
  std::vector<std::string> platformFilters;
  // The path of the project of a Swift package that has the target; empty
  // for a dependency within the project.
  std::string packageProject;
};

// XCRemoteSwiftPackageReference or XCLocalSwiftPackageReference.
struct PackageReference {
  std::string id;
  bool remote;
  std::string location; // repositoryURL, or relativePath to the project
  // The requirement of a remote package: kind, minimumVersion,
  // maximumVersion, version, branch, revision.
  std::map<std::string, std::string> requirement;
};

// XCSwiftPackageProductDependency.
struct PackageProduct {
  std::string id;
  std::string productName;
  std::string package; // the PackageReference, empty for a local folder
};

// PBXContainerItemProxy: an object in this or another project.
struct ItemProxy {
  std::string id;
  std::string containerPortal; // the PBXProject, or the file reference of
                               // another .xcodeproj
  int proxyType;               // 1: a target, 2: the product of a target
  std::string remoteGlobalIDString;
  std::string remoteInfo;      // the name of the target
};

// PBXBuildRule: how a target processes files of a type or pattern.
struct BuildRule {
  std::string id;
  std::string name;
  std::string compilerSpec; // "com.apple.compilers.proxy.script" for a
                            // script
  std::string fileType;     // "pattern.proxy" for filePatterns
  std::string filePatterns;
  std::string script;
  std::vector<std::string> inputFiles;
  std::vector<std::string> outputFiles;
  std::vector<std::string> outputFilesCompilerFlags;
  bool runOncePerArchitecture;
};

enum TargetKind { NATIVE, AGGREGATE, LEGACY, UNKNOWN_TARGET_KIND };

struct Target {
  std::string id;
  std::string isa;
  TargetKind kind;
  std::string name;
  std::string productName;
  std::string productType;      // "com.apple.product-type.tool"
  std::string productReference; // the PBXFileReference of the product
  std::string buildConfigurationList;
  std::vector<std::string> buildPhases;
  std::vector<std::string> dependencies; // PBXTargetDependency IDs
  std::vector<std::string> buildRules;
  std::vector<std::string> packageProductDependencies;
  std::vector<std::string> fileSystemSynchronizedGroups;
  // PBXLegacyTarget: an external build tool such as make.
  std::string buildToolPath;
  std::string buildArgumentsString;
  std::string buildWorkingDirectory;
  bool passBuildSettingsInEnvironment;
  // List settings that are added at the end of those of the project, as
  // "NAME" or "NAME[condition=value]" and the items: what a consumer of Swift
  // packages needs.
  std::vector<std::pair<std::string, std::vector<std::string>>> addedSettings;
};

// An entry of projectReferences: another .xcodeproj whose products this
// project uses.
struct ProjectReference {
  std::string productGroup; // the PBXGroup of its PBXReferenceProxy files
  std::string projectRef;   // the PBXFileReference of the .xcodeproj
};

struct Project {
  std::string path;      // the .xcodeproj directory, as given
  std::string name;      // its name without ".xcodeproj"
  std::string sourceDir; // the directory that holds the .xcodeproj

  std::string archiveVersion;
  std::string objectVersion;
  std::string id; // the PBXProject (rootObject)
  std::string buildConfigurationList;
  std::string compatibilityVersion;
  std::string developmentRegion;
  std::vector<std::string> knownRegions;
  std::string mainGroup;
  std::string productRefGroup;
  std::string projectDirPath;
  std::string projectRoot;
  std::vector<std::string> targets; // in the order of the project
  std::vector<ProjectReference> projectReferences;
  std::vector<std::string> packageReferenceIDs; // of the PBXProject
  plist::Value attributes;

  std::map<std::string, Object> objects;
  std::map<std::string, PackageReference> packageReferences;
  std::map<std::string, PackageProduct> packageProducts;
  std::map<std::string, FileReference> fileReferences;
  std::map<std::string, BuildFile> buildFiles;
  std::map<std::string, SyncExceptionSet> syncExceptionSets;
  std::map<std::string, BuildPhase> buildPhases;
  std::map<std::string, BuildConfiguration> buildConfigurations;
  std::map<std::string, ConfigurationList> configurationLists;
  std::map<std::string, TargetDependency> targetDependencies;
  std::map<std::string, ItemProxy> itemProxies;
  std::map<std::string, BuildRule> buildRules;
  std::map<std::string, Target> targetObjects;

  // What the reader skipped or did not understand, such as an object of an
  // unknown type or a reference to an object that does not exist.
  std::vector<std::string> warnings;

  // The SOURCE_ROOT (SRCROOT) of the project: sourceDir with
  // projectDirPath.
  std::string sourceRoot() const;

  // The targets in the order of the project.
  std::vector<const Target *> getTargets() const;
  // The target with this name, or nullptr.
  const Target *findTarget(const std::string &name) const;
  // The configurations of a configuration list in their order.
  std::vector<const BuildConfiguration *>
  getConfigurations(const std::string &listID) const;
  // The configuration of that name in a configuration list, or nullptr.
  const BuildConfiguration *findConfiguration(const std::string &listID,
                                              const std::string &name) const;
  // The names of the project's configurations in their order.
  std::vector<std::string> getConfigurationNames() const;
};

// Where a file reference points: a path relative to the directory that a
// build setting names (base "SOURCE_ROOT", "BUILT_PRODUCTS_DIR", "SDKROOT",
// "DEVELOPER_DIR" or any other setting), or an absolute path (empty base).
// A path without a base is relative to the source root.
struct Location {
  std::string base;
  std::string path;
};

// Follows the groups up to the first one that is not relative to its
// group. False if the reference does not exist, the groups form a loop or an
// absolute reference has no path.
bool locate(const Project &project, const std::string &id,
            Location &location);

// Reads Foo.xcodeproj/project.pbxproj in the OpenStep format or as an XML or
// binary property list. False with a message on error; references to
// missing objects and unknown types are warnings, not errors.
bool readProject(const std::string &xcodeprojPath, Project &project,
                 std::string &error);

// The same for the text of a project.pbxproj; xcodeprojPath gives the
// path, name and sourceDir of the project.
bool parseProject(const std::string &text, const std::string &xcodeprojPath,
                  Project &project, std::string &error);

} // namespace project

#endif // OSXCROSS_XC_PROJECT_BUILD_PROJECT_PROJECT_H

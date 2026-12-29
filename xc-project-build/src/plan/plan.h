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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_PLAN_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_PLAN_H

// The steps that build a target, in the form of Apple's build log:
//
//   CompileC <object> <source> normal <arch> c com.apple.compilers.llvm.
//       clang.1_0.compiler (in target 'tool' from project 'tool')
//       cd <SRCROOT>
//       <command>
//
// The compilers and tools are those of OSXCross, called through xcrun.
// The plan covers header maps, the Headers, Sources, Frameworks,
// Resources, Copy Files and Run Script phases, Info.plist, the symbolic
// links of frameworks, universal binaries, dSYM files, entitlements and
// signing. Commands that start with "builtin-", and the MkDir, SymLink and
// Touch steps, are done by xc-project-build itself (src/exec/).

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "graph/header-maps.h"
#include "plan/script-tools.h"
#include "project/project.h"
#include "settings/table.h"

namespace signing {
class Provider;
}

namespace plan {
class ExternalTools;


// What a program that xc-project-build does not know writes
// (plan/external-tools.h): it writes into a private directory, and checked
// products are copied from there.
struct ExternalProduct {
  enum Type {
    NIB,         // a file, or a directory with NIB files
    STORYBOARDC, // a directory
    PLIST,       // a property list with a dictionary
    TREE         // a directory, whose files are all published; may be empty
  };

  std::string staged; // where the program writes it
  std::string path;   // where it goes; empty if it stays
  Type type;
};

struct ExternalRun {
  // The private directory, which is emptied before each run; empty for steps
  // of other programs.
  std::string scratch;
  std::vector<ExternalProduct> products;
  // Localized string files, such as "de.lproj/Main.strings". The program
  // writes them below stagedRoot, and they are copied below publishRoot.
  std::vector<std::string> strings;
  std::string stagedRoot;
  std::string publishRoot;
  // The list of the files that the last run published.
  std::string manifest;
  // PATH without relative entries and directories of the project.
  std::string searchPath;
  // Gets the lines of the output that name what the program left out, which
  // a later build that does not run the step shows again; empty for none.
  std::string leftOut;
};

struct Step {
  std::string kind;  // "CompileC", "Ld", ...
  std::string title; // the rest of the first line
  std::string dir;   // where the command runs
  // The command; empty for a step that this program does itself, such as
  // writing a header map, into its first output.
  std::vector<std::string> command;
  // NAME=value entries for the environment of the command, in addition to
  // the build settings that a script gets.
  std::vector<std::string> environment;
  // The version of the program of a step, if the command does not show it
  // and it can change in place, such as that of swiftc. A change makes the
  // step run again.
  std::string toolIdentity;
  // What WriteAuxiliaryFile writes, and the entitlements that
  // ProcessProductPackaging writes.
  std::string content;
  // A step of the build as a whole, not of a target: the log shows no
  // "(in target ...)" for it and runs it in the directory of the project.
  bool global = false;

  // The files that the step reads and writes, absolute paths. They order
  // the steps, and decide whether a step runs again in a later build. An
  // output can be a directory that the step creates.
  std::vector<std::string> inputs;
  std::vector<std::string> outputs;
  // Directories whose files are inputs, as they are when the step runs: a
  // script before it can add or create them.
  std::vector<std::string> inputTrees;
  // The file in which the compiler lists the headers that the source
  // includes (-MF); they are inputs, too.
  std::string dependencyFile;
  // The command fails if it does not write all of its outputs and its
  // dependency file. They are removed before a run after one that failed or
  // was interrupted, or had another command.
  bool checksOutputs = false;
  ExternalRun external;
  // Files that the command reads in its next run to do only what changed,
  // such as the record of the Swift driver. It does not look at its outputs,
  // so that these files are removed in the same cases.
  std::vector<std::string> incrementalState;
  // The outputs of a copy are files, so that a directory in the place of one
  // is never removed.
  bool copiesFiles = false;
  // A step for the product as a whole, such as signing it: it runs after
  // the earlier steps of its target and before the later ones.
  bool barrier = false;
  // The command sees the build settings in its environment, as a script
  // does.
  bool settingsInEnvironment = false;
  // The step runs again whenever an earlier step of its target ran.
  bool afterChanges = false;
  // Paths that the dependency file may name but that are no inputs of the
  // step: an overlay maps them to its inputs, or a link reads the product that
  // an earlier one made.
  std::vector<std::string> mappedDependencies;
  // The step runs in every build, as in Xcode: a script without outputs,
  // or the copy of a framework. A script without outputs does not make the
  // product be signed again (measured with script-noout).
  bool always = false;
  // The step makes the module or the Objective-C header of Swift sources.
  bool usesSwift = false;
  // The architecture of a Swift compile, for the checks of the settings and
  // the compiler before the build.
  std::string swiftArch;
  // The link or the archive of the step takes Swift objects, of this build
  // or of a library.
  bool usesSwiftRuntime = false;
  // The architecture of a static library or relocatable object with Swift
  // objects that the step makes: what links it needs the Swift runtime.
  std::string swiftLibraryArch;
  // A line that the log shows before the step, such as Xcode's warning
  // about a script without outputs.
  std::string warning;
  // Why the build cannot start, such as a file list of a script that does not
  // exist. Empty if it can.
  std::string error;
};

// The architectures to build: ARCHS, without those that VALID_ARCHS does
// not list.
std::vector<std::string> getArchs(const settings::Table &table);

// The settings for one architecture: CURRENT_ARCH, arch and the
// condition arch=.
settings::Table getArchSettings(const settings::Table &table,
                                const std::string &arch);

// The value of a setting that is YES without one.
bool isYesByDefault(const settings::Table &table, const std::string &name);

// The directories of a search path setting. An entry that ends with
// "/**" stands for its directory and all directories below it; as in
// Apple's log of searchpaths, these are relative to the project directory,
// the working directory of the steps, if they are below it.
std::vector<std::string> getSearchPaths(const settings::Table &table,
                                        const std::string &setting);

// What a target needs to know of the other targets of the build.
struct BuildContext {
  // A target of the build graph has DEFINES_MODULE.
  bool moduleInBuild = false;
  // How many programs run at the same time, for a compiler with jobs of its
  // own.
  int jobs = 1;
  // Where the products of the targets are that this one depends on, also
  // through others, if that is not its own BUILT_PRODUCTS_DIR: swiftc looks
  // for the modules that it imports there.
  std::vector<std::string> moduleDirs;
  // The products of other projects, by the id of the file reference (a
  // PBXReferenceProxy).
  struct ForeignProduct {
    std::string path;
    std::string executablePath; // empty if it has none
  };
  std::map<std::string, ForeignProduct> foreignProducts;
  // The files that the products of those targets can be linked by, and the
  // architectures for which they have Swift objects for what links them.
  typedef std::map<std::string, std::set<std::string>> Products;
  Products products;
  // Where the provisioning profiles come from; without one, none are used.
  signing::Provider *signing = nullptr;
  // Whether the compiler and linker of the project may be asked what they
  // take; not for -dry-run and clean.
  bool queryTools = true;
  // The programs for the files that this one does not compile itself;
  // without it, none are used.
  ExternalTools *external = nullptr;
  // The tools that scripts get, for their fixed paths.
  ScriptTools scriptTools;
  // Who signed a product with a profile.
  struct Provisioned {
    std::string team;        // may be empty
    std::string fingerprint; // of the certificate; empty if not looked up
  };
  // The products of those targets that are signed with a profile, which a
  // copy does not sign again.
  std::map<std::string, Provisioned> provisioned;
};

// The steps of a target. products describes all targets of the project
// for the header maps. warnings (if given) gets the warnings of Xcode
// about the target, which its log shows before the result of the build,
// such as that of a framework with DEFINES_MODULE without its umbrella
// header.
std::vector<Step>
planTarget(const project::Project &project, const project::Target &target,
           const settings::Table &table,
           const std::map<std::string, graph::TargetProduct> &products,
           std::vector<std::string> *warnings = nullptr,
           const BuildContext &context = BuildContext());

// The headers and the module map that a target copies into its product,
// as pairs of the path in the product and the file it comes from. The
// paths are those of Xcode's overlay of the product headers:
// <WRAPPER_NAME>/Headers, PrivateHeaders or Modules, also for a framework
// with versions; for a library, the last folder of its header folder in
// the products.
std::vector<std::pair<std::string, std::string>>
getProductHeaders(const project::Project &project,
                  const project::Target &target,
                  const settings::Table &table);

// The text of a step as the build log shows it, with an empty line at the
// end.
std::string formatStep(const Step &step, const std::string &targetName,
                       const std::string &projectName);

// A path in the title of a step: Apple's log escapes whitespace, quotes and
// backslashes with a backslash, but not other characters that are special
// to a shell ("names\ (Mac).build").
std::string getTitlePath(const std::string &path);

// An argument as the build log shows it: a backslash before characters
// that a shell would interpret, such as spaces and '='. Not the quoting of
// the invocation line (quoteInvocationArgument in
// program/xc-project-build.cpp), which uses double quotes.
std::string quotePlanArgument(const std::string &arg);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_PLAN_H

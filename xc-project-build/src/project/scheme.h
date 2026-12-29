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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROJECT_SCHEME_H
#define OSXCROSS_XC_PROJECT_BUILD_PROJECT_SCHEME_H

// Schemes (.xcscheme): which targets an action builds and with which
// configuration. Shared schemes are in
// Foo.xcodeproj/xcshareddata/xcschemes/ (or the same in a .xcworkspace),
// the schemes of a user in xcuserdata/<user>.xcuserdatad/xcschemes/.
//
//   <Scheme LastUpgradeVersion = "2600" version = "1.7">
//      <BuildAction parallelizeBuildables = "YES"
//                   buildImplicitDependencies = "YES">
//         <PreActions>...</PreActions>
//         <BuildActionEntries>
//            <BuildActionEntry buildForRunning = "YES" ...>
//               <BuildableReference BlueprintIdentifier = "..."
//                  BlueprintName = "tool"
//                  ReferencedContainer = "container:Foo.xcodeproj">
//               </BuildableReference>
//            </BuildActionEntry>
//         </BuildActionEntries>
//      </BuildAction>
//      <TestAction buildConfiguration = "Debug">...</TestAction>
//      <LaunchAction buildConfiguration = "Debug">...</LaunchAction>
//      <ProfileAction buildConfiguration = "Release"> ...
//      <AnalyzeAction buildConfiguration = "Debug"> ...
//      <ArchiveAction buildConfiguration = "Release"> ...
//   </Scheme>

#include <string>
#include <vector>

namespace project {

// A target in a project: its ID (BlueprintIdentifier) and the project
// (ReferencedContainer, "container:Foo.xcodeproj").
struct BuildableReference {
  std::string buildableIdentifier;
  std::string blueprintIdentifier;
  std::string buildableName;
  std::string blueprintName;
  std::string referencedContainer;
};

// A test target of the test action, with what of it is tested.
struct Testable : BuildableReference {
  bool skipped = false;
  std::vector<std::string> skippedTests;
  std::vector<std::string> selectedTests; // only these, if not empty
};

// The actions of a scheme, in the order of the BuildActionEntry
// attributes.
enum SchemeAction { TEST, RUN, PROFILE, ARCHIVE, ANALYZE };

struct BuildActionEntry {
  bool buildFor[5]; // indexed by SchemeAction
  BuildableReference buildable;
};

// A pre- or post-action of the build action that runs a script.
struct ExecutionAction {
  std::string title;
  std::string scriptText;
  std::string shellToInvoke;
  BuildableReference environmentBuildable; // whose settings the script sees
};

struct Scheme {
  std::string name; // the file name without ".xcscheme"
  std::string path;
  // The project or workspace whose scheme it is; "container:" locations
  // are relative to the directory that holds it. Set by openContainer().
  std::string containerPath;
  // The name that -list shows: the name, or "Common (P1 project)" if
  // several projects of a workspace have a scheme of this name. Set by
  // openContainer().
  std::string listName;
  bool shared;      // in xcshareddata
  bool hidden = false; // -scheme takes it, but -list does not show it
  std::string lastUpgradeVersion;
  std::string version;

  bool parallelizeBuildables;
  bool buildImplicitDependencies;
  std::vector<BuildActionEntry> buildActionEntries;
  std::vector<ExecutionAction> preActions;
  std::vector<ExecutionAction> postActions;

  // The configuration of each action; empty if the scheme has no such
  // action.
  std::string testConfiguration;
  bool testCoverage = false; // whether the test action collects code coverage
  // The names of the test plans of the test action, in the order of the
  // scheme. Without any, Xcode may create one that has the scheme's name.
  std::vector<std::string> testPlans;
  std::vector<std::string> testPlanReferences; // "container:A.xctestplan"
  bool autocreatesTestPlan = true; // also without a test action
  std::string launchConfiguration;
  std::string profileConfiguration;
  std::string analyzeConfiguration;
  std::string archiveConfiguration;

  std::vector<Testable> testables; // the test targets
  // The enabled arguments and variables of the test action, or those of the
  // launch action if the test action uses them.
  std::vector<std::string> testArguments;
  std::vector<std::pair<std::string, std::string>> testEnvironment;
  // The attributes of the test action that build-for-testing does not
  // follow.
  std::vector<std::string> unusedTestAttributes;
  BuildableReference runnable;               // what the launch action runs
  BuildableReference profileRunnable;        // what the profile action runs

  // The targets that are built for an action, in the order of the scheme.
  std::vector<const BuildableReference *> getBuildables(
      SchemeAction action) const;
};

// Reads a .xcscheme file; the name comes from the file name.
bool readScheme(const std::string &path, Scheme &scheme, std::string &error);

bool parseScheme(const std::string &text, const std::string &path,
                 Scheme &scheme, std::string &error);

// The .xcscheme files of a project or workspace: first the shared ones,
// then those of the user, each sorted by their names. A user scheme with
// the name of a shared one is left out.
std::vector<std::string> findSchemeFiles(const std::string &containerPath,
                                         const std::string &user);

} // namespace project

#endif // OSXCROSS_XC_PROJECT_BUILD_PROJECT_SCHEME_H

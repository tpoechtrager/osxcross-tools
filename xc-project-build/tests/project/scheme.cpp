/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


// Schemes (src/project/scheme.h).

#include <string>
#include <vector>

#include "project/scheme.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (const std::string &s : strings)
    text += (text.empty() ? "" : ",") + s;

  return text;
}

std::string buildableNames(const project::Scheme &scheme,
                           project::SchemeAction action) {
  std::vector<std::string> names;

  for (const project::BuildableReference *buildable :
       scheme.getBuildables(action))
    names.push_back(buildable->blueprintName);

  return join(names);
}

std::string entry(const std::string &name, const std::string &id,
                  const std::string &flags) {
  static const char *const Attributes[] = {
      "buildForTesting", "buildForRunning", "buildForProfiling",
      "buildForArchiving", "buildForAnalyzing"};
  std::string text = "         <BuildActionEntry\n";

  for (size_t i = 0; i < 5; ++i)
    text += std::string("            ") + Attributes[i] + " = \"" +
            (flags[i] == 'y' ? "YES" : "NO") + "\"" +
            (i == 4 ? ">\n" : "\n");

  return text +
         "            <BuildableReference\n"
         "               BuildableIdentifier = \"primary\"\n"
         "               BlueprintIdentifier = \"" + id + "\"\n"
         "               BuildableName = \"" + name + "\"\n"
         "               BlueprintName = \"" + name + "\"\n"
         "               ReferencedContainer = \"container:s.xcodeproj\">\n"
         "            </BuildableReference>\n"
         "         </BuildActionEntry>\n";
}

// A scheme in the layout that Xcode writes.
const std::string SchemeText =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<Scheme\n"
    "   LastUpgradeVersion = \"2600\"\n"
    "   version = \"1.7\">\n"
    "   <BuildAction\n"
    "      parallelizeBuildables = \"YES\"\n"
    "      buildImplicitDependencies = \"NO\">\n"
    "      <PreActions>\n"
    "         <ExecutionAction\n"
    "            ActionType = \"Xcode.IDEStandardExecutionActionsCore."
    "ExecutionActionType.ShellScriptAction\">\n"
    "            <ActionContent\n"
    "               title = \"Run Script\"\n"
    "               scriptText = \"echo pre &gt; &quot;$TMPDIR/x&quot;&#10;\"\n"
    "               shellToInvoke = \"/bin/bash\">\n"
    "               <EnvironmentBuildable>\n"
    "                  <BuildableReference\n"
    "                     BlueprintName = \"beta\">\n"
    "                  </BuildableReference>\n"
    "               </EnvironmentBuildable>\n"
    "            </ActionContent>\n"
    "         </ExecutionAction>\n"
    "      </PreActions>\n"
    "      <BuildActionEntries>\n" +
    entry("beta", "132E181C32431E3697DABCCD", "nyyny") +
    entry("alpha", "3948CCCF35A607E86C711512", "ynyyn") +
    "      </BuildActionEntries>\n"
    "   </BuildAction>\n"
    "   <TestAction\n"
    "      buildConfiguration = \"Debug\">\n"
    "      <Testables>\n"
    "         <TestableReference\n"
    "            skipped = \"NO\">\n"
    "            <BuildableReference\n"
    "               BlueprintName = \"alphaTests\">\n"
    "            </BuildableReference>\n"
    "         </TestableReference>\n"
    "      </Testables>\n"
    "   </TestAction>\n"
    "   <LaunchAction\n"
    "      buildConfiguration = \"Custom\">\n"
    "      <BuildableProductRunnable\n"
    "         runnableDebuggingMode = \"0\">\n"
    "         <BuildableReference\n"
    "            BlueprintName = \"beta\">\n"
    "         </BuildableReference>\n"
    "      </BuildableProductRunnable>\n"
    "   </LaunchAction>\n"
    "   <ProfileAction\n"
    "      buildConfiguration = \"Release\">\n"
    "   </ProfileAction>\n"
    "   <AnalyzeAction\n"
    "      buildConfiguration = \"Debug\">\n"
    "   </AnalyzeAction>\n"
    "   <ArchiveAction\n"
    "      buildConfiguration = \"Release\"\n"
    "      revealArchiveInOrganizer = \"YES\">\n"
    "   </ArchiveAction>\n"
    "</Scheme>\n";

} // unnamed namespace

TEST("a scheme with two targets") {
  project::Scheme scheme;
  std::string error;
  REQUIRE(project::parseScheme(
      SchemeText, "/p/s.xcodeproj/xcshareddata/xcschemes/Mixed.xcscheme",
      scheme, error));
  CHECK_EQ(scheme.name, "Mixed");
  CHECK(scheme.shared);
  CHECK_EQ(scheme.lastUpgradeVersion, "2600");
  CHECK_EQ(scheme.version, "1.7");
  CHECK(scheme.parallelizeBuildables);
  CHECK(!scheme.buildImplicitDependencies);

  REQUIRE(scheme.buildActionEntries.size() == 2u);
  const project::BuildableReference &beta =
      scheme.buildActionEntries[0].buildable;
  CHECK_EQ(beta.blueprintIdentifier, "132E181C32431E3697DABCCD");
  CHECK_EQ(beta.buildableIdentifier, "primary");
  CHECK_EQ(beta.buildableName, "beta");
  CHECK_EQ(beta.referencedContainer, "container:s.xcodeproj");

  CHECK_EQ(buildableNames(scheme, project::TEST), "alpha");
  CHECK_EQ(buildableNames(scheme, project::RUN), "beta");
  CHECK_EQ(buildableNames(scheme, project::PROFILE), "beta,alpha");
  CHECK_EQ(buildableNames(scheme, project::ARCHIVE), "alpha");
  CHECK_EQ(buildableNames(scheme, project::ANALYZE), "beta");
}

TEST("the configurations of the actions of a scheme") {
  project::Scheme scheme;
  std::string error;
  REQUIRE(project::parseScheme(SchemeText, "/p/Mixed.xcscheme", scheme,
                               error));
  CHECK(!scheme.shared);
  CHECK_EQ(scheme.testConfiguration, "Debug");
  CHECK_EQ(scheme.launchConfiguration, "Custom");
  CHECK_EQ(scheme.profileConfiguration, "Release");
  CHECK_EQ(scheme.analyzeConfiguration, "Debug");
  CHECK_EQ(scheme.archiveConfiguration, "Release");
  REQUIRE(scheme.testables.size() == 1u);
  CHECK_EQ(scheme.testables[0].blueprintName, "alphaTests");
  CHECK_EQ(scheme.runnable.blueprintName, "beta");
}

TEST("pre-actions of the build action") {
  project::Scheme scheme;
  std::string error;
  REQUIRE(project::parseScheme(SchemeText, "/p/Mixed.xcscheme", scheme,
                               error));
  REQUIRE(scheme.preActions.size() == 1u);
  CHECK_EQ(scheme.preActions[0].title, "Run Script");
  CHECK_EQ(scheme.preActions[0].scriptText, "echo pre > \"$TMPDIR/x\"\n");
  CHECK_EQ(scheme.preActions[0].shellToInvoke, "/bin/bash");
  CHECK_EQ(scheme.preActions[0].environmentBuildable.blueprintName, "beta");
  CHECK(scheme.postActions.empty());
}

TEST("a scheme without actions") {
  project::Scheme scheme;
  std::string error;
  REQUIRE(project::parseScheme("<Scheme/>", "/p/Empty.xcscheme", scheme,
                               error));
  CHECK(scheme.buildActionEntries.empty());
  CHECK_EQ(scheme.launchConfiguration, "");
  CHECK(!scheme.parallelizeBuildables);
}

TEST("errors in schemes") {
  project::Scheme scheme;
  std::string error;
  CHECK(!project::parseScheme("<Workspace/>", "/p/x.xcscheme", scheme,
                              error));
  CHECK_EQ(error, "the root element is not <Scheme>");
  CHECK(!project::readScheme(ut::tmpDir() + "/No.xcscheme", scheme, error));
  CHECK_EQ(error, "cannot read " + ut::tmpDir() + "/No.xcscheme");
}

TEST("shared schemes come before the schemes of the user") {
  const std::string project = ut::tmpDir() + "/P.xcodeproj";
  const std::string shared = project + "/xcshareddata/xcschemes/";
  const std::string user = project + "/xcuserdata/me.xcuserdatad/xcschemes/";
  const std::string other =
      project + "/xcuserdata/other.xcuserdatad/xcschemes/";

  for (const std::string &path :
       {shared + "b.xcscheme", shared + "A.xcscheme", shared + "notes.txt",
        user + "c.xcscheme", user + "b.xcscheme", user + "0.xcscheme",
        other + "d.xcscheme"})
    REQUIRE(ut::writeFile(path, "<Scheme/>"));

  CHECK_EQ(join(project::findSchemeFiles(project, "me")),
           shared + "A.xcscheme," + shared + "b.xcscheme," + user +
               "0.xcscheme," + user + "c.xcscheme");
  CHECK_EQ(join(project::findSchemeFiles(project, "")),
           shared + "A.xcscheme," + shared + "b.xcscheme");
  CHECK_EQ(join(project::findSchemeFiles(ut::tmpDir() + "/No.xcodeproj",
                                         "me")),
           "");
}

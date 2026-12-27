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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_EXTERNAL_TOOLS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_EXTERNAL_TOOLS_H

// Installed programs that compile files which xc-project-build cannot
// compile itself (docs/external-tools.md). They are used only if the user
// asks for it, and a program is taken only from outside of the project and
// its build directories.

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "settings/table.h"

namespace plan {

struct ExternalTool {
  const char *name;    // the program that is looked up
  const char *setting; // the build setting that names it
};

// The program of Interface Builder files.
extern const ExternalTool InterfaceBuilderTool;

// The setting and environment variable for all tools.
extern const char *const ExternalToolsSetting;

struct ExternalProgram {
  enum Status {
    OFF,       // the user did not ask for external programs
    FOUND,
    NOT_FOUND, // asked for, but there is none
    INVALID    // the path setting names a program that cannot be used
  };

  ExternalProgram() : status(OFF) {}

  Status status;
  std::vector<std::string> command; // its arguments at the start
  std::string path;                 // of the program, as in command[0]
  std::string identity;             // changes if the program does
  std::string searchPath;           // PATH for the program
  std::string error;                // why it cannot be used (INVALID)
  bool isOurs = false;              // actool: the one of these tools
};

// Finds the programs of the targets of one invocation. It caches what xcrun
// answers, and notes each thing only once.
class ExternalTools {
public:
  // With enabled false, as for clean, nothing is looked up.
  explicit ExternalTools(bool enabled);

  // The program for a tool of a target with the settings of table. notes gets
  // the candidates that are not used and the values that are not understood.
  // OFF if the user did not ask for it: with the switch on the command line
  // or in the environment, or with the path setting on the command line.
  ExternalProgram find(const ExternalTool &tool, const settings::Table &table,
                       std::vector<std::string> &notes);

  // A program in PATH that would be used if the user asked for it; empty if
  // there is none or the user turned external programs off.
  std::string findAvailable(const ExternalTool &tool,
                            const settings::Table &table);

  // actool, which needs no switch: the program that the environment variable
  // ACTOOL names, else the first actool in PATH. OFF if ACTOOL is empty.
  ExternalProgram findAssetCompiler(const settings::Table &table,
                                    std::vector<std::string> &notes);

  // True the first time it is called with the key.
  bool isFirstTime(const std::string &key);

private:
  bool enabled;
  std::map<std::string, std::string> xcrunResults;
  std::map<std::string, bool> ownPrograms; // by path
  std::set<std::string> seen;

  std::vector<std::string> getForbidden(const settings::Table &table) const;
  // What "xcode-select -p" answers, if there is one and DEVELOPER_DIR is not
  // set: Apple's programs in /usr/bin start those of that directory.
  std::string
  getSelectedDeveloperDir(const std::vector<std::string> &forbidden);
  bool developerDirKnown = false;
  std::string developerDir;
  std::string getSearchPath(const std::vector<std::string> &forbidden) const;
  std::string findByXcrun(const std::string &name, const settings::Table &table,
                          const std::vector<std::string> &forbidden,
                          std::vector<std::string> &notes);
};

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_EXTERNAL_TOOLS_H

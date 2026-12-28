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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_LEX_YACC_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_LEX_YACC_H

// The sources of lex and yacc, which are compiled as the files that the
// tools write into DERIVED_FILE_DIR. The names of the files and the
// commands are those of a build log of Xcode 27.3.

#include <string>
#include <vector>

#include "plan/plan.h"
#include "settings/table.h"

namespace plan {

struct GeneratedSource {
  bool yacc;
  std::string output;   // the file that is compiled
  std::string language; // of the output, for -x
};

// The file type of a source of lex or yacc that a build rule writes, by the
// suffix of its name; empty for other files.
std::string getLexYaccType(const std::string &path);

// False if a file of this type is not a source of lex or yacc.
bool getGeneratedSource(const std::string &type, const std::string &path,
                        const settings::Table &table, GeneratedSource &out);

// The steps that write the output of 'generated' from path. 'flags' are the
// ones of the file.
std::vector<Step> planLexYacc(const GeneratedSource &generated,
                              const std::string &path,
                              const std::vector<std::string> &flags,
                              const settings::Table &table);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_LEX_YACC_H

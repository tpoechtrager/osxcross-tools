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


#include "plan/lex-yacc.h"

#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {
namespace {

std::string getNameSuffix(const std::string &path) {
  const std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');
  return dot == std::string::npos ? std::string() : name.substr(dot + 1);
}

std::string getName(const std::string &path) {
  const std::string name = util::getBaseName(path);
  return name.substr(0, name.rfind('.'));
}

// The file that yacc writes with -b <DERIVED_FILE_DIR>/y.
std::string getTable(const settings::Table &table, const std::string &suffix) {
  return util::joinPath(table.get("DERIVED_FILE_DIR"), "y.tab." + suffix);
}

} // unnamed namespace

std::string getLexYaccType(const std::string &path) {
  const std::string suffix = getNameSuffix(path);

  // What Xcode 27.3 runs lex and yacc on; .ll and .lex are not among them.
  for (const char *lex : {"l", "lm", "lpp", "lmm", "lxx"}) {
    if (suffix == lex)
      return "sourcecode.lex";
  }

  for (const char *yacc : {"y", "ym", "yy", "ypp", "ymm", "yxx", "yp"}) {
    if (suffix == yacc)
      return "sourcecode.yacc";
  }

  return std::string();
}

bool getGeneratedSource(const std::string &type, const std::string &path,
                        const settings::Table &table, GeneratedSource &out) {
  const std::string suffix = getNameSuffix(path);

  // The suffix says which language the tool writes.
  std::string extension = "c";
  out.language = "c";

  if (suffix == "lm" || suffix == "ym") {
    extension = "m";
    out.language = "objective-c";
  } else if (suffix == "lpp" || suffix == "ll" || suffix == "ypp") {
    extension = "cpp";
    out.language = "c++";
  } else if (suffix == "lxx" || suffix == "yxx") {
    extension = "cxx";
    out.language = "c++";
  } else if (suffix == "yp") {
    extension = "cp";
    out.language = "c++";
  } else if (suffix == "lmm" || suffix == "ymm") {
    extension = "mm";
    out.language = "objective-c++";
  }

  if (type == "sourcecode.yacc") {
    out.yacc = true;
    out.output = getTable(table, extension);
  } else if (type == "sourcecode.lex") {
    out.yacc = false;
    out.output = util::joinPath(table.get("DERIVED_FILE_DIR"),
                                getName(path) + ".yy." + extension);
  } else {
    return false;
  }

  return true;
}

std::vector<Step> planLexYacc(const GeneratedSource &generated,
                              const std::string &path,
                              const std::vector<std::string> &flags,
                              const settings::Table &table) {
  Step step;
  step.kind = generated.yacc ? "Yacc" : "Lex";
  step.title = path;
  step.dir = table.get("SRCROOT");
  std::string program = table.get(generated.yacc ? "YACC" : "LEX");

  if (program.empty())
    program = generated.yacc ? "yacc" : "lex";

  step.command = {program};
  const std::vector<std::string> options =
      table.getList(generated.yacc ? "YACCFLAGS" : "LEXFLAGS");
  step.command.insert(step.command.end(), options.begin(), options.end());
  step.command.insert(step.command.end(), flags.begin(), flags.end());
  step.inputs = {path};

  if (!generated.yacc) {
    step.command.insert(step.command.end(), {"-o", generated.output, path});
    step.outputs = {generated.output};
    return {step};
  }

  const std::string prefix =
      util::joinPath(table.get("DERIVED_FILE_DIR"), "y");
  step.command.insert(step.command.end(), {"-d", "-b", prefix, path});
  const std::string code = getTable(table, "c");
  step.outputs = {code, getTable(table, "h")};

  if (generated.output == code)
    return {step};

  // yacc writes y.tab.c, whatever the language.
  Step copy;
  copy.kind = "Rename";
  copy.title = code + " " + util::getBaseName(generated.output);
  copy.dir = step.dir;
  copy.command = {"/bin/cp", code, generated.output};
  copy.inputs = {code};
  copy.outputs = {generated.output};
  return {step, copy};
}

} // namespace plan

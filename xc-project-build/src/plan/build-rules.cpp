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


#include "plan/build-rules.h"

#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/tool-paths.h"

namespace plan {
namespace {

std::string makeAbsolute(const std::string &path,
                         const settings::Table &table) {
  return path.empty() || path[0] == '/'
             ? path
             : util::joinPath(table.get("SRCROOT"), path);
}

// The variables that describe the file.
std::vector<std::pair<std::string, std::string>>
getInputVariables(const std::string &input, const std::string &arch) {
  const std::string name = util::getBaseName(input);
  const size_t dot = name.rfind('.');
  const std::string dir = util::getDirName(input);
  const std::string parent = util::getBaseName(dir);
  return {
      {"INPUT_FILE_PATH", input},
      {"INPUT_FILE_DIR", dir},
      {"INPUT_FILE_NAME", name},
      {"INPUT_FILE_BASE", name.substr(0, dot)},
      {"INPUT_FILE_SUFFIX",
       dot == std::string::npos ? std::string() : name.substr(dot)},
      {"INPUT_FILE_REGION_PATH_COMPONENT",
       util::endsWith(parent, ".lproj") ? parent + "/" : std::string()},
      {"SCRIPT_INPUT_FILE", input},
      {"CURRENT_ARCH", arch.empty() ? "undefined_arch" : arch},
      {"arch", arch.empty() ? "undefined_arch" : arch},
  };
}

RuleRun planRun(const project::BuildRule &rule, const std::string &input,
                const std::string &flags, const std::string &arch,
                const settings::Table &table, const ScriptTools &tools) {
  RuleRun run;
  run.arch = arch;
  Step &step = run.step;
  step.kind = "RuleScriptExecution";
  step.dir = table.get("SRCROOT");
  const ToolPaths script = replaceToolPaths(rule.script, "/bin/sh", tools);
  step.command = {"/bin/sh", "-c", script.script};
  run.note = script.note;
  step.settingsInEnvironment = true;
  step.inputs = {input};
  settings::Table variables = arch.empty() ? table
                                           : getArchSettings(table, arch);

  for (const auto &variable : getInputVariables(input, arch)) {
    variables.push(variable.first, variable.second);
    step.environment.push_back(variable.first + "=" + variable.second);
  }

  if (!flags.empty())
    step.environment.push_back("OTHER_INPUT_FILE_FLAGS=" + flags);

  for (size_t i = 0; i < rule.inputFiles.size(); ++i) {
    const std::string path =
        makeAbsolute(variables.expand(rule.inputFiles[i]), variables);
    step.inputs.push_back(path);
    step.environment.push_back("SCRIPT_INPUT_FILE_" + std::to_string(i) +
                               "=" + path);
  }

  for (size_t i = 0; i < rule.outputFiles.size(); ++i) {
    RuleOutput output;
    output.path =
        makeAbsolute(variables.expand(rule.outputFiles[i]), variables);

    if (i < rule.outputFilesCompilerFlags.size())
      output.compilerFlags =
          variables.expand(rule.outputFilesCompilerFlags[i]);

    step.outputs.push_back(output.path);
    step.environment.push_back("SCRIPT_OUTPUT_FILE_" + std::to_string(i) +
                               "=" + output.path);
    run.outputs.push_back(output);
  }

  step.environment.push_back("SCRIPT_INPUT_FILE_COUNT=" +
                             std::to_string(rule.inputFiles.size()));
  step.environment.push_back("SCRIPT_OUTPUT_FILE_COUNT=" +
                             std::to_string(rule.outputFiles.size()));
  step.environment.push_back("SCRIPT_INPUT_FILE_LIST_COUNT=0");
  step.environment.push_back("SCRIPT_OUTPUT_FILE_LIST_COUNT=0");
  return run;
}

} // unnamed namespace

bool isScriptRule(const project::BuildRule &rule) {
  return rule.compilerSpec == "com.apple.compilers.proxy.script";
}

std::vector<RuleRun> planRuleScript(const project::BuildRule &rule,
                                    const std::string &input,
                                    const std::string &flags,
                                    const std::vector<std::string> &archs,
                                    const settings::Table &table,
                                    const ScriptTools &tools) {
  std::vector<RuleRun> runs;

  if (rule.runOncePerArchitecture) {
    for (const std::string &arch : archs)
      runs.push_back(planRun(rule, input, flags, arch, table, tools));
  }

  if (runs.empty())
    runs.push_back(planRun(rule, input, flags, std::string(), table, tools));

  return runs;
}

} // namespace plan

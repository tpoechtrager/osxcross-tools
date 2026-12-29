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


#include "exec/executor.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/md5.h"
#include "exec/build-directory.h"
#include "exec/install.h"
#include "exec/builtin.h"
#include "exec/external.h"
#include "plan/paths.h"
#include "exec/script-tools.h"
#include "exec/state.h"
#include "exec/swift.h"
#include "plan/swift.h"

namespace exec {
namespace {

// The MD5 digest of the parts, in hexadecimal.
std::string digest(const std::vector<std::string> &parts) {
  std::string text;

  for (const std::string &part : parts) {
    text += part;
    text += '\0';
  }

  return util::toHex(util::toBytes(crypto::md5(text)));
}

// If path itself is a directory, not a link to one.
bool isRealDirectory(const std::string &path) {
  return util::isDirectory(path) && !util::isSymlink(path);
}

// The files that the linker wrote with -dependency_info: entries of a type
// byte and a name that ends with a zero byte. Type 0x10 is a file that was
// read, 0x11 one that was not found.
std::vector<std::string> parseLinkDependencies(const std::string &text) {
  std::vector<std::string> files;

  for (size_t i = 0; i < text.size();) {
    const char type = text[i];
    const size_t end = text.find('\0', i + 1);

    if (end == std::string::npos)
      break;

    if (type == 0x10 || type == 0x11)
      files.push_back(text.substr(i + 1, end - i - 1));

    i = end + 1;
  }

  return files;
}

// The files of the dependency file of a step. That of the linker starts with
// a zero byte. The others have rules of make: clang writes one with -MMD,
// "dependencies: a.c \<newline> b.h", and swiftc one for each output,
// "a.o : a.swift L.swiftmodule". The files are those after the colons. A
// backslash escapes a space in a name, "$$" is a dollar sign.
std::vector<std::string> readDependencyFile(const std::string &path) {
  std::vector<std::string> files;
  util::Bytes data;

  if (!util::readFile(path, data))
    return files;

  const std::string text = util::toString(data);

  if (!text.empty() && text[0] == 0)
    return parseLinkDependencies(text);

  std::string name;
  bool afterColon = false;

  for (size_t i = 0; i <= text.size(); ++i) {
    const char c = i < text.size() ? text[i] : '\n';
    const char next = i + 1 < text.size() ? text[i + 1] : '\n';

    if (c == '\\' && next != '\n' && next != '\r') {
      name += next;
      ++i;
      continue;
    }

    if (c == '$' && next == '$') {
      name += c;
      ++i;
      continue;
    }

    if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\\') {
      name += c;
      continue;
    }

    if (afterColon && !name.empty())
      files.push_back(name);
    else if (!name.empty() && name[name.size() - 1] == ':')
      afterColon = true;

    name.clear();

    // A backslash continues the rule on the next line.
    if (c == '\\')
      i += next == '\r' && i + 2 < text.size() && text[i + 2] == '\n' ? 2 : 1;
    else if (c == '\n')
      afterColon = false;
  }

  return files;
}

// The directories above a path, nearest first.
std::vector<std::string> getParents(const std::string &path) {
  std::vector<std::string> parents;
  std::string dir = util::getDirName(path);

  while (dir.size() > 1 && dir != "." &&
         (parents.empty() || dir != parents.back())) {
    parents.push_back(dir);
    dir = util::getDirName(dir);
  }

  return parents;
}

// The files of a directory with their sizes and modification times: those of
// the directory do not change with the contents of its files.
void addTree(const std::string &path, std::vector<std::string> &parts) {
  platform::FileInfo info;
  std::string target;
  std::vector<std::string> names;
  parts.push_back(path);

  if (!platform::getFileInfo(path, /*followLinks=*/false, info))
    return;

  if (info.type == platform::FILE_SYMLINK && util::readLink(path, target))
    parts.push_back(target);

  if (info.type != platform::FILE_DIRECTORY) {
    parts.push_back(std::to_string(info.size));
    parts.push_back(std::to_string(info.modificationTime));
  } else if (util::listDirectory(path, names)) {
    for (const std::string &name : names)
      addTree(util::joinPath(path, name), parts);
  }
}

// What the state keeps of the inputs of a step: paths and modification
// times.
typedef std::map<std::string, std::string> Inputs;

// The state of an input. A missing one counts as such, so that it can appear
// later.
std::string getInputState(const plan::Step &step, const std::string &path) {
  const std::string file = path.empty() || path[0] == '/'
                               ? path
                               : util::joinPath(step.dir, path);
  int64_t time = 0;

  if (!util::getModificationTime(file, time))
    return "-";

  if (step.command.empty() || step.command[0] != "builtin-copy" ||
      !util::isDirectory(file))
    return std::to_string(time);

  std::vector<std::string> parts;
  addTree(file + "/", parts);
  return digest(parts);
}

// The files of a directory and the directories in it.
void addTree(const plan::Step &step, const std::string &dir, Inputs &inputs) {
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(dir, entries)) {
    inputs[dir] = "-";
    return;
  }

  inputs[dir] = "d";

  for (const platform::DirectoryEntry &entry : entries) {
    const std::string path = util::joinPath(dir, entry.name);

    if (entry.type == platform::FILE_DIRECTORY)
      addTree(step, path, inputs);
    else
      inputs[path] = getInputState(step, path);
  }
}

Inputs readInputs(const plan::Step &step) {
  Inputs inputs;

  for (const std::string &path : step.inputs)
    inputs[path] = getInputState(step, path);

  for (const std::string &tree : step.inputTrees)
    addTree(step, tree, inputs);

  return inputs;
}

// The current time in nanoseconds, as a modification time.
int64_t getTime() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// Adds the files of the dependency file. One that changed after startTime,
// in nanoseconds, may have changed after the step read it. It gets a state
// that makes the step run again. startTime 0 stands for a step that did not
// run.
void addDependencies(const plan::Step &step, int64_t startTime,
                     Inputs &inputs) {
  if (step.dependencyFile.empty())
    return;

  for (const std::string &path : readDependencyFile(step.dependencyFile)) {
    if (inputs.count(path) ||
        std::count(step.mappedDependencies.begin(),
                   step.mappedDependencies.end(), path))
      continue;

    const std::string state = getInputState(step, path);
    inputs[path] = state;

    if (!startTime || state == "-")
      continue;

    // A time in the future says nothing.
    const int64_t time = std::stoll(state);

    if (time >= startTime && time <= getTime())
      inputs[path] = "changed";
  }
}

std::string getDigest(const Inputs &inputs) {
  std::vector<std::string> parts;

  for (const auto &input : inputs) {
    parts.push_back(input.first);
    parts.push_back(input.second);
  }

  return digest(parts);
}

// The name of a step in the state.
std::string getKey(const Target &target, const plan::Step &step) {
  // A product is linked in place for one architecture and joined for several.
  // Both steps have one record, so that each replaces the file of the other.
  if ((step.kind == "Ld" || step.kind == "Libtool" ||
       step.kind == "CreateUniversalBinary") &&
      !step.outputs.empty())
    return digest({target.projectName, target.name, "Binary",
                   step.outputs[0]});

  // Of the titles of these steps, one lists the architectures, and the other
  // has nothing that tells the configurations apart. All that is compiled
  // into one directory overwrites each other.
  if (step.kind == plan::SwiftHeaderKind)
    return digest({target.projectName, target.name, step.kind,
                   step.outputs[0]});

  if (step.kind == plan::SwiftCompileKind ||
      step.kind == plan::SwiftVerificationKind)
    return digest({target.projectName, target.name, step.kind,
                   util::getDirName(step.outputs[0])});

  return digest({step.global ? std::string() : target.projectName,
                 step.global ? std::string() : target.name, step.kind,
                 step.title});
}

// The bundle of the target, or empty.
std::string getBundle(const Target &target) {
  const std::string name = target.table.get("WRAPPER_NAME");
  return name.empty() ? name
                      : util::joinPath(target.table.get("TARGET_BUILD_DIR"),
                                       name);
}

// The Swift module and the header of a target, as far as they are not in its
// bundle.
Outputs getModuleFiles(const Target &target) {
  const std::string bundle = getBundle(target);
  Outputs files;

  for (const plan::Step &step : target.steps) {
    // Of an XCFramework, only the modules: the library has its own name.
    const bool xcframework = step.kind == "ProcessXCFramework";

    if (!(step.usesSwift || xcframework) ||
        step.kind == plan::SwiftCompileKind)
      continue;

    for (const std::string &path : step.outputs) {
      if ((bundle.empty() || !plan::isIn(path, bundle)) &&
          (!xcframework || path.find(".swiftmodule/") != std::string::npos))
        files[path] = true;
    }
  }

  return files;
}

// The files with the asset symbols of a target.
Outputs getSymbolFiles(const Target &target) {
  Outputs files;

  for (const plan::Step &step : target.steps) {
    if (step.kind != "GenerateAssetSymbols")
      continue;

    for (const std::string &path : step.outputs)
      files[path] = false;
  }

  return files;
}

// The key of getSymbolFiles() in the state.
std::string getSymbolKey(const Target &target) {
  return digest({target.projectName, target.name, "asset symbols",
                 target.table.get("TARGET_TEMP_DIR")});
}

// The key of getModuleFiles() in the state.
std::string getModuleKey(const Target &target) {
  return digest({target.projectName, target.name, "Swift module",
                 target.table.get("TARGET_TEMP_DIR"),
                 target.table.get("BUILT_PRODUCTS_DIR")});
}

// Removes the directories of a Swift module after their last file: that of
// the source information and the module itself. Other directories can be
// those of somebody else.
void removeEmptyModule(const std::string &path) {
  std::string dir = util::getDirName(path);

  if (util::getBaseName(dir) == "Project" &&
      util::endsWith(util::getDirName(dir), ".swiftmodule")) {
    platform::removeDirectory(dir);
    dir = util::getDirName(dir);
  }

  // Fails while a file is left, also one of another target.
  if (util::endsWith(dir, ".swiftmodule"))
    platform::removeDirectory(dir);
}

// The steps whose outputs are files. A directory in the place of one was
// not made by a build.
bool writesFiles(const plan::Step &step) {
  if (step.usesSwift || step.copiesFiles)
    return true;

  for (const char *kind :
       {"CompileC", "Ld", "Libtool", "CreateUniversalBinary",
        "ProcessInfoPlistFile", "WriteAuxiliaryFile",
        "ProcessProductPackaging", "ProcessProductPackagingDER"}) {
    if (step.kind == kind)
      return true;
  }

  return false;
}

// "xcrun clang" without --sdk takes the SDK and its platform from SDKROOT;
// -isysroot alone does not select the compiler of an iOS SDK. Empty without
// an SDK.
std::string getSdkVariable(const Target &target) {
  const std::string sdkRoot = target.table.get("SDKROOT");
  return sdkRoot.empty() ? sdkRoot : "SDKROOT=" + sdkRoot;
}

bool makesDirectory(const plan::Step &step) {
  return step.kind == "MkDir" || step.kind == "CreateBuildDirectory";
}

// The command of an external build tool often runs scripts of the project.
bool runsScript(const plan::Step &step) {
  return step.kind == "PhaseScriptExecution" ||
         step.kind == "RuleScriptExecution" ||
         step.kind == "ExternalBuildToolExecution";
}

// Starts the command of a step that is not built in.
bool startStep(const plan::Step &step, const Target &target,
               const Options &options, platform::Process &process,
               std::string &error) {
  std::vector<std::string> command = step.command;
  std::vector<std::string> environment;

  if (command[0] == "codesign")
    command[0] = options.codesign;

  const std::string sdkVariable = getSdkVariable(target);

  if (!sdkVariable.empty())
    environment.push_back(sdkVariable);

  // A script sees the build settings, as in Xcode, but keeps the PATH of
  // this process, where the tools of OSXCross are.
  if (step.settingsInEnvironment || step.kind == "PhaseScriptExecution") {
    for (const std::string &name : target.table.getNames()) {
      if (name != "PATH")
        environment.push_back(name + "=" + target.table.get(name));
    }
  }

  environment.insert(environment.end(), step.environment.begin(),
                     step.environment.end());

  if (!step.external.scratch.empty())
    environment.push_back("PATH=" + step.external.searchPath);

  if (runsScript(step))
    addScriptTools(environment, options.scriptTools);

  if (platform::startProcess(command, step.dir, environment, process, error))
    return true;

  // Hosts without the names lex and yacc may have flex and bison.
  if (command[0] == "lex" || command[0] == "yacc") {
    const bool yacc = command[0] == "yacc";
    command[0] = yacc ? "bison" : "flex";

    if (yacc)
      command.insert(command.begin() + 1, "-y");

    if (platform::startProcess(command, step.dir, environment, process, error))
      return true;

    error += yacc ? "; install bison or yacc, or set YACC"
                  : "; install flex or lex, or set LEX";
  }

  if (step.command[0] == "codesign")
    error += "; set CODESIGN to the codesign of OSXCross, or "
             "CODE_SIGNING_ALLOWED=NO";

  return false;
}

struct Node {
  Node()
      : target(0), step(nullptr), pending(0), state(WAITING), ran(false),
        startTime(0) {}

  enum State { WAITING, READY, RUNNING, DONE };

  size_t target;
  const plan::Step *step; // nullptr for the end of a target
  std::vector<size_t> dependents;
  size_t pending; // dependencies that have not finished
  State state;
  bool ran;
  int64_t startTime;
  std::chrono::steady_clock::time_point started; // for the timing summary
  Inputs inputs; // as they were when the step started
};

class Executor {
public:
  Executor(const std::vector<Target> &t, const Options &o, std::ostream &s)
      : targets(t), options(o), out(s), targetRan(t.size(), false),
        failed(false), checkedDsymutil(false), haveDsymutil(false),
        checkedCompiler(false) {}

  std::vector<std::string> run() {
    makeGraph();

    if (!removeStaleFiles())
      return failures;

    for (size_t i = 0; i < nodes.size(); ++i) {
      if (!nodes[i].pending)
        ready.insert(i);
    }

    struct Running {
      size_t node;
      platform::Process process;
    };

    std::vector<Running> running;

    for (;;) {
      while (running.size() < static_cast<size_t>(options.jobs)) {
        auto next = ready.begin();

        // After a failure, the other sources are still compiled, but
        // nothing else starts (measured with two-src: no Ld).
        while (failed && next != ready.end() &&
               !(nodes[*next].step && nodes[*next].step->kind == "CompileC"))
          ++next;

        if (next == ready.end())
          break;

        const size_t index = *next;
        ready.erase(next);
        Node &node = nodes[index];

        if (!node.step || !needsToRun(node)) {
          // Another target can have run a step that they share.
          if (node.step) {
            recordOutputs(node, /*finished=*/true);
            printLeftOut(*node.step);
          }

          finish(index, /*ran=*/false, /*ok=*/true);
          continue;
        }

        if (isBuiltin(*node.step)) {
          std::string error;
          const bool ok =
              prepare(index, error) &&
              runBuiltin(*node.step, targets[node.target].table, error);
          print(node, ok ? std::string() : "error: " + error + "\n");
          finish(index, /*ran=*/true, ok);
          continue;
        }

        std::string skipReason;

        if (isSkippedTool(*node.step, skipReason)) {
          out << "warning: " << skipReason << std::endl;
          finish(index, /*ran=*/false, /*ok=*/true);
          continue;
        }

        Running entry;
        entry.node = index;
        std::string error;

        if (!prepare(index, error) ||
            !startStep(*node.step, targets[node.target], options, entry.process,
                       error)) {
          print(node, "error: " + error + "\n");
          finish(index, /*ran=*/true, /*ok=*/false);
          continue;
        }

        node.state = Node::RUNNING;
        running.push_back(entry);
      }

      if (running.empty())
        break;

      std::vector<platform::Process *> processes;

      for (Running &entry : running)
        processes.push_back(&entry.process);

      const size_t done = platform::waitForAny(processes);
      const Running entry = running[done];
      running.erase(running.begin() + static_cast<long>(done));
      std::string output = entry.process.output;
      bool ok = entry.process.exitCode == 0;

      if (ok && nodes[entry.node].step->checksOutputs) {
        const std::string missing = findMissingOutput(*nodes[entry.node].step);
        ok = missing.empty();

        if (!ok)
          output += "error: the command did not write " + missing + "\n";
      }

      if (ok && !nodes[entry.node].step->external.scratch.empty()) {
        std::string error;
        ok = finishExternalRun(*nodes[entry.node].step,
                               getOtherOutputs(nodes[entry.node]), error);

        if (!ok)
          output += "error: " + error + "\n";
        else if (!nodes[entry.node].step->external.leftOut.empty())
          writeLeftOut(nodes[entry.node].step->external.leftOut, output);
      }

      // Only a linked image has load commands.
      if (ok && nodes[entry.node].step->kind == "Ld" &&
          nodes[entry.node].step->usesSwiftRuntime &&
          !nodes[entry.node].step->outputs.empty())
        output +=
            getSwiftRuntimeWarnings(nodes[entry.node].step->outputs[0]);

      if (!ok)
        output += getMissingMacroErrors(output);

      if (!ok && output.empty())
        output = "error: " +
                 (options.quiet ? getLine(nodes[entry.node]) + ": " : "") +
                 "the command failed with exit code " +
                 std::to_string(entry.process.exitCode) + "\n";

      print(nodes[entry.node], output);
      finish(entry.node, /*ran=*/true, ok);
    }

    for (const MovedOutput &output : movedOutputs) {
      State &state = getState(output.target);

      if (state.isOutputOfOther(output.path, output.place)) {
        Outputs files = state.getOutputs(output.place);
        files.erase(output.path);
        state.setOutputs(output.place, files);
      }
    }

    for (auto &entry : states) {
      const std::string path = State::getPath(entry.first);
      checkState(path, entry.second.save(path));
    }

    // Steps that wait for each other never become ready; this would be an
    // error of the plan.
    for (const Node &node : nodes) {
      if (!failed && node.state != Node::DONE && node.step) {
        out << "error: the step waits for a step that cannot run\n";
        print(node, std::string());
        failures.push_back(getLine(node));
        break;
      }
    }

    return failures;
  }

private:
  const std::vector<Target> &targets;
  const Options &options;
  std::ostream &out;
  std::vector<Node> nodes;
  // The keys of the steps of this build that write a file.
  std::map<std::string, std::set<std::string>> writerKeys;
  std::set<size_t> ready;
  std::vector<bool> targetRan;
  std::vector<std::string> failures;
  bool failed;
  std::map<std::string, State> states; // by OBJROOT
  std::set<std::string> badStates;     // files that cannot be written
  // The files that the steps of each target put into places of the state.
  std::vector<std::map<std::string, Outputs>> plannedOutputs;
  // Files in the state of a target that are now those of another one.
  struct MovedOutput {
    size_t target;
    std::string place;
    std::string path;
  };
  std::vector<MovedOutput> movedOutputs;
  std::map<size_t, std::string> settingsDigests;
  bool checkedDsymutil;
  bool haveDsymutil;
  bool checkedCompiler;
  std::string compilerVersion;

  void addEdge(size_t from, size_t to) {
    if (from == to)
      return;

    std::vector<size_t> &list = nodes[from].dependents;

    if (std::find(list.begin(), list.end(), to) != list.end())
      return;

    list.push_back(to);
    ++nodes[to].pending;
  }

  // A step that writes an input of a step later in the list of its target
  // also comes first, unless a barrier lies between them: compiling waits
  // for the headers of a Headers phase that follows the Sources phase.
  void makeGraph() {
    std::vector<size_t> ends(targets.size());
    std::vector<size_t> segments; // barriers before each node
    std::map<std::string, size_t> writers;

    for (size_t t = 0; t < targets.size(); ++t) {
      size_t segment = 0;

      for (const plan::Step &step : targets[t].steps) {
        if (step.barrier)
          ++segment;

        nodes.push_back(Node());
        nodes.back().target = t;
        nodes.back().step = &step;
        segments.push_back(segment);

        if (step.barrier)
          ++segment;

        const std::string key = getKey(nodes.back());

        for (const std::string &path : step.outputs) {
          writerKeys[path].insert(key);

          if (!writers.count(path))
            writers[path] = nodes.size() - 1;
        }
      }

      ends[t] = nodes.size();
      nodes.push_back(Node());
      nodes.back().target = t;
      segments.push_back(segment);
    }

    for (size_t t = 0, index = 0; t < targets.size(); ++t, ++index) {
      const size_t first = index;
      size_t barrier = SIZE_MAX;

      for (; index < ends[t]; ++index) {
        const plan::Step &step = *nodes[index].step;

        for (size_t dependency : targets[t].dependencies) {
          if (dependency < t)
            addEdge(ends[dependency], index);
        }

        if (barrier != SIZE_MAX)
          addEdge(barrier, index);

        if (step.barrier) {
          for (size_t earlier = first; earlier < index; ++earlier)
            addEdge(earlier, index);

          barrier = index;
        }

        std::vector<std::string> paths = step.inputs;

        for (const std::string &path : step.outputs) {
          const std::vector<std::string> parents = getParents(path);
          paths.insert(paths.end(), parents.begin(), parents.end());
        }

        paths.insert(paths.end(), step.inputTrees.begin(),
                     step.inputTrees.end());
        std::vector<std::string> read = step.inputs;
        read.insert(read.end(), step.inputTrees.begin(),
                    step.inputTrees.end());

        for (const std::string &input : read) {
          const std::vector<std::string> parents = getParents(input);
          paths.insert(paths.end(), parents.begin(), parents.end());
        }

        for (const std::string &path : paths) {
          auto writer = writers.find(path);

          if (writer == writers.end() || writer->second == index)
            continue;

          const size_t from = writer->second;

          if (from < index || (nodes[from].target == t &&
                               segments[from] == segments[index]))
            addEdge(from, index);
        }

        addEdge(index, ends[t]);
      }
    }
  }

  // Whether another step of the build writes a path.
  std::function<bool(const std::string &)>
  getOtherOutputs(const Node &node) const {
    const std::string key = getKey(node);
    return [this, key](const std::string &path) {
      const auto writers = writerKeys.find(path);
      return writers != writerKeys.end() && !writers->second.count(key);
    };
  }

  std::string getKey(const Node &node) const {
    return exec::getKey(targets[node.target], *node.step);
  }

  // Removes the files that an earlier build put into the bundle of a target,
  // or into the place where others find its Swift module, and that no step
  // makes any more, such as a resource that the project does not have now.
  // Files that scripts write are left alone. False after an error: another
  // target could use an old file that is still there.
  bool removeStaleFiles() {
    plannedOutputs.resize(targets.size());
    std::set<std::string> current;

    for (const Node &node : nodes) {
      if (!node.step || makesDirectory(*node.step))
        continue;

      current.insert(node.step->outputs.begin(), node.step->outputs.end());
      const std::vector<std::string> published = getPublishedFiles(*node.step);
      current.insert(published.begin(), published.end());
    }

    for (size_t t = 0; t < targets.size(); ++t) {
      const settings::Table &table = targets[t].table;
      const std::string bundle = getBundle(targets[t]);

      if (!bundle.empty()) {
        Outputs files;

        for (const plan::Step &step : targets[t].steps) {
          if (step.kind == "MkDir" || step.kind == "PhaseScriptExecution")
            continue;

          for (const std::string &path : step.outputs) {
            if (path != bundle && plan::isIn(path, bundle) &&
                !isProduct(step, path))
              files[path] = writesFiles(step);
          }
        }

        updateOutputs(t, getBundleKey(targets[t]), {bundle}, current, files);
      }

      updateOutputs(t, getModuleKey(targets[t]),
                    {table.get("BUILT_PRODUCTS_DIR"), table.get("OBJROOT")},
                    current, getModuleFiles(targets[t]));
      // The sources find a generated header there even without its step.
      updateOutputs(t, getSymbolKey(targets[t]), {table.get("OBJROOT")},
                    current, getSymbolFiles(targets[t]));
    }

    return failures.empty();
  }

  // Removes the stale files in dirs that the state has for the key. files are
  // those that the target makes now. The state gets them when a step runs, see
  // recordOutputs(), and keeps those that it has. It also keeps a file that is
  // now one of another target, until that has made it.
  void updateOutputs(size_t target, const std::string &key,
                     const std::vector<std::string> &dirs,
                     const std::set<std::string> &current,
                     const Outputs &files) {
    State &state = getState(target);
    Outputs kept;
    plannedOutputs[target][key] = files;

    for (const auto &output : state.getOutputs(key)) {
      const std::string &path = output.first;
      const bool other = state.isOutputOfOther(path, key);

      if (files.count(path) || (!other && current.count(path))) {
        if (exists(path))
          kept.insert(output);

        if (!files.count(path))
          movedOutputs.push_back({target, key, path});

        continue;
      }

      if (other || !isStale(path, dirs, current) ||
          (output.second && isRealDirectory(path)))
        continue;

      setTargetRan(target, 0);

      if (!util::removeTree(path)) {
        const std::string error =
            "unable to remove the stale file '" + path +
            "': " + platform::getErrorMessage(errno);
        out << "error: " << error << std::endl;
        failures.push_back(error);
        kept.insert(output);
      } else if (!options.quiet) {
        out << "note: Removed stale file '" << path << "'" << std::endl;
      }

      if (output.second) {
        removeEmptyModule(path);
        removeEmptyProductDirs(path);
      }
    }

    if (state.getOutputs(key) != kept) {
      state.setOutputs(key, kept);
      checkState(getStatePath(target), state.save(getStatePath(target)));
    }
  }

  // Also for a link to nothing, and for a file that cannot be accessed.
  static bool exists(const std::string &path) {
    platform::FileInfo info;
    return platform::getFileInfo(path, /*followLinks=*/false, info) ||
           (errno != ENOENT && errno != ENOTDIR && errno != ELOOP);
  }

  // Puts the outputs of a step into the state as files of its target. Before
  // the step has run, only those that do not exist: another file can be one of
  // somebody else, which the step does not replace if it fails.
  void recordOutputs(const Node &node, bool finished) {
    if (makesDirectory(*node.step) ||
        node.step->kind == "PhaseScriptExecution")
      return;

    const std::string statePath = getStatePath(node.target);

    for (const auto &place : plannedOutputs[node.target]) {
      Outputs files;

      for (const std::string &path : node.step->outputs) {
        const auto planned = place.second.find(path);

        if (planned != place.second.end() && (finished || !exists(path)))
          files.insert(*planned);
      }

      checkState(statePath, getState(node.target)
                                .addOutputs(statePath, place.first, files));
    }

    if (!finished || getBundle(targets[node.target]).empty())
      return;

    Outputs published;

    for (const std::string &path : getPublishedFiles(*node.step))
      published[path] = true;

    if (!published.empty())
      checkState(statePath,
                 getState(node.target)
                     .addOutputs(statePath, getBundleKey(targets[node.target]),
                                 published));
  }

  static std::string getBundleKey(const Target &target) {
    return digest({target.projectName, target.name, getBundle(target)});
  }

  // Whether path is a product that a step publishes, which can be a
  // directory; its files are in the state instead.
  static bool isProduct(const plan::Step &step, const std::string &path) {
    for (const plan::ExternalProduct &product : step.external.products) {
      if (product.path == path)
        return true;
    }

    return false;
  }

  static bool isStale(const std::string &path,
                      const std::vector<std::string> &dirs,
                      const std::set<std::string> &current) {
    if (current.count(path))
      return false;

    if (!exists(path))
      return false;

    platform::FileInfo info;
    const bool found =
        platform::getFileInfo(path, /*followLinks=*/false, info);

    // A step can make a file in it, or copy a directory around it.
    for (const std::string &output : current) {
      if (plan::isIn(output, path) || plan::isIn(path, output))
        return false;
    }

    return std::any_of(dirs.begin(), dirs.end(),
                       [&path, found](const std::string &dir) {
                         // Without access to the file, removing it fails, and
                         // the next build tries it again.
                         return found ? isReallyIn(path, dir)
                                      : plan::isIn(path, dir);
                       });
  }

  // The version of the compiler, which the command of a step does not show:
  // another toolchain in PATH, or a new one in the same place.
  const std::string &getCompilerVersion() {
    if (!checkedCompiler) {
      int exitCode = -1;
      platform::captureOutput({"xcrun", "clang", "--version"},
                              compilerVersion, exitCode);
      checkedCompiler = true;
    }

    return compilerVersion;
  }

  const std::string &getSettingsDigest(size_t target) {
    auto found = settingsDigests.find(target);

    if (found != settingsDigests.end())
      return found->second;

    std::vector<std::string> parts;
    const settings::Table &table = targets[target].table;

    for (const std::string &name : table.getNames()) {
      if (name != "COLOR_DIAGNOSTICS")
        parts.push_back(name + "=" + table.get(name));
    }

    return settingsDigests[target] = digest(parts);
  }

  // -j<n> of swiftc, and <n> after its -num-threads: -jobs does not change
  // what a step makes.
  static bool isJobCount(const std::string &arg, const std::string &previous) {
    const std::string number =
        util::startsWith(arg, "-j") ? arg.substr(2)
                                    : previous == "-num-threads" ? arg : "";
    return !number.empty() &&
           number.find_first_not_of("0123456789") == std::string::npos;
  }

  std::string getSignature(const Node &node) {
    const plan::Step &step = *node.step;
    std::vector<std::string> parts = {step.kind, step.title, step.dir,
                                      step.content};

    if (!step.toolIdentity.empty())
      parts.push_back(step.toolIdentity);

    // Colors do not change what a step makes, so that a build on a
    // terminal and one into a pipe do not run each other's steps again.
    for (const std::string &arg : step.command) {
      if (arg != "-fcolor-diagnostics" && arg != "-fno-color-diagnostics" &&
          !(step.usesSwift && isJobCount(arg, parts.back())))
        parts.push_back(arg);
    }

    // What startStep() puts into the environment of a command.
    if (!step.command.empty() &&
        !util::startsWith(step.command[0], "builtin-"))
      parts.push_back(getSdkVariable(targets[node.target]));

    parts.insert(parts.end(), step.environment.begin(),
                 step.environment.end());

    if (!step.command.empty() && step.command[0] == "xcrun")
      parts.push_back(getCompilerVersion());

    // These steps read the build settings themselves.
    if (step.settingsInEnvironment || step.kind == "PhaseScriptExecution" ||
        step.kind == "ProcessInfoPlistFile")
      parts.push_back(getSettingsDigest(node.target));

    // The programs that the script gets in PATH.
    if (runsScript(step)) {
      const std::string tools = getScriptToolsSignature(options.scriptTools);

      if (!tools.empty())
        parts.push_back(tools);
    }

    return digest(parts);
  }

  State &getState(size_t target) {
    const std::string objRoot = targets[target].table.get("OBJROOT");
    auto found = states.find(objRoot);

    if (found != states.end())
      return found->second;

    State &state = states[objRoot];
    state.load(State::getPath(objRoot));
    return state;
  }

  std::string getStatePath(size_t target) const {
    return State::getPath(targets[target].table.get("OBJROOT"));
  }

  // Stops the build if the state cannot be written: the next one would take an
  // old state for the current one, and leave files that are not needed any
  // more.
  void checkState(const std::string &path, bool written) {
    if (written || !badStates.insert(path).second)
      return;

    const std::string error = "unable to write '" + path +
                              "', the state of the build: " +
                              platform::getErrorMessage(errno);
    out << "error: " << error << std::endl;
    failures.push_back(error);
    failed = true;
  }

  void append(size_t target, const std::string &key) {
    const std::string path = getStatePath(target);
    checkState(path, getState(target).append(path, key));
  }

  // The steps for the product as a whole run again after one of the target
  // ran, in the next build if this one does not get that far. first is the
  // first node that can be one of them.
  void setTargetRan(size_t target, size_t first) {
    targetRan[target] = true;

    for (size_t i = first; i < nodes.size(); ++i) {
      Record record;

      if (nodes[i].target != target || !nodes[i].step ||
          !nodes[i].step->afterChanges ||
          !getState(target).find(getKey(nodes[i]), record))
        continue;

      getState(target).erase(getKey(nodes[i]));
      append(target, getKey(nodes[i]));
    }
  }

  // Whether an earlier build ran a step that wrote an output of this one last
  // and that this build does not have: the compile of a source with the same
  // name in another language, or the copy of another file.
  bool hasOtherWriter(const Node &node) {
    if (makesDirectory(*node.step))
      return false;

    for (const std::string &path : node.step->outputs) {
      const std::string writer = getState(node.target).getWriter(path);

      if (!writer.empty() && !writerKeys[path].count(writer))
        return true;
    }

    return false;
  }

  bool needsToRun(Node &node) {
    const plan::Step &step = *node.step;
    Record record;

    if (step.always || !getState(node.target).find(getKey(node), record) ||
        record.signature != getSignature(node) || hasOtherWriter(node))
      return true;

    for (const std::string &path : step.outputs) {
      if (!util::pathExists(path))
        return true;
    }

    if (!hasPublishedFiles(step))
      return true;

    // Another step makes a published file now, which the run reports.
    const std::function<bool(const std::string &)> isOtherOutput =
        getOtherOutputs(node);
    const std::vector<std::string> published = getPublishedFiles(step);

    if (std::any_of(published.begin(), published.end(), isOtherOutput))
      return true;

    if (step.afterChanges && targetRan[node.target])
      return true;

    node.inputs = readInputs(step);
    addDependencies(step, /*startTime=*/0, node.inputs);
    return record.inputs != getDigest(node.inputs);
  }

  // dsymutil is optional: without it, there is no dSYM file.
  bool isSkippedTool(const plan::Step &step, std::string &reason) {
    if (step.kind != "GenerateDSYMFile")
      return false;

    if (!checkedDsymutil) {
      std::string output;
      int exitCode = -1;
      haveDsymutil = platform::captureOutput({"xcrun", "-f", "dsymutil"},
                                             output, exitCode) &&
                     exitCode == 0;
      checkedDsymutil = true;
    }

    reason = "xcrun cannot find dsymutil; no dSYM file for " +
             step.title.substr(0, step.title.find(' '));
    return !haveDsymutil;
  }

  static std::string findMissingOutput(const plan::Step &step) {
    std::vector<std::string> files = step.outputs;

    if (!step.dependencyFile.empty())
      files.push_back(step.dependencyFile);

    for (const std::string &path : files) {
      if (!util::pathExists(path))
        return path;
    }

    return std::string();
  }

  // Removes what an earlier run of an incremental compiler left, so that the
  // next one neither builds on it nor passes it off as its own. All of it is
  // in the directory of the first output; a file elsewhere, also one behind
  // a link, can be of somebody else.
  static bool removeOutputs(const plan::Step &step, const std::string &objRoot,
                            std::string &error) {
    std::vector<std::string> files = step.incrementalState;

    if (step.checksOutputs) {
      files.insert(files.end(), step.outputs.begin(), step.outputs.end());

      if (!step.dependencyFile.empty())
        files.push_back(step.dependencyFile);
    }

    const std::string dir =
        step.outputs.empty() ? "" : util::getDirName(step.outputs[0]);

    for (const std::string &path : files) {
      if (util::pathExists(path) &&
          (!isReallyIn(path, dir) ||
           (plan::isIn(path, objRoot) && !isReallyIn(path, objRoot)))) {
        error = "'" + path + "' is in the way, and not in the build directory";
        return false;
      }

      if (!platform::removeFile(path) && errno != ENOENT) {
        error = "unable to remove '" + path + "', which is from an earlier "
                "build: " + platform::getErrorMessage(errno);
        return false;
      }
    }

    return true;
  }

  // Before a step runs: creates the directories of its outputs, as Xcode,
  // and removes its record. If the build is interrupted, its outputs can be
  // incomplete.
  bool prepare(size_t index, std::string &error) {
    Node &node = nodes[index];

    for (const std::string &path : node.step->outputs)
      util::makeDirectories(util::getDirName(path));

    node.startTime = getTime();
    node.started = std::chrono::steady_clock::now();
    node.inputs = readInputs(*node.step);
    Record record;
    const bool usable = getState(node.target).find(getKey(node), record) &&
                        record.signature == getSignature(node) &&
                        !hasOtherWriter(node);
    getState(node.target).erase(getKey(node));
    append(node.target, getKey(node));

    if (!makesDirectory(*node.step))
      checkState(getStatePath(node.target),
                 getState(node.target).setWriter(getStatePath(node.target),
                                                 getKey(node),
                                                 node.step->outputs));

    recordOutputs(node, /*finished=*/false);

    if (badStates.count(getStatePath(node.target))) {
      error = "the step did not run, as the state of the build cannot be "
              "written";
      return false;
    }

    // A script without outputs runs in every build; Xcode does not sign
    // the product again for it.
    if (!node.step->always || !node.step->outputs.empty())
      setTargetRan(node.target, index + 1);

    if (!usable &&
        !removeOutputs(*node.step, targets[node.target].table.get("OBJROOT"),
                       error))
      return false;

    return node.step->external.scratch.empty() ||
           prepareExternalRun(
               *node.step,
               targets[node.target].table.get("TARGET_TEMP_DIR"),
               getOtherOutputs(node), error);
  }

  std::string getLine(const Node &node) const {
    const Target &target = targets[node.target];
    std::string line = node.step->kind + " " + node.step->title;

    if (!node.step->global)
      line += " (in target '" + target.name + "' from project '" +
              target.projectName + "')";

    return line;
  }

  // What a step left out is shown again when the step does not run.
  void printLeftOut(const plan::Step &step) {
    util::Bytes content;

    if (!step.external.leftOut.empty() &&
        util::readFile(step.external.leftOut, content))
      out << util::toString(content);
  }

  void print(const Node &node, const std::string &output) {
    const Target &target = targets[node.target];
    std::string text =
        plan::formatStep(*node.step, target.name, target.projectName);
    text.erase(text.size() - 1);
    text += output;

    if (!output.empty() && output[output.size() - 1] != '\n')
      text += '\n';

    if (!node.step->warning.empty())
      out << node.step->warning << "\n";

    if (options.quiet) {
      text = output;

      if (!text.empty() && text[text.size() - 1] != '\n')
        text += '\n';

      out << text << std::flush;
      return;
    }

    out << text << "\n" << std::flush;
  }

  // Signing changes the binary that earlier steps of the target read,
  // such as GenerateDSYMFile. Their records take the signed file, as
  // otherwise each build would make the dSYM file and sign again. The last
  // argument of the step is what it changed.
  void updateInputs(size_t index) {
    const std::string &changed = nodes[index].step->command.back();
    State &state = getState(nodes[index].target);

    for (size_t i = index; i-- > 0 && nodes[i].target == nodes[index].target;) {
      Node &node = nodes[i];
      Record record;

      if (!state.find(getKey(node), record))
        continue;

      for (auto &input : node.inputs) {
        if (plan::isIn(input.first, changed))
          input.second = getInputState(*node.step, input.first);
      }

      const std::string inputs = getDigest(node.inputs);

      if (record.inputs == inputs)
        continue;

      record.inputs = inputs;
      state.set(getKey(node), record);
      append(node.target, getKey(node));
    }
  }

  void finish(size_t index, bool ran, bool ok) {
    Node &node = nodes[index];
    node.state = Node::DONE;
    node.ran = ran;

    if (ran && ok && node.step && options.timings) {
      Timing &timing = (*options.timings)[node.step->kind];
      ++timing.tasks;
      timing.seconds += std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - node.started)
                            .count();
    }

    if (ran && ok && node.step) {
      addDependencies(*node.step, node.startTime, node.inputs);
      Record record;
      record.signature = getSignature(node);
      record.inputs = getDigest(node.inputs);
      getState(node.target).set(getKey(node), record);
      append(node.target, getKey(node));
      recordOutputs(node, /*finished=*/true);

      if (node.step->afterChanges)
        updateInputs(index);
    }

    if (!ok) {
      failed = true;
      failures.push_back(getLine(node));
      return;
    }

    for (size_t dependent : node.dependents) {
      if (--nodes[dependent].pending == 0)
        ready.insert(dependent);
    }
  }
};

// The files and directories that clean must keep: the sources and the
// directories above them. They are kept as device and inode, so that
// another spelling of a path, as on a case-insensitive file system, does
// not get past the check.
class Sources {
public:
  // Nothing to keep if the path does not exist. relative paths are taken from
  // the current directory.
  void add(const std::string &path) {
    platform::FileInfo info;

    if (path.empty() ||
        !platform::getFileInfo(path, /*followLinks=*/false, info))
      return;

    // A link and what it points to.
    if (info.type == platform::FILE_SYMLINK)
      addWithParents(util::getRealPath(path));

    const std::string name = util::getBaseName(path);
    addWithParents(name == "." || name == ".."
                       ? util::getRealPath(path)
                       : util::joinPath(
                             util::getRealPath(util::getDirName(path)), name));
  }

  bool has(const std::string &path) const {
    platform::FileInfo info;
    return platform::getFileInfo(path, /*followLinks=*/false, info) &&
           identities.count(std::make_pair(info.device, info.file));
  }

private:
  std::set<std::pair<uint64_t, uint64_t>> identities;

  void addWithParents(const std::string &path) {
    std::vector<std::string> paths = getParents(path);
    paths.insert(paths.begin(), path);
    paths.push_back("/");

    for (const std::string &entry : paths) {
      platform::FileInfo info;

      if (platform::getFileInfo(entry, /*followLinks=*/false, info))
        identities.insert(std::make_pair(info.device, info.file));
    }
  }
};

std::string getSourcesError(const std::string &path) {
  return "unable to remove '" + path +
         "': the sources of the project are in it";
}

} // unnamed namespace

std::vector<std::string> runBuild(const std::vector<Target> &targets,
                                  const Options &options, std::ostream &out) {
  return Executor(targets, options, out).run();
}

bool runCleanSteps(const std::vector<Target> &targets, const Options &options,
                   std::ostream &out) {
  for (const Target &target : targets) {
    for (const plan::Step &step : target.cleanSteps) {
      std::string text =
          plan::formatStep(step, target.name, target.projectName);
      text.erase(text.size() - 1);

      if (!options.quiet)
        out << text;

      platform::Process process;
      std::string error = step.error;
      std::vector<platform::Process *> running = {&process};
      const bool started =
          error.empty() &&
          startStep(step, target, options, process, error);

      if (started)
        platform::waitForAny(running);

      std::string output = started ? process.output : "error: " + error + "\n";

      if (!output.empty() && output[output.size() - 1] != '\n')
        output += '\n';

      out << output << (options.quiet ? "" : "\n") << std::flush;

      if (!started || process.exitCode != 0)
        return false;
    }
  }

  return true;
}

bool prepareBuild(const std::vector<Target> &targets, bool archives,
                  BuildLock &lock, std::string &error) {
  // Sorted, so that a directory comes before those in it.
  std::set<std::string> dirs;

  for (const Target &target : targets) {
    for (const std::string &dir : getBuildDirectories(target.table))
      dirs.insert(dir);
  }

  // A clean that is about to end can remove the directories before they are
  // locked. With the locks, all of them are created again.
  std::string lost;

  for (int attempt = 0; attempt < 10; ++attempt) {
    for (const std::string &dir : dirs) {
      if (!makeBuildDirectory(dir, error))
        return false;
    }

    if (attempt && lost.empty()) {
      for (const Target &target : targets) {
        if (!clearProductPath(target.table, error) ||
            (archives && !clearArchiveRoot(target.table, error)))
          return false;
      }

      return true;
    }

    lost.clear();

    for (const Target &target : targets) {
      const std::string objRoot = target.table.get("OBJROOT");

      if (!lock.lock(objRoot, error))
        return false;

      if (!objRoot.empty() && !lock.holds(objRoot))
        lost = objRoot;
    }
  }

  error = "unable to lock the build directory '" + lost +
          "': it is removed or replaced again and again";
  return false;
}

bool cleanBuild(const std::vector<Target> &targets,
                const std::vector<std::string> &referencedFiles,
                bool withScheme, std::string &error) {
  BuildLock lock;

  for (const Target &target : targets) {
    if (!lock.lock(target.table.get("OBJROOT"), error))
      return false;
  }

  // What the steps write, and the directories that they build into.
  std::set<std::string> written, files, ownDirs;

  for (const Target &target : targets) {
    for (const plan::Step &step : target.steps) {
      written.insert(step.outputs.begin(), step.outputs.end());

      if (writesFiles(step))
        files.insert(step.outputs.begin(), step.outputs.end());
    }

    for (const char *name : {"SYMROOT", "OBJROOT", "CONFIGURATION_BUILD_DIR",
                             "TARGET_BUILD_DIR"}) {
      if (std::string(name) == "TARGET_BUILD_DIR" &&
          target.table.isYes("DEPLOYMENT_LOCATION"))
        continue;

      const std::string dir = target.table.get(name);

      if (!dir.empty())
        ownDirs.insert(dir);
    }
  }

  Sources sources;

  // A project can list a file that a script generates.
  for (const std::string &path : referencedFiles) {
    if (!written.count(path))
      sources.add(path);
  }

  for (const Target &target : targets) {
    sources.add(target.table.get("SRCROOT"));
    sources.add(target.table.get("PROJECT_FILE_PATH"));

    // Inputs that no step makes, such as an Info.plist outside of SRCROOT.
    // Those in the build directories can be products of other builds.
    for (const plan::Step &step : target.steps) {
      for (const std::string &input : step.inputs) {
        const std::string path = input.empty() || input[0] == '/'
                                     ? input
                                     : util::joinPath(step.dir, input);
        bool own = written.count(path) != 0;

        for (const std::string &dir : ownDirs)
          own = own || plan::isIn(path, dir);

        if (!own)
          sources.add(path);
      }
    }
  }

  const auto hasSources = [&sources](const std::string &path) {
    const std::string real = util::getRealPath(path);
    return real == "/" || sources.has(real);
  };

  // Everything is checked before the first file is removed.
  std::set<std::string> buildDirs;
  std::map<std::string, std::string> unmarked; // real path -> the one given
  std::vector<std::string> paths;

  const auto notCreatedError = [](const std::string &dir) {
    return "unable to remove '" + dir + "': xc-project-build did not create "
           "this directory. If it only has old build products, delete it "
           "yourself";
  };

  for (const Target &target : targets) {
    const std::string objRoot = target.table.get("OBJROOT");

    for (const std::string &dir : getBuildDirectories(target.table)) {
      if (dir.empty() || !util::pathExists(dir))
        continue;

      // A build that started just now created it.
      if (dir == objRoot && !lock.holds(dir))
        continue;

      const std::string real = util::getRealPath(dir);

      if (!withScheme) {
        if (hasSources(dir)) {
          error = getSourcesError(dir);
          return false;
        }

        paths.push_back(real);
      }

      if (isMarkedBuildDirectory(dir)) {
        buildDirs.insert(real);
      } else if (withScheme) {
        // Only an error if something would be removed from it.
        unmarked[real] = dir;
      } else {
        error = notCreatedError(dir);
        return false;
      }
    }
  }

  // Of a Swift module, clean removes what a build of the target recorded and
  // no other target has. The name and the architectures can be earlier ones.
  std::set<std::string> moduleFiles;
  const auto isInBuildDir = [&buildDirs](const std::string &path) {
    const std::string real = util::getRealPath(util::getDirName(path));
    return std::any_of(
        buildDirs.begin(), buildDirs.end(),
        [&real](const std::string &dir) { return plan::isIn(real, dir); });
  };

  for (const Target &target : targets) {
    const settings::Table &table = target.table;

    if (!withScheme || !lock.holds(table.get("OBJROOT")))
      continue;

    const std::string key = getModuleKey(target);
    State state;
    state.load(State::getPath(table.get("OBJROOT")));

    for (const auto &output : state.getOutputs(key)) {
      const std::string &path = output.first;

      for (const char *name : {"BUILT_PRODUCTS_DIR", "OBJROOT"}) {
        if (isReallyIn(path, table.get(name)) && isInBuildDir(path) &&
            !state.isOutputOfOther(path, key) && !isRealDirectory(path) &&
            !sources.has(path))
          moduleFiles.insert(path);
      }
    }
  }

  for (const Target &target : targets) {
    // The build directories go as a whole.
    if (!withScheme)
      break;

    std::vector<std::string> outputs = {target.table.get("TARGET_TEMP_DIR")};

    const Outputs module = getModuleFiles(target);

    for (const plan::Step &step : target.steps) {
      // The products directory itself stays, as with Xcode.
      if (step.kind == "CreateBuildDirectory")
        continue;

      for (const std::string &path : step.outputs) {
        if (!module.count(path))
          outputs.push_back(path);
      }
    }

    for (const std::string &path : outputs) {
      const std::string name = util::getBaseName(path);

      if (name.empty() || name == "." || name == "..")
        continue;

      platform::FileInfo info;

      if (files.count(path) &&
          platform::getFileInfo(path, /*followLinks=*/false, info) &&
          info.type == platform::FILE_DIRECTORY)
        continue;

      // The output itself can be a link, which is not followed.
      const std::string real = util::joinPath(
          util::getRealPath(util::getDirName(path)), name);

      bool inBuildDir = false;

      for (const std::string &dir : buildDirs) {
        if (real == dir || !plan::isIn(real, dir))
          continue;

        if (sources.has(real)) {
          error = getSourcesError(path);
          return false;
        }

        paths.push_back(real);
        inBuildDir = true;
        break;
      }

      if (inBuildDir || !util::pathExists(real))
        continue;

      for (const auto &dir : unmarked) {
        if (real != dir.first && plan::isIn(real, dir.first)) {
          error = notCreatedError(dir.second);
          return false;
        }
      }
    }
  }

  const auto removeError = [](const std::string &path) {
    return "unable to remove '" + path +
           "': " + platform::getErrorMessage(errno);
  };

  for (const std::string &path : moduleFiles) {
    if (!platform::removeFile(path) && errno != ENOENT) {
      error = removeError(path);
      return false;
    }

    removeEmptyModule(path);
  }

  for (const std::string &path : paths) {
    if (!removeBuildTree(path)) {
      error = removeError(path);
      return false;
    }
  }

  // The outputs outside of the build directories are still there, so that
  // their steps run again only without a record.
  for (const Target &target : targets) {
    const std::string objRoot = target.table.get("OBJROOT");
    const std::string stateFile = State::getPath(objRoot);

    if (!lock.holds(objRoot) || !util::pathExists(stateFile))
      continue;

    State state;
    state.load(stateFile);

    for (const plan::Step &step : target.steps)
      state.erase(getKey(target, step));

    if (withScheme)
      state.setOutputs(getModuleKey(target), Outputs());

    if (!state.save(stateFile)) {
      error = "unable to write '" + stateFile +
              "', the state of the build: " + platform::getErrorMessage(errno);
      return false;
    }
  }

  return true;
}

} // namespace exec

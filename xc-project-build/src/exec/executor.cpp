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


#include "exec/executor.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/crypto/md5.h"
#include "exec/builtin.h"
#include "exec/state.h"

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

// The files after the colon of a .d file that the compiler wrote with
// -MMD: "dependencies: a.c \<newline> b.h". A backslash escapes a space in
// a name, "$$" is a dollar sign.
std::vector<std::string> readDependencyFile(const std::string &path) {
  std::vector<std::string> files;
  util::Bytes data;

  if (!util::readFile(path, data))
    return files;

  const std::string text = util::toString(data);
  size_t i = text.find(": ");

  if (i == std::string::npos)
    return files;

  std::string name;

  for (i += 2; i <= text.size(); ++i) {
    const char c = i < text.size() ? text[i] : '\n';

    if (c == '\\' && i + 1 < text.size() && text[i + 1] != '\n' &&
        text[i + 1] != '\r') {
      name += text[++i];
    } else if (c == '$' && i + 1 < text.size() && text[i + 1] == '$') {
      name += '$';
      ++i;
    } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
               c == '\\') {
      if (!name.empty())
        files.push_back(name);
      name.clear();
    } else {
      name += c;
    }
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

struct Node {
  Node() : target(0), step(nullptr), pending(0), state(WAITING), ran(false) {}

  enum State { WAITING, READY, RUNNING, DONE };

  size_t target;
  const plan::Step *step; // nullptr for the end of a target
  std::vector<size_t> dependents;
  size_t pending; // dependencies that have not finished
  State state;
  bool ran;
};

class Executor {
public:
  Executor(const std::vector<Target> &t, const Options &o, std::ostream &s)
      : targets(t), options(o), out(s), targetRan(t.size(), false),
        failed(false), checkedDsymutil(false), haveDsymutil(false) {}

  std::vector<std::string> run() {
    makeGraph();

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
          finish(index, /*ran=*/false, /*ok=*/true);
          continue;
        }

        if (isBuiltin(*node.step)) {
          prepareOutputs(*node.step);
          std::string error;
          const bool ok =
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
        prepareOutputs(*node.step);

        if (!start(*node.step, targets[node.target], entry.process, error)) {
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
      const bool ok = entry.process.exitCode == 0;

      if (!ok && output.empty())
        output = "error: the command failed with exit code " +
                 std::to_string(entry.process.exitCode) + "\n";

      print(nodes[entry.node], output);
      finish(entry.node, /*ran=*/true, ok);
    }

    for (auto &entry : states)
      entry.second.save(State::getPath(entry.first));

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
  std::set<size_t> ready;
  std::vector<bool> targetRan;
  std::vector<std::string> failures;
  bool failed;
  std::map<std::string, State> states; // by OBJROOT
  std::map<size_t, std::string> settingsDigests;
  bool checkedDsymutil;
  bool haveDsymutil;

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

        for (const std::string &path : step.outputs) {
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

        for (const std::string &input : step.inputs) {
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

  std::string getKey(const Node &node) const {
    const Target &target = targets[node.target];
    return digest({node.step->global ? std::string() : target.projectName,
                   node.step->global ? std::string() : target.name,
                   node.step->kind, node.step->title});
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

  std::string getSignature(const Node &node) {
    const plan::Step &step = *node.step;
    std::vector<std::string> parts = {step.kind, step.title, step.dir,
                                      step.content};
    // Colors do not change what a step makes, so that a build on a
    // terminal and one into a pipe do not run each other's steps again.
    for (const std::string &arg : step.command) {
      if (arg != "-fcolor-diagnostics" && arg != "-fno-color-diagnostics")
        parts.push_back(arg);
    }

    parts.insert(parts.end(), step.environment.begin(),
                 step.environment.end());

    // These steps read the build settings themselves.
    if (step.kind == "PhaseScriptExecution" ||
        step.kind == "ProcessInfoPlistFile")
      parts.push_back(getSettingsDigest(node.target));

    return digest(parts);
  }

  // The modification times of the inputs and of the headers of the .d
  // file. A missing input counts as such, so that it can appear later.
  static std::string getInputs(const plan::Step &step) {
    std::vector<std::string> paths = step.inputs;

    if (!step.dependencyFile.empty()) {
      const std::vector<std::string> headers =
          readDependencyFile(step.dependencyFile);
      paths.insert(paths.end(), headers.begin(), headers.end());
    }

    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
    std::vector<std::string> parts;

    for (const std::string &path : paths) {
      int64_t time = 0;
      parts.push_back(path);
      parts.push_back(util::getModificationTime(path, time)
                          ? std::to_string(time)
                          : "-");
    }

    return digest(parts);
  }

  State &getState(const Node &node) {
    const std::string objRoot = targets[node.target].table.get("OBJROOT");
    auto found = states.find(objRoot);

    if (found != states.end())
      return found->second;

    State &state = states[objRoot];
    state.load(State::getPath(objRoot));
    return state;
  }

  bool needsToRun(const Node &node) {
    const plan::Step &step = *node.step;
    Record record;

    if (step.always || !getState(node).find(getKey(node), record) ||
        record.signature != getSignature(node))
      return true;

    for (const std::string &path : step.outputs) {
      if (!util::pathExists(path))
        return true;
    }

    if (step.afterChanges && targetRan[node.target])
      return true;

    return record.inputs != getInputs(step);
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

  // The directories of the outputs, which Xcode creates before a step.
  static void prepareOutputs(const plan::Step &step) {
    for (const std::string &path : step.outputs)
      util::makeDirectories(util::getDirName(path));
  }

  bool start(const plan::Step &step, const Target &target,
             platform::Process &process, std::string &error) {
    std::vector<std::string> command = step.command;
    std::vector<std::string> environment;

    if (command[0] == "codesign")
      command[0] = options.codesign;

    // A script sees the build settings, as in Xcode, but keeps the PATH of
    // this process, where the tools of OSXCross are.
    if (step.kind == "PhaseScriptExecution") {
      for (const std::string &name : target.table.getNames()) {
        if (name != "PATH")
          environment.push_back(name + "=" + target.table.get(name));
      }

      environment.insert(environment.end(), step.environment.begin(),
                         step.environment.end());
    }

    if (platform::startProcess(command, step.dir, environment, process, error))
      return true;

    if (step.command[0] == "codesign")
      error += "; set CODESIGN to the codesign of OSXCross, or "
               "CODE_SIGNING_ALLOWED=NO";

    return false;
  }

  std::string getLine(const Node &node) const {
    const Target &target = targets[node.target];
    std::string line = node.step->kind + " " + node.step->title;

    if (!node.step->global)
      line += " (in target '" + target.name + "' from project '" +
              target.projectName + "')";

    return line;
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

    out << text << "\n" << std::flush;
  }

  // Signing changes the binary that earlier steps of the target read,
  // such as GenerateDSYMFile. Their records take the signed file, as
  // otherwise each build would make the dSYM file and sign again.
  void updateInputs(size_t index) {
    State &state = getState(nodes[index]);

    for (size_t i = index; i-- > 0 && nodes[i].target == nodes[index].target;) {
      Record record;

      if (nodes[i].step && state.find(getKey(nodes[i]), record)) {
        record.inputs = getInputs(*nodes[i].step);
        state.set(getKey(nodes[i]), record);
      }
    }
  }

  void finish(size_t index, bool ran, bool ok) {
    Node &node = nodes[index];
    node.state = Node::DONE;
    node.ran = ran;

    if (ran && node.step) {
      // A script without outputs runs in every build; Xcode does not sign
      // the product again for it.
      if (!node.step->always || !node.step->outputs.empty())
        targetRan[node.target] = true;

      State &state = getState(node);

      if (ok) {
        Record record;
        record.signature = getSignature(node);
        record.inputs = getInputs(*node.step);
        state.set(getKey(node), record);
      } else {
        state.erase(getKey(node));
      }

      if (ok && node.step->afterChanges)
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

} // unnamed namespace

std::vector<std::string> runBuild(const std::vector<Target> &targets,
                                  const Options &options, std::ostream &out) {
  return Executor(targets, options, out).run();
}

bool cleanBuild(const std::vector<Target> &targets, bool buildDirectories,
                std::string &error) {
  for (const Target &target : targets) {
    std::vector<std::string> paths = {target.table.get("TARGET_TEMP_DIR")};

    if (buildDirectories) {
      paths.push_back(target.table.get("SYMROOT"));
      paths.push_back(target.table.get("OBJROOT"));
    }

    for (const plan::Step &step : target.steps) {
      // The products directory itself stays, as with Xcode.
      if (step.kind != "CreateBuildDirectory")
        paths.insert(paths.end(), step.outputs.begin(), step.outputs.end());
    }

    for (const std::string &path : paths) {
      if (!path.empty() && !util::removeTree(path)) {
        error = "unable to remove '" + path + "'";
        return false;
      }
    }
  }

  return true;
}

} // namespace exec

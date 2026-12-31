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


#include "program/xc-project-build.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "build/defaults.h"
#include "build/install.h"
#include "build/settings.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "package/manifest-sandbox.h"
#include "package/packages.h"
#include "exec/archive.h"
#include "exec/executor.h"
#include "exec/install-source.h"
#include "exec/script-tools.h"
#include "exporting/export.h"
#include "graph/graph.h"
#include "graph/header-maps.h"
#include "plan/external-tools.h"
#include "plan/legacy.h"
#include "plan/plan.h"
#include "plan/program.h"
#include "program/compile-commands.h"
#include "program/info.h"
#include "program/list.h"
#include "program/xctestrun.h"
#include "program/options.h"
#include "program/scheme-actions.h"
#include "program/selection.h"
#include "program/show-settings.h"
#include "program/swift-check.h"
#include "project/container.h"
#include "sdk/sdk.h"
#include "signing/identity.h"
#include "signing/provider.h"
#include "xcframework/create.h"

namespace program {
namespace {

// The name of the link that the build installs next to the program, for
// projects and scripts that call Apple's program.
const char *const LinkName = "xcodebuild";
const char *const ProgramName = "xc-project-build";

// The name for messages of our own. Run through the link, they stay as
// those of a program of that name. Messages that imitate Apple's always say
// "xcodebuild".
const char *getOwnName(const std::string &argv0) {
  return util::getBaseName(argv0) == LinkName ? LinkName : ProgramName;
}

void printError(const std::string &message) {
  std::cerr << "xcodebuild: error: " << message << std::endl;
}

// The forms of the command line that xc-project-build supports.
void printUsage(std::ostream &out, const std::string &name) {
  // The continuation lines start below the first option.
  const std::string indent(std::string("Usage: ").size() + name.size() + 1,
                           ' ');
  out << "Usage: " << name
      << " [-project <projectname>] "
         "[[-target <targetname>]...|-alltargets]\n"
      << indent
      << "[<option>]... [<buildsetting>=<value>]... "
         "[<buildaction>]...\n"
      << "       " << name
      << " [-project <projectname>] -scheme <schemeName>\n"
      << indent
      << "[-derivedDataPath <path>] [<option>]... "
         "[<buildsetting>=<value>]...\n"
      << indent << "[<buildaction>]...\n"
      << "       " << name
      << " -workspace <workspacename> -scheme <schemeName>\n"
      << indent
      << "[-derivedDataPath <path>] [<option>]... "
         "[<buildsetting>=<value>]...\n"
      << indent << "[<buildaction>]...\n"
      << "       " << name
      << " -list [[-project <projectname>]|"
         "[-workspace <workspacename>]] [-json]\n"
      << "       " << name
      << " -version [-sdk [<sdkname>|<sdkpath>]] [<infoitem>]...\n"
      << "       " << name << " -showsdks [-json]\n"
      << "       " << name
      << " -create-xcframework (-framework <path> | -library <path> "
         "[-headers <path>])... -output <path>\n";
}

// The full help: the usage and the options.
void printHelp(std::ostream &out, const std::string &name) {
  printUsage(out, name);
  out << "\nBuild actions: build (default), build-for-testing, analyze,\n"
         "clean, install, installhdrs, installsrc, archive\n"
         "\nOptions:\n"
         "  -configuration <name>      build this configuration\n"
         "  -sdk <sdkname>|<sdkpath>   build with this SDK\n"
         "  -arch <architecture>       build this architecture; may be "
         "repeated\n"
         "  -destination <specifier>   generic/platform=<platform> or\n"
         "                             platform=<platform>[,arch=<arch>]\n"
         "                             [,variant=Mac Catalyst]\n"
         "  -xcconfig <file>           more build settings\n"
         "  -resolvePackageDependencies\n"
         "                             resolve the Swift packages\n"
         "  -clonedSourcePackagesDirPath <path>\n"
         "                             where the Swift packages are checked "
         "out\n"
         "  -disableAutomaticPackageResolution\n"
         "                             use the versions of Package.resolved\n"
         "  -skipPackageUpdates        do not fetch the repositories again\n"
         "  -IDEPackageSupportDisableManifestSandbox=YES\n"
         "                             run Package.swift without a sandbox\n"
         "  -archivePath <path>        where archive writes the archive\n"
         "  -exportArchive             sign the app of -archivePath again\n"
         "                             for distribution, with\n"
         "                             -exportOptionsPlist <file> and\n"
         "                             -exportPath <directory>\n"
         "  -enableAddressSanitizer YES|NO\n"
         "  -enableThreadSanitizer YES|NO\n"
         "  -enableUndefinedBehaviorSanitizer YES|NO\n"
         "                             build with that sanitizer\n"
         "  -compileCommands <file>    also write compile_commands.json\n"
         "  -provisioningProfilePath <path>\n"
         "                             a provisioning profile or a directory\n"
         "                             of them to search (extension)\n"
         "  -jobs <number>             commands that run at the same "
         "time\n"
         "  -quiet                     print only warnings and errors\n"
         "  -showBuildTimingSummary    with a scheme, print the run times\n"
         "  -dry-run, -n               print the steps without running "
         "them\n"
         "  -showBuildSettings [-json] print the build settings\n"
         "  -showdestinations          list the destinations of a scheme\n"
         "  -showTestPlans [-json]     list the test plans of a scheme\n"
         "  -showsdks [-json]          list the SDKs\n"
         "  -version [-sdk ...]        print the Xcode or SDK versions\n"
         "  -license check|accept      succeed; there is no license here\n"
         "  -usage, -help              print the usage, or this help\n"
         "  --version                  print the commit and build date\n"
         "                             of this program\n";
}

std::string getCurrentDir() {
  std::vector<char> buffer(4096);

  while (!getcwd(buffer.data(), buffer.size())) {
    if (buffer.size() > (1u << 20))
      return ".";
    buffer.resize(buffer.size() * 2);
  }

  return platform::normalizePath(buffer.data());
}

// The real path of the program at path. If that is the link, its name is
// kept and only the directory is that of the program.
std::string resolveProgramPath(const std::string &path) {
  const std::string real = util::getRealPath(path);

  if (util::getBaseName(path) != LinkName ||
      util::getBaseName(real) != ProgramName)
    return real;

  return util::joinPath(util::getDirName(real), LinkName);
}

// The absolute path of the program, as Apple's xcodebuild shows its own.
std::string getProgramPath(const std::string &argv0) {
  if (argv0.find('/') != std::string::npos)
    return resolveProgramPath(argv0);

  const std::string found = plan::findInPath(argv0);
  return found.empty() ? argv0 : resolveProgramPath(found);
}

// An argument as the invocation line shows it: in double quotes, with a
// backslash before '"' and '\', if it is empty or has a space, tab, quote or
// backslash. Not the quoting of the build log (plan::quotePlanArgument).
std::string quoteInvocationArgument(const std::string &arg) {
  if (!arg.empty() && arg.find_first_of(" \t\"'\\") == std::string::npos)
    return arg;

  std::string out = "\"";

  for (char c : arg) {
    if (c == '"' || c == '\\')
      out += '\\';
    out += c;
  }

  return out + "\"";
}

std::string formatInvocation(int argc, char **argv) {
  std::string out = "Command line invocation:\n    " +
                    quoteInvocationArgument(getProgramPath(argv[0]));

  for (int i = 1; i < argc; ++i)
    out += " " + quoteInvocationArgument(argv[i]);

  return out + "\n\n";
}

// False for a name that no platform has. The SDK of a platform that this
// host does not have is accepted: its settings come out without the SDK.
bool isKnownSDK(const std::string &nameOrPath) {
  return nameOrPath.find('/') != std::string::npos ||
         sdk::findPlatform(sdk::getPlatformName(nameOrPath));
}

// The project or workspace of the options, or the one in the current
// directory, as an absolute path.
bool getContainerPath(const Options &options, std::string &path,
                      std::string &error, bool &ambiguous) {
  const std::string &given =
      !options.project.empty() ? options.project : options.workspace;
  const std::string cwd = getCurrentDir();

  ambiguous = false;

  // A build names only projects in its message about an empty directory.
  // Without -scheme, it ignores a workspace (measured with a directory
  // that has only a workspace).
  if (given.empty()) {
    const bool build = !options.list && !options.showBuildSettings;
    return project::findContainer(cwd, path, error, build, &ambiguous,
                                  build && options.scheme.empty());
  }

  path = platform::isAbsolutePath(given) ? given : util::joinPath(cwd, given);

  if (!util::isDirectory(path)) {
    error = "'" + given + "' does not exist.";
    return false;
  }

  return true;
}

// True if a target of the scheme can be built for macOS or for the
// platform of an SDK that xcrun found.
bool hasDestination(const std::vector<build::TargetSettings> &results) {
  for (const build::TargetSettings &result : results) {
    if (result.haveSDK)
      return true;

    for (const std::string &platform :
         settings::splitList(result.table.get("SUPPORTED_PLATFORMS"))) {
      if (platform == "macosx")
        return true;
    }
  }

  return false;
}

// Apple's xcodebuild on a Mac without the platform of the scheme has no
// destination to build for. Here a platform is there if its SDK is. False
// after printing the error (exit code 64 for -showBuildSettings, 70 for a
// build).
bool checkDestination(const Selection &selection) {
  if (!selection.scheme || selection.targets.empty())
    return true;

  std::vector<build::TargetSettings> results(selection.targets.size());

  for (size_t i = 0; i < selection.targets.size(); ++i) {
    std::string error;

    if (!build::makeSettings(*selection.targets[i].project,
                             *selection.targets[i].target, selection.request,
                             results[i], error))
      return true;
  }

  return hasDestination(results);
}

std::string getNoDestinationMessage(const Selection &selection) {
  return "Found no destinations for the scheme '" + selection.scheme->name +
         "' and action " + selection.request.action + ".";
}

// The block of the -xcconfig file for -showBuildSettings: its settings
// sorted by name. Apple's xcodebuild leaves the block out and prints a
// message if a line of the file is not an assignment (measured with
// xcconfig-p-hash); the other lines still apply.
std::string getConfigurationFileBlock(const Options &options,
                                      const Selection &selection) {
  settings::XCConfig xcconfig;
  std::string error;

  if (selection.request.xcconfig.empty() || selection.targets.empty() ||
      !settings::readXCConfig(selection.request.xcconfig,
                              selection.targets[0].project->sourceRoot(),
                              xcconfig, error))
    return std::string();

  if (!xcconfig.invalidLines.empty()) {
    std::cerr << "Ignoring configuration file '" << options.xcconfig
              << "' because it could not be loaded.\n\tReason: File could "
                 "not be parsed due to an error: String '"
              << xcconfig.invalidLines[0]
              << "' isn't a valid build setting assignment\n";
    return std::string();
  }

  return formatConfigurationFile(options.xcconfig, xcconfig);
}

// Apple's xcodebuild fails a build whose -xcconfig file it cannot read; it
// ignores such a file for -showBuildSettings and -list.
bool checkXCConfig(const std::string &xcconfig,
                   const project::Container &container) {
  if (xcconfig.empty() || util::isRegularFile(xcconfig))
    return true;

  const std::string path =
      xcconfig[0] == '/' ? xcconfig : util::joinPath(getCurrentDir(), xcconfig);
  const std::string message = "error: Unable to open file '" + path +
                              "' referenced by xcodebuild -xcconfig flag or "
                              "OverridingXCConfigPath user default.";
  std::cout << container.path << ":1:1: " << message << "\n"
            << message << std::endl;
  std::cerr << "** BUILD FAILED **\n\n" << std::flush;
  return false;
}

int showBuildSettings(const Options &options, const Selection &selection) {
  // The tables are kept in a list, so that the blocks can point to them.
  std::vector<build::TargetSettings> results(selection.targets.size());
  std::vector<SettingsBlock> blocks;

  for (size_t i = 0; i < selection.targets.size(); ++i) {
    std::string error;

    if (!build::makeSettings(*selection.targets[i].project,
                             *selection.targets[i].target, selection.request,
                             results[i], error)) {
      printError(error);
      return FAILED;
    }

    build::resolveBuildPaths(results[i].table);
    SettingsBlock block;
    block.action = selection.request.action;
    block.target = selection.targets[i].target->name;
    block.table = &results[i].table;
    blocks.push_back(block);
  }

  // The settings of the command line come before the error (measured with
  // -sdk iphoneos).
  if (!options.json)
    std::cout << formatCommandLineSettings(selection.commandLineSettings)
              << std::flush;

  if (selection.scheme && !blocks.empty() && !hasDestination(results)) {
    printError("Could not configure request to show build settings: " +
               getNoDestinationMessage(selection));
    return USAGE_ERROR;
  }

  if (options.json) {
    std::cout << formatBuildSettingsJSON(blocks);
    return SUCCEEDED;
  }

  std::cout << getConfigurationFileBlock(options, selection)
            << formatBuildSettings(blocks);
  return SUCCEEDED;
}

// A header or module map in the products has one source. Targets for other
// platforms often have products of the same name, so the one that is built
// takes the place of those that are not.
void preferBuiltHeaders(const std::set<std::string> &built,
                        std::map<std::string, graph::TargetProduct> &products) {
  std::set<std::string> paths;

  for (const auto &product : products) {
    if (built.count(product.first)) {
      for (const auto &header : product.second.productHeaders)
        paths.insert(header.first);
    }
  }

  for (auto &product : products) {
    if (built.count(product.first))
      continue;

    auto &headers = product.second.productHeaders;
    headers.erase(std::remove_if(headers.begin(), headers.end(),
                                 [&paths](const std::pair<std::string,
                                                          std::string> &each) {
                                   return paths.count(each.first) != 0;
                                 }),
                  headers.end());
  }
}

// The products of the targets of a project, for its header maps and the
// overlay of its product headers. built has the IDs of the targets that the
// build has.
std::map<std::string, graph::TargetProduct>
getProducts(const project::Project &project, const build::Request &request,
            const std::set<std::string> &built) {
  std::map<std::string, graph::TargetProduct> products;

  for (const project::Target *target : project.getTargets()) {
    build::TargetSettings settings;
    std::string error;
    graph::TargetProduct &product = products[target->id];
    product.productName = target->name;
    product.framework =
        target->productType.find("framework") != std::string::npos;

    if (!build::makeSettings(project, *target, request, settings, error))
      continue;

    product.productName = settings.table.get("PRODUCT_NAME");
    product.reference = target->productReference;

    if (!product.reference.empty())
      product.productPath = build::getProductPath(settings.table);

    product.definesModule = settings.table.isYes("DEFINES_MODULE");
    product.productHeaders =
        plan::getProductHeaders(project, *target, settings.table);
  }

  preferBuiltHeaders(built, products);
  return products;
}

// Whether the target itself has SDKROOT = auto, which the SDKROOT of the
// destination in the request hides.
bool hasAutoSDK(const graph::Node &node, const build::Request &request) {
  build::Request own = request;
  own.macSDK.clear();
  own.companionSDK.clear();
  own.overrides.erase(
      std::remove_if(own.overrides.begin(), own.overrides.end(),
                     [](const std::pair<std::string, std::string> &setting) {
                       return setting.first == "SDKROOT";
                     }),
      own.overrides.end());

  build::TargetSettings settings;
  std::string error;

  return build::makeSettings(*node.project, *node.target, own, settings,
                             error) &&
         settings.table.get("SDKROOT") == "auto";
}

// A library cannot be linked by targets for watchOS and by targets for another
// platform at once: there is one build of each target, where Xcode makes one
// for each platform. False after printing an error.
bool checkWatchLibrary(const graph::Node &node, const std::string &platform,
                       const std::map<std::string, std::string> &clients) {
  const std::string &type = node.target->productType;

  if (!util::startsWith(type, "com.apple.product-type.library.") &&
      !util::startsWith(type, "com.apple.product-type.framework"))
    return true;

  for (const auto &client : clients) {
    if (util::startsWith(client.first, "watch") ==
        util::startsWith(platform, "watch"))
      continue;

    printError("target '" + node.target->name + "' is built for " + platform +
               " and cannot be used by the targets for " + client.first +
               " that depend on it. A target is built for one platform only; "
               "use a separate library target for each platform.");
    return false;
  }

  return true;
}

// The request and the settings of each node of the graph. A dependency with
// ALLOW_TARGET_PLATFORM_SPECIALIZATION = YES or SDKROOT = auto is built for
// the platform of the targets that depend on it if it supports that platform
// (measured with Xcode 27.3 for auto). Targets that depend on it from several
// platforms would need several builds of it; it keeps its own platform
// then. False after printing an error.
bool makeNodeSettings(const graph::Graph &targetGraph,
                      const build::Request &request,
                      std::vector<build::Request> &nodeRequests,
                      std::vector<build::TargetSettings> &nodeSettings) {
  nodeRequests.assign(targetGraph.nodes.size(), request);
  nodeSettings.assign(targetGraph.nodes.size(), build::TargetSettings());

  // The SDKs of the platforms that the targets depending on a node use.
  std::vector<std::map<std::string, std::string>> clientSDKs(
      targetGraph.nodes.size());

  // Every target before its dependencies.
  for (auto it = targetGraph.order.rbegin(); it != targetGraph.order.rend();
       ++it) {
    const graph::Node &node = targetGraph.nodes[*it];
    build::TargetSettings &settings = nodeSettings[*it];
    std::string error;

    if (!build::makeSettings(*node.project, *node.target, nodeRequests[*it],
                             settings, error)) {
      printError(error);
      return false;
    }

    const std::map<std::string, std::string> &clients = clientSDKs[*it];
    const std::string platform = settings.table.get("PLATFORM_NAME");

    bool specialize = false;

    if (clients.size() == 1 && clients.begin()->first != platform &&
        (settings.table.get("ALLOW_TARGET_PLATFORM_SPECIALIZATION") ==
             "YES" ||
         hasAutoSDK(node, request))) {
      for (const std::string &each : settings::splitList(
               settings.table.get("SUPPORTED_PLATFORMS")))
        specialize |= each == clients.begin()->first;
    }

    if (specialize) {
      nodeRequests[*it].overrides.push_back(
          std::make_pair("SDKROOT", clients.begin()->second));
      settings = build::TargetSettings();

      if (!build::makeSettings(*node.project, *node.target,
                               nodeRequests[*it], settings, error)) {
        printError(error);
        return false;
      }
    }

    if (!checkWatchLibrary(node, settings.table.get("PLATFORM_NAME"), clients))
      return false;

    for (size_t dependency : node.dependencies)
      clientSDKs[dependency][settings.table.get("PLATFORM_NAME")] =
          settings.haveSDK ? settings.sdk.canonicalName
                           : settings.table.get("PLATFORM_NAME");
  }

  return true;
}

// A target that builds into the bundle of a dependency (a test bundle into
// the PlugIns folder of its host app) signs that bundle again, because the
// signature of the host seals what is inside.
void addHostSigning(const std::vector<exec::Target> &targets,
                    const std::vector<size_t> &dependencies,
                    const std::map<size_t, size_t> &positions,
                    exec::Target &target) {
  const std::string dir = target.table.get("TARGET_BUILD_DIR");

  for (size_t dependency : dependencies) {
    const exec::Target &host = targets[positions.at(dependency)];
    const std::string name = host.table.get("WRAPPER_NAME");

    if (name.empty() ||
        !util::startsWith(dir, util::joinPath(
                                   host.table.get("TARGET_BUILD_DIR"), name) +
                                   "/"))
      continue;

    const std::string bundle = host.table.get("CODESIGNING_FOLDER_PATH");

    for (const plan::Step &step : host.steps) {
      if (step.kind == "CodeSign" && step.command.back() == bundle)
        target.steps.push_back(step);
    }
  }
}

// ACTION as the scripts of a build see it (measured with Xcode 27.3).
// -showBuildSettings shows the action itself.
std::string getScriptAction(const std::string &action) {
  return action == "archive"   ? "install"
         : action == "analyze" || action == "build-for-testing" ? "build"
                               : action;
}

// Xcode stops with an error for a deployment target outside of the range of
// the SDK. A target below the range is only a warning here, since many
// projects still ask for old versions.
void checkDeploymentTarget(const build::TargetSettings &settings,
                           const project::Project &project,
                           exec::Target &target) {
  const sdk::SDK &sdk = settings.sdk;
  const std::string name =
      settings.table.get("DEPLOYMENT_TARGET_SETTING_NAME");

  if (!settings.haveSDK || name != sdk.platform->deploymentSetting ||
      sdk.minimumDeploymentTarget.empty() ||
      sdk.maximumDeploymentTarget.empty())
    return;

  const std::string value = settings.table.get(name);
  const auto number = [](const std::string &version) {
    return std::strtol(sdk::formatVersionNumber(version, 3).c_str(), nullptr,
                       10);
  };

  if (value.empty() || number(value) >= number(sdk.minimumDeploymentTarget))
    return;

  // Xcode writes the maximum "27.3.99" as "27.3.x".
  std::string maximum = sdk.maximumDeploymentTarget;

  if (util::endsWith(maximum, ".99"))
    maximum.replace(maximum.size() - 2, 2, "x");

  target.warnings.push_back(
      project.path + ": warning: The " + sdk.platform->displayName +
      " deployment target '" + name + "' is set to " + value +
      ", but the range of supported deployment target versions is " +
      sdk.minimumDeploymentTarget + " to " + maximum + ". (in target '" +
      target.name + "' from project '" + target.projectName + "')");
}

// The targets that the target depends on, also through others.
std::vector<size_t> getAllDependencies(const graph::Graph &targetGraph,
                                       size_t target) {
  std::vector<size_t> dependencies = targetGraph.nodes[target].dependencies;

  for (size_t i = 0; i < dependencies.size(); ++i) {
    for (size_t other : targetGraph.nodes[dependencies[i]].dependencies) {
      if (std::find(dependencies.begin(), dependencies.end(), other) ==
          dependencies.end())
        dependencies.push_back(other);
    }
  }

  return dependencies;
}

// Adds the files that the product of a target can be linked by, with the
// architectures of the Swift objects that its steps make for others.
void addProducts(const settings::Table &table,
                 const std::vector<plan::Step> &steps,
                 plan::BuildContext::Products &products) {
  const std::string executable = table.get("EXECUTABLE_PATH");

  if (executable.empty())
    return;

  std::set<std::string> archs;

  for (const plan::Step &step : steps) {
    if (!step.swiftLibraryArch.empty())
      archs.insert(step.swiftLibraryArch);
  }

  for (const char *setting : {"BUILT_PRODUCTS_DIR", "TARGET_BUILD_DIR"}) {
    const std::string dir = table.get(setting);
    products[util::joinPath(dir, executable)].insert(archs.begin(),
                                                     archs.end());

    // A framework is linked through the link at its top.
    if (!table.get("WRAPPER_NAME").empty())
      products[util::joinPath(util::joinPath(dir, table.get("WRAPPER_NAME")),
                              table.get("EXECUTABLE_NAME"))]
          .insert(archs.begin(), archs.end());
  }
}

// The targets to build with their dependencies, in build order, with
// their settings and steps. Prints warnings; false after printing an
// error.
// Adds the paths of the product of a target that embeds a provisioning
// profile.
void addProvisioned(const settings::Table &table,
                    const std::vector<plan::Step> &steps,
                    std::map<std::string, plan::BuildContext::Provisioned>
                        &provisioned) {
  plan::BuildContext::Provisioned signer;
  signer.team = table.get("DEVELOPMENT_TEAM");

  if (signer.team.empty())
    signer.team = signing::getSpecifierTeam(
        table.get("PROVISIONING_PROFILE_SPECIFIER"));

  // The product is signed last.
  for (const plan::Step &step : steps) {
    if (step.kind == "CodeSign")
      signer.fingerprint = step.toolIdentity;
  }

  for (const plan::Step &step : steps) {
    if (step.kind != "ProcessProductPackaging" || step.outputs.empty())
      continue;

    const std::string name = util::getBaseName(step.outputs.front());

    if (name != "embedded.mobileprovision" &&
        name != "embedded.provisionprofile")
      continue;

    provisioned[table.get("CODESIGNING_FOLDER_PATH")] = signer;
    provisioned[build::getProductPath(table)] = signer;
    provisioned[util::joinPath(table.get("BUILT_PRODUCTS_DIR"),
                               table.get("FULL_PRODUCT_NAME"))] = signer;
  }
}

// The provisioning profiles of a run.
signing::Provider makeProvider(const Options &options, bool identities) {
  signing::Provider provider(
      signing::getNamedProfilePaths(options.provisioningProfilePaths),
      signing::getProfileTrust(), static_cast<int64_t>(time(nullptr)),
      identities);

  static const std::map<std::string, std::string> Platforms = {
      {"iOS", "iphoneos"},       {"watchOS", "watchos"},
      {"tvOS", "appletvos"},     {"macOS", "macosx"},
      {"visionOS", "xros"},
  };

  for (const std::string &destination : options.destinations) {
    std::istringstream keys(destination);
    signing::Provider::Destination device;
    std::string platform;

    for (std::string key; std::getline(keys, key, ',');) {
      if (util::startsWith(key, "id="))
        device.id = key.substr(3);
      else if (util::startsWith(key, "platform="))
        platform = key.substr(9);
    }

    const auto found = Platforms.find(platform);

    // A simulator needs no profile, and neither does an unknown platform.
    if (device.id.empty() || (!platform.empty() && found == Platforms.end()))
      continue;

    if (found != Platforms.end())
      device.sdkPlatform = found->second;

    provider.destinations.push_back(device);
  }

  return provider;
}

bool makeTargets(const project::Container &container,
                 const Selection &selection, int jobs,
                 signing::Provider &provider,
                 plan::ExternalTools &external,
                 const plan::ScriptTools &scriptTools, bool queryTools,
                 std::vector<exec::Target> &targets) {
  std::vector<graph::Root> roots;

  for (const SelectedTarget &selected : selection.targets)
    roots.push_back({selected.project, selected.target});

  build::Request request = selection.request;
  request.action = getScriptAction(request.action);
  // The requests of targets that are built for another platform than their
  // own, as far as known.
  std::map<const project::Target *, build::Request> targetRequests;
  const auto getRequest =
      [&request, &targetRequests](
          const project::Target &target) -> const build::Request & {
    const auto it = targetRequests.find(&target);
    return it == targetRequests.end() ? request : it->second;
  };
  graph::Graph targetGraph;
  std::string error;
  const bool implicit =
      selection.scheme && selection.scheme->buildImplicitDependencies;

  // Whether the platform filters of a dependency have the platform of the
  // target that depends.
  const auto applies = [&getRequest](
                           const project::Project &project,
                           const project::Target &target,
                           const project::TargetDependency &dependency) {
    build::TargetSettings settings;
    std::string ignored;

    if (!build::makeSettings(project, target, getRequest(target), settings,
                             ignored))
      return true;

    const sdk::Platform *platform = build::getPlatform(settings.table);
    const std::vector<std::string> &filters = dependency.platformFilters;
    return !platform || std::find(filters.begin(), filters.end(),
                                  platform->platformFilter) != filters.end();
  };

  std::vector<build::Request> nodeRequests;
  std::vector<build::TargetSettings> nodeSettings;
  bool acyclic;

  // The platform filters of dependencies count for the platform that a target
  // is built for, which follows from the targets that depend on it (measured
  // with Xcode 27.3). The graph is made again while a platform changes; each
  // round settles the targets one dependency further down.
  for (size_t round = 0;; ++round) {
    acyclic = graph::buildGraph(roots, container.projects, implicit,
                                targetGraph, error, applies);

    if (!makeNodeSettings(targetGraph, request, nodeRequests, nodeSettings))
      return false;

    bool changed = false;

    for (size_t i = 0; i < targetGraph.nodes.size(); ++i) {
      const project::Target &target = *targetGraph.nodes[i].target;

      if (getRequest(target).overrides != nodeRequests[i].overrides) {
        targetRequests[&target] = nodeRequests[i];
        changed = true;
      }
    }

    if (!changed || round == targetGraph.nodes.size())
      break;
  }

  if (!acyclic) {
    printError(error);
    return false;
  }

  for (const std::string &warning : targetGraph.warnings)
    std::cerr << "xcodebuild: warning: " << warning << std::endl;

  for (build::TargetSettings &settings : nodeSettings)
    build::resolveBuildPaths(settings.table);

  // The products of a project for each platform that its targets are
  // built for.
  std::map<std::pair<const project::Project *, std::string>,
           std::map<std::string, graph::TargetProduct>>
      products;
  std::set<std::string> globalSteps;
  std::map<size_t, size_t> positions; // graph node -> index in targets
  plan::BuildContext context;
  context.jobs = jobs;
  context.signing = &provider;
  context.external = &external;
  context.scriptTools = scriptTools;
  context.queryTools = queryTools;
  context.moduleInBuild = std::any_of(
      nodeSettings.begin(), nodeSettings.end(),
      [](const build::TargetSettings &settings) {
        return settings.table.isYes("DEFINES_MODULE");
      });

  for (size_t index : targetGraph.order) {
    const graph::Node &node = targetGraph.nodes[index];
    const build::TargetSettings &settings = nodeSettings[index];

    for (const std::string &warning : settings.warnings)
      std::cerr << "xcodebuild: warning: " << warning << std::endl;

    // Mac Catalyst and macOS share the SDK, not the build directory.
    const auto key = std::make_pair(
        node.project, settings.table.get("SDKROOT") +
                          settings.table.get("EFFECTIVE_PLATFORM_NAME"));

    if (!products.count(key)) {
      std::set<std::string> built;

      for (const graph::Node &other : targetGraph.nodes) {
        if (other.project == node.project)
          built.insert(other.target->id);
      }

      products[key] =
          getProducts(*node.project, nodeRequests[index], built);
    }

    exec::Target target;
    target.name = node.target->name;
    target.projectName = node.project->name;
    target.table = settings.table;

    for (size_t dependency : node.dependencies)
      target.dependencies.push_back(positions[dependency]);

    std::map<const project::Target *, plan::BuildContext::ForeignProduct>
        foreign;
    context.moduleDirs.clear();
    context.products.clear();
    context.provisioned.clear();

    for (size_t dependency : getAllDependencies(targetGraph, index)) {
      const graph::Node &other = targetGraph.nodes[dependency];
      const settings::Table &table = nodeSettings[dependency].table;
      const std::string dir = table.get("BUILT_PRODUCTS_DIR");
      std::vector<std::string> &dirs = context.moduleDirs;

      if (!dir.empty() && dir != settings.table.get("BUILT_PRODUCTS_DIR") &&
          std::find(dirs.begin(), dirs.end(), dir) == dirs.end())
        dirs.push_back(dir);

      addProducts(table, targets[positions[dependency]].steps,
                  context.products);
      addProvisioned(table, targets[positions[dependency]].steps,
                     context.provisioned);

      if (other.project == node.project)
        continue;

      const std::string executable = table.get("EXECUTABLE_PATH");
      plan::BuildContext::ForeignProduct &product = foreign[other.target];
      product.path = build::getProductPath(table);
      product.executablePath =
          executable.empty()
              ? std::string()
              : util::joinPath(util::getDirName(product.path), executable);
    }

    // A project that the opened project references builds into its own
    // build/; the products of its targets are linked by path (measured
    // with nested). Several projects can have a product of the same name.
    context.foreignProducts.clear();

    for (const auto &ref : node.project->fileReferences) {
      if (foreign.empty() || ref.second.isa != "PBXReferenceProxy")
        continue;

      const auto product = foreign.find(
          graph::resolveProxy(container.projects, *node.project,
                              ref.second.remoteRef)
              .target);

      if (product != foreign.end() && !product->second.path.empty())
        context.foreignProducts[ref.first] = product->second;
    }

    for (const plan::Step &step :
         plan::planTarget(*node.project, *node.target, settings.table,
                          products[key], &target.warnings, context)) {
      // A step of the whole build is planned by every target that needs it.
      if (!step.global || globalSteps.insert(step.kind + step.title).second)
        target.steps.push_back(step);
    }

    if (!settings.archWarning.empty() && node.target->kind == project::NATIVE)
      target.warnings.push_back("warning: " + settings.archWarning +
                                " (in target '" + target.name +
                                "' from project '" + target.projectName +
                                "')");

    if (node.target->kind == project::NATIVE)
      checkDeploymentTarget(settings, *node.project, target);

    if (node.target->kind == project::LEGACY)
      target.cleanSteps.push_back(
          plan::planLegacyTarget(*node.target, settings.table, "clean"));

    addHostSigning(targets, node.dependencies, positions, target);
    positions[index] = targets.size();
    targets.push_back(target);
  }

  return true;
}

void printTargetWarnings(const std::vector<exec::Target> &targets) {
  for (const exec::Target &target : targets) {
    for (const std::string &warning : target.warnings)
      std::cout << warning << "\n";
  }

  std::cout << std::flush;
}

// Where the packages of the container are checked out.
std::string getSourcePackagesDir(const Options &options,
                                 const project::Container &container) {
  std::string dir = options.clonedSourcePackagesDirPath;

  if (dir.empty()) {
    const char *home = getenv("HOME");
    std::string derivedData = options.derivedDataPath;

    if (derivedData.empty())
      derivedData = util::joinPath(
          home ? home : "", "Library/Developer/Xcode/DerivedData/" +
                                build::getDerivedDataName(container.path));

    dir = derivedData + "/SourcePackages";
  }

  return dir[0] == '/' ? dir : util::getRealPath(".") + "/" + dir;
}

// The packages of the container, before anything that refers to targets.
// With onlyClean, the versions stay as they are, which needs no network.
bool loadPackages(const Options &options, bool onlyClean,
                  project::Container &container) {
  if (!package::hasPackages(container))
    return true;

  package::LoadOptions load;
  load.sourcePackagesDir = getSourcePackagesDir(options, container);

  for (const auto &setting : options.settings) {
    if (setting.first == "SWIFT_EXEC")
      load.swiftExec = setting.second;
  }

  load.onlyResolvedVersions =
      onlyClean || options.disableAutomaticPackageResolution;
  load.skipUpdates = onlyClean || options.skipPackageUpdates;
  load.sandbox = !options.disableManifestSandbox;
  load.resolveOnly =
      options.resolvePackageDependencies && options.actions.empty();
  std::vector<std::string> warnings;
  std::string error;
  const bool done =
      package::load(container, load, std::cout, warnings, error);

  for (const std::string &warning : warnings)
    std::cerr << warning << std::endl;

  if (!done)
    printError(error);

  return done;
}

// Apple's xcodebuild refuses to start a build that it cannot sign: ad hoc
// on a device platform, or with an identity but without a team on any
// platform, also with CODE_SIGN_STYLE = Manual. It prints the error to
// stdout (measured with the tool project for iphoneos and macosx,
// CODE_SIGN_IDENTITY unset, "-" or "Apple Development"). Simulators are
// not measured with an identity and pass.
bool checkSigning(const std::vector<exec::Target> &targets) {
  bool ok = true;

  for (const exec::Target &target : targets) {
    const settings::Table &table = target.table;
    bool signs = false;

    for (const plan::Step &step : target.steps)
      signs |= step.kind == "CodeSign";

    const bool device = table.get("AD_HOC_CODE_SIGNING_ALLOWED") == "NO";

    if (!signs || (!device && table.get("PLATFORM_NAME") != "macosx"))
      continue;

    const std::string identity = table.get("CODE_SIGN_IDENTITY");
    const std::string where = " (in target '" + target.name +
                              "' from project '" + target.projectName + "')";

    if (identity == "-") {
      if (!device)
        continue;

      std::cout << "error: Ad Hoc code signing is not allowed with SDK '"
                << table.get("PLATFORM_DISPLAY_NAME") << " "
                << table.get("SDK_VERSION") << "'." << where << "\n";
      ok = false;
    } else if (!identity.empty() && table.get("DEVELOPMENT_TEAM").empty()) {
      std::cout << table.get("PROJECT_FILE_PATH") << ": error: Signing for \""
                << target.name << "\" requires a development team. Select a "
                << "development team in the Signing & Capabilities editor."
                << where << "\n";
      ok = false;
    }
  }

  std::cout << std::flush;
  return ok;
}

// Prints the errors of the steps, which Apple's xcodebuild finds before it
// runs the first one; it prints them to stdout. False if there are some.
bool checkSteps(const std::vector<exec::Target> &targets) {
  bool ok = true;

  for (const exec::Target &target : targets) {
    for (const plan::Step &step : target.steps) {
      if (step.error.empty())
        continue;

      std::cout << "error: " << step.error << " (in target '" << target.name
                << "' from project '" << target.projectName << "')\n";
      ok = false;
    }
  }

  std::cout << std::flush;
  return ok;
}

// Whether the compiler of the toolchain knows the triple of Mac Catalyst.
// Clang before 9 ignores "macabi" without an error and builds for iOS.
// Prints an error and returns false if it does not.
bool checkToolchain(const std::vector<exec::Target> &targets) {
  const auto catalyst = std::find_if(
      targets.begin(), targets.end(), [](const exec::Target &target) {
        return target.table.isYes("IS_MACCATALYST") && !target.steps.empty();
      });

  if (catalyst == targets.end())
    return true;

  const settings::Table &table = catalyst->table;
  const std::string archs = table.get("ARCHS");
  const std::string triple =
      archs.substr(0, archs.find(' ')) + "-apple-ios" +
      table.get("IPHONEOS_DEPLOYMENT_TARGET") + "-macabi";
  const char *tmp = getenv("TMPDIR");
  std::string dir = util::joinPath(tmp && *tmp ? tmp : "/tmp",
                                   "xc-project-build-XXXXXX");

  if (!mkdtemp(&dir[0])) {
    printError("unable to create a temporary directory");
    return false;
  }

  const std::string source = util::joinPath(dir, "macabi.c");
  const std::string text = "#if !__is_target_environment(macabi)\n"
                           "#error\n"
                           "#endif\n";
  std::string output;
  int exitCode = -1;
  const bool known =
      util::writeFile(source, util::Bytes(text.begin(), text.end())) &&
      platform::captureOutput({"xcrun", "clang", "-E", "-target", triple,
                               "-isysroot", table.get("SDKROOT"), "-o",
                               "/dev/null", source},
                              output, exitCode) &&
      exitCode == 0;
  util::removeTree(dir);

  if (!known)
    printError("the compiler of the toolchain does not know the target " +
               triple + "; Mac Catalyst needs Clang 9 or later");

  return known;
}

// The result of a failed action, on stderr as Apple's xcodebuild prints it.
void printFailures(const std::string &action,
                   const std::vector<std::string> &failures) {
  std::cerr << "** " << action << " FAILED **\n\n\nThe following build "
               "commands failed:\n";

  for (const std::string &failure : failures)
    std::cerr << "\t" << failure << "\n";

  std::cerr << "(" << failures.size()
            << (failures.size() == 1 ? " failure)\n" : " failures)\n")
            << std::flush;
}

// Writes the database of -compileCommands for the targets so far.
bool writeCompileCommands(const Options &options,
                          const std::vector<exec::Target> &targets,
                          CompileCommands &commands) {
  if (options.compileCommands.empty())
    return true;

  const std::string path =
      options.compileCommands[0] == '/'
          ? options.compileCommands
          : util::joinPath(getCurrentDir(), options.compileCommands);
  std::string error;

  if (commands.add(targets, error) && commands.write(path, error))
    return true;

  printError(error);
  return false;
}

// How many commands run at the same time.
int getJobs(const Options &options) {
  if (options.jobs > 0)
    return options.jobs;

  return static_cast<int>(platform::getCpuCount());
}

int dryRun(const Options &options, const project::Container &container,
           const Selection &selection, CompileCommands &commands) {
  std::vector<exec::Target> targets;
  // No keys are read for a dry run.
  signing::Provider provider = makeProvider(options, /*identities=*/false);

  plan::ExternalTools external(/*enabled=*/true);

  if (!makeTargets(container, selection, getJobs(options), provider, external,
                   options.scriptTools, /*queryTools=*/false, targets) ||
      !writeCompileCommands(options, targets, commands))
    return FAILED;

  std::cout << formatCommandLineSettings(selection.commandLineSettings);
  SchemeActionOptions actionOptions;
  actionOptions.action = "build";
  actionOptions.dryRun = true;
  std::vector<std::string> failures;
  runSchemeActions(container, selection, /*post=*/false, actionOptions,
                   std::cout, failures);

  for (const exec::Target &target : targets) {
    for (const plan::Step &step : target.steps)
      std::cout << plan::formatStep(step, target.name, target.projectName);
  }

  runSchemeActions(container, selection, /*post=*/true, actionOptions,
                   std::cout, failures);
  printTargetWarnings(targets);
  return SUCCEEDED;
}

// The files and folders that the projects list, which clean keeps. Products
// and other files in build directories are left out.
std::vector<std::string>
getReferencedFiles(const project::Container &container,
                   const Selection &selection,
                   const std::vector<exec::Target> &targets) {
  static const std::set<std::string> OutputBases = {
      "BUILD_DIR",           "BUILD_ROOT",
      "BUILT_PRODUCTS_DIR",  "CONFIGURATION_BUILD_DIR",
      "CONFIGURATION_TEMP_DIR", "DERIVED_FILES_DIR",
      "DERIVED_FILE_DIR",    "DERIVED_SOURCES_DIR",
      "DEVELOPER_DIR",       "DSTROOT",
      "OBJROOT",             "PROJECT_TEMP_DIR",
      "SDKROOT",             "SYMROOT",
      "TARGET_BUILD_DIR",    "TARGET_TEMP_DIR"};
  std::vector<std::string> files = {container.path, selection.request.xcconfig};

  for (const project::Project &project : container.projects) {
    const std::string root = project.sourceRoot();
    files.push_back(project.path);

    for (const auto &entry : project.fileReferences) {
      project::Location location;

      if (!project::locate(project, entry.first, location) ||
          OutputBases.count(location.base))
        continue;

      std::vector<std::string> bases;

      if (location.base == "SOURCE_ROOT") {
        bases.push_back(root);
      } else if (location.base.empty()) {
        bases.push_back(!location.path.empty() && location.path[0] == '/'
                            ? std::string()
                            : root);
      } else {
        // A source tree that a setting names.
        for (const exec::Target &target : targets) {
          const std::string value = target.table.get(location.base);

          if (!value.empty())
            bases.push_back(platform::isAbsolutePath(value)
                                ? value
                                : util::joinPath(root, value));
        }
      }

      for (const std::string &base : bases) {
        if (base.empty())
          files.push_back(location.path);
        else if (location.path.empty())
          files.push_back(base);
        else
          files.push_back(util::joinPath(base, location.path));
      }
    }
  }

  return files;
}

// The actions that build the targets.
bool isBuildAction(const std::string &action) {
  return action == "build" || action == "build-for-testing" ||
         action == "analyze" || build::isInstallAction(action);
}

// The name of an action in the line with its result.
std::string getResultName(const std::string &action) {
  if (action == "install")
    return "INSTALL";
  if (action == "installhdrs")
    return "INSTALL HEADERS";
  if (action == "archive")
    return "ARCHIVE";
  if (action == "analyze")
    return "ANALYZE";
  if (action == "clean")
    return "CLEAN";
  if (action == "build-for-testing")
    return "TEST BUILD";
  return "BUILD";
}

// The .xcarchive of -archivePath as an absolute path.
std::string getArchivePath(const Options &options) {
  return options.archivePath[0] == '/'
             ? options.archivePath
             : util::joinPath(getCurrentDir(), options.archivePath);
}

// The block of -showBuildTimingSummary, the slowest kind of step first.
void printTimingSummary(const std::map<std::string, exec::Timing> &timings) {
  std::vector<std::pair<std::string, exec::Timing>> rows(timings.begin(),
                                                         timings.end());
  std::stable_sort(rows.begin(), rows.end(),
                   [](const std::pair<std::string, exec::Timing> &a,
                      const std::pair<std::string, exec::Timing> &b) {
                     return a.second.seconds > b.second.seconds;
                   });
  std::cout << "Build Timing Summary\n\n";

  for (const auto &row : rows) {
    char seconds[32];
    snprintf(seconds, sizeof(seconds), "%.3f", row.second.seconds);
    std::cout << row.first << " (" << row.second.tasks
              << (row.second.tasks == 1 ? " task" : " tasks") << ") | "
              << seconds << " seconds\n\n";
  }

  std::cout << std::flush;
}

// installsrc: the project folder goes to the SRCROOT of the command line.
int runInstallSource(const Options &options,
                     const project::Container &container) {
  std::string destination;

  for (const auto &setting : options.settings) {
    if (setting.first == "SRCROOT")
      destination = setting.second;
  }

  if (!options.quiet)
    std::cout << "=== INSTALLING SOURCE ===\n" << std::flush;

  std::string message;
  int status = SUCCEEDED;

  if (destination.empty()) {
    message = "No SRCROOT specified -- cannot install sources";
    status = USAGE_ERROR;
  } else {
    if (!options.quiet)
      std::cout << "Copying sources from '"
                << platform::getAbsolutePath(container.path) << "' to '"
                << platform::normalizePath(destination) << "'\n"
                << std::flush;

    if (!exec::installSource(container.path, destination, std::cerr, message))
      status = SOFTWARE_ERROR;
  }

  if (status != SUCCEEDED) {
    std::cerr << "** INSTALL SOURCE FAILED **\n\n";
    printError(message);
  }

  return status;
}

// Runs the actions in the order of the command line.
int runActions(const Options &options, const project::Container &container,
               const Selection &selection, CompileCommands &commands) {
  std::vector<exec::Target> targets;

  // With -quiet, only warnings and errors, as with Xcode 27.3, which does
  // not print that an action succeeded either.
  if (!options.quiet)
    std::cout << formatCommandLineSettings(selection.commandLineSettings)
              << std::flush;

  exec::Options execOptions;
  execOptions.quiet = options.quiet;
  execOptions.jobs = getJobs(options);
  execOptions.scriptTools = options.scriptTools;
  const char *codesign = getenv("CODESIGN");

  if (codesign && *codesign)
    execOptions.codesign = codesign;

  std::vector<std::string> actions = options.actions;

  if (actions.empty())
    actions.push_back("build");

  // clean and installsrc build nothing: they read no key, look for no
  // external program and ask no compiler.
  const bool builds =
      std::any_of(actions.begin(), actions.end(),
                  [](const std::string &action) {
                    return action != "clean" && action != "installsrc";
                  });
  signing::Provider provider = makeProvider(options, builds);
  plan::ExternalTools external(builds);

  for (const std::string &action : actions) {
    // Without a scheme, which it does not take, and without targets.
    if (action == "installsrc") {
      const int status = runInstallSource(options, container);

      if (status != SUCCEEDED)
        return status;

      continue;
    }

    std::string error;
    SchemeActionOptions actionOptions;
    actionOptions.action = getScriptAction(action);
    actionOptions.quiet = options.quiet;
    actionOptions.scriptTools = options.scriptTools;
    std::vector<std::string> scriptFailures;
    const std::string result = getResultName(action);
    // Xcode 27.3 prints the summary only with a scheme and without -quiet.
    const bool summary = options.showBuildTimingSummary && !options.quiet &&
                         selection.scheme != nullptr;
    std::map<std::string, exec::Timing> timings;
    execOptions.timings = summary ? &timings : nullptr;

    if (!runSchemeActions(container, selection, /*post=*/false, actionOptions,
                          std::cout, scriptFailures)) {
      printFailures(result, scriptFailures);
      return FAILED;
    }

    // Planned after the first pre-actions, which may write sources or file
    // lists.
    if (targets.empty() &&
        !makeTargets(container, selection, execOptions.jobs, provider,
                     external, options.scriptTools, builds, targets))
      return FAILED;

    if (action == "clean") {
      if (!exec::runCleanSteps(targets, execOptions, std::cout)) {
        std::cout << "** CLEAN FAILED **\n\n";
        return FAILED;
      }

      if (!exec::cleanBuild(
              targets, getReferencedFiles(container, selection, targets),
              selection.scheme != nullptr, error)) {
        printError(error);
        std::cout << "** CLEAN FAILED **\n\n";
        return FAILED;
      }

      if (!runSchemeActions(container, selection, /*post=*/true,
                            actionOptions, std::cout, scriptFailures)) {
        printFailures(result, scriptFailures);
        return FAILED;
      }

      if (summary)
        printTimingSummary(timings);

      if (!options.quiet)
        std::cout << "** CLEAN SUCCEEDED **\n\n" << std::flush;

      continue;
    }

    if (!writeCompileCommands(options, targets, commands))
      return FAILED;

    // The other checks run also with Swift errors, whose messages they
    // follow.
    const bool swift = checkSwift(targets);

    if (!checkToolchain(targets) || !checkSigning(targets) ||
        !checkSteps(targets) || !swift) {
      std::cerr << "** " << result << " FAILED **\n\n" << std::flush;
      return FAILED;
    }

    exec::BuildLock lock;

    if (!exec::prepareBuild(targets, action == "archive", lock, error)) {
      printError(error);
      std::cerr << "** " << result << " FAILED **\n\n" << std::flush;
      return FAILED;
    }

    const std::vector<std::string> failures =
        exec::runBuild(targets, execOptions, std::cout);

    if (summary)
      printTimingSummary(timings);

    printTargetWarnings(targets);

    if (failures.empty()) {
      if (!runSchemeActions(container, selection, /*post=*/true,
                            actionOptions, std::cout, scriptFailures)) {
        printFailures(result, scriptFailures);
        return FAILED;
      }

      if (action == "archive" &&
          !exec::writeArchive(targets, selection.scheme->name,
                              getArchivePath(options), error)) {
        printError(error);
        std::cerr << "** ARCHIVE FAILED **\n\n" << std::flush;
        return FAILED;
      }

      if (action == "build-for-testing") {
        std::vector<std::string> warnings;

        if (!writeXCTestRunFiles(selection, targets, warnings, error)) {
          printError(error);
          std::cerr << "** " << result << " FAILED **\n\n" << std::flush;
          return FAILED;
        }

        for (const std::string &warning : warnings)
          std::cerr << warning << std::endl;
      }

      if (!options.quiet)
        std::cout << "** " << result << " SUCCEEDED **\n\n" << std::flush;

      continue;
    }

    // Apple's xcodebuild prints the result of a failed build to stderr,
    // that of a successful one to stdout (measured with m3-err).
    if (options.quiet) {
      std::cerr << "** " << result << " FAILED **\n\n" << std::flush;
      return FAILED;
    }

    printFailures(result, failures);
    return FAILED;
  }

  return SUCCEEDED;
}

// On Windows no program can be run, so that only what reads a project works.
// Refuses the rest, before anything is written.
bool refuseOnWindows(bool refused, const char *message) {
#ifdef _WIN32
  if (refused) {
    printError(message);
    return true;
  }
#else
  static_cast<void>(refused);
  static_cast<void>(message);
#endif
  return false;
}

const char *const NoBuildMessage =
    "building is not supported on Windows, only reading a project (-list, "
    "-showBuildSettings, -showTestPlans)";

} // unnamed namespace

// -exportArchive. Of the settings, only OTHER_CODE_SIGN_FLAGS is used, for
// its --keychain and --timestamp=none.
int runExportArchive(const Options &options) {
  if (!options.actions.empty() || !options.project.empty() ||
      !options.workspace.empty() || !options.scheme.empty())
    std::cerr << "xcodebuild: warning: -exportArchive builds nothing, the "
                 "project, scheme and actions are ignored\n";

  exporting::ExportCommand command;
  command.archivePath = options.archivePath;
  command.exportPath = options.exportPath;
  command.optionsPath = options.exportOptionsPlist;
  command.profilePaths =
      signing::getNamedProfilePaths(options.provisioningProfilePaths);
  const char *codesign = getenv("CODESIGN");
  command.codesign = codesign && *codesign ? codesign : "codesign";
  const char *productbuild = getenv("PRODUCTBUILD");
  command.productbuild =
      productbuild && *productbuild ? productbuild : "productbuild";
  std::vector<std::string> flags;

  for (const auto &setting : options.settings) {
    if (setting.first != "OTHER_CODE_SIGN_FLAGS")
      continue;

    flags = settings::splitList(setting.second);
  }

  const char *timestamp =
      getenv("OSXCROSS_TOOLS_XC_PROJECT_BUILD_TIMESTAMP");
  command.keychains = signing::getKeychains(flags);
  command.timestamps =
      std::find(flags.begin(), flags.end(), "--timestamp=none") ==
          flags.end() &&
      !(timestamp && std::string(timestamp) == "none");
  return exporting::runExport(command);
}

int run(int argc, char **argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  Options options;
  std::string error;

  if (std::find(args.begin(), args.end(), "-create-xcframework") != args.end())
    return refuseOnWindows(true, NoBuildMessage) ? USAGE_ERROR
                                                 : xcframework::runCreate(args);

  if (package::isConfinedCall(args))
    return package::runConfined(args);

  if (!parseOptions(args, options, error)) {
    printError(error);
    std::cerr << "\n";
    printHelp(std::cerr, getOwnName(argv[0]));
    return USAGE_ERROR;
  }

  for (std::string *path : {&options.project, &options.workspace, &options.sdk,
                            &options.xcconfig, &options.derivedDataPath})
    *path = platform::normalizePath(*path);

  const std::string programPath = getProgramPath(argv[0]);

  if (options.version) {
    std::cout << util::formatBuildInfo(ProgramName);
    return 0;
  }

  // These look for SDKs with xcrun and would list none.
  const bool searchesSDKs =
      options.showSDKs || options.showDestinations ||
      (options.xcodeVersion &&
       (options.sdkVersions ||
        (!options.sdk.empty() && !platform::isAbsolutePath(options.sdk))));

  if (refuseOnWindows(searchesSDKs,
                      "SDKs cannot be searched for on Windows; give the path "
                      "of an SDK with -sdk"))
    return USAGE_ERROR;

  int status = SUCCEEDED;

  if (runInfoOption(options, status))
    return status;

  if (options.help || options.usage) {
    if (options.help)
      printHelp(std::cout, getOwnName(argv[0]));
    else
      printUsage(std::cout, getOwnName(argv[0]));

    return SUCCEEDED;
  }

  if (!checkOptions(options, error)) {
    printError(error);
    return USAGE_ERROR;
  }

  // -dry-run also loads the packages, which writes their checkouts.
  const bool reads =
      !options.exportArchive && !options.dryRun &&
      !options.resolvePackageDependencies &&
      (options.list || options.showBuildSettings || options.showTestPlans);

  if (refuseOnWindows(!reads, NoBuildMessage))
    return USAGE_ERROR;

  options.scriptTools = exec::findScriptTools(programPath);

  if (!options.sdk.empty() && !isKnownSDK(options.sdk)) {
    printError("SDK \"" + options.sdk + "\" cannot be located.");
    return USAGE_ERROR;
  }

  if (options.exportArchive) {
    std::cout << formatInvocation(argc, argv) << std::flush;
    return runExportArchive(options);
  }

  // Errors from here on come after the invocation, as in Apple's
  // xcodebuild. The JSON output has no such line.
  const bool quietBuild = options.quiet && !options.list &&
                          !options.showBuildSettings && !options.dryRun;

  if (!options.json && !quietBuild)
    std::cout << formatInvocation(argc, argv) << std::flush;

  for (const std::string &action : options.actions) {
    if (!isAction(action)) {
      printError("Unknown build action '" + action + "'.");
      return FAILED;
    }
  }

  std::string path;
  bool ambiguous = false;

  if (!getContainerPath(options, path, error, ambiguous)) {
    printError(error);
    return ambiguous ? CONFIG_ERROR : NO_INPUT;
  }

  const char *user = getenv("USER");
  project::Container container;

  if (!project::openContainer(path, user ? user : "", container, error)) {
    printError(error);
    return FAILED;
  }

  if (options.list) {
    if (options.json) {
      std::cout << formatListJSON(container);
    } else {
      std::cout << formatList(container);
    }

    return SUCCEEDED;
  }

  if (options.showDestinations && options.scheme.empty()) {
    printError("-showdestinations requires a workspace and scheme.");
    return USAGE_ERROR;
  }

  if (options.showTestPlans && options.scheme.empty()) {
    printError("-showTestPlans requires a workspace and scheme.");
    return USAGE_ERROR;
  }

  const bool builds =
      options.dryRun || (!options.showBuildSettings &&
                         !options.showDestinations && !options.showTestPlans &&
                         (options.actions.empty() ||
                          std::any_of(options.actions.begin(),
                                      options.actions.end(), isBuildAction)));

  if (builds && !checkXCConfig(options.xcconfig, container))
    return FAILED;

  // The targets of packages are only known after they are loaded. Without
  // checkouts, no build made anything of them.
  const bool cleansPackages =
      !builds && !options.scheme.empty() && !options.showBuildSettings &&
      !options.showDestinations && !options.showTestPlans &&
      std::find(options.actions.begin(), options.actions.end(), "clean") !=
          options.actions.end() &&
      util::pathExists(getSourcePackagesDir(options, container));

  if ((builds || cleansPackages || options.resolvePackageDependencies) &&
      !loadPackages(options, cleansPackages, container))
    return FAILED;

  if (options.resolvePackageDependencies && options.actions.empty())
    return SUCCEEDED;

  Selection selection;

  if (!selectTargets(options, container, selection, error)) {
    printError(error);
    return FAILED;
  }

  for (const std::string &warning : selection.warnings)
    std::cerr << warning << "\n" << std::endl;

  selection.warnings.clear();

  if (options.showTestPlans) {
    std::cout << (options.json ? formatTestPlansJSON(*selection.scheme)
                               : formatTestPlans(*selection.scheme));
    return SUCCEEDED;
  }

  if (options.showDestinations) {
    std::string text;

    if (!formatDestinations(selection, text, error)) {
      printError(error);
      return FAILED;
    }

    std::cout << text;
    return SUCCEEDED;
  }

  if (options.showBuildSettings && options.destinations.size() > 1) {
    printError("Could not configure request to show build settings: You must "
               "specify exactly one -destination argument.");
    return USAGE_ERROR;
  }

  // One build for each destination, as in Apple's xcodebuild. All of them
  // are checked before the first build.
  std::vector<Selection> selections;

  for (const std::string &destination : options.destinations) {
    selections.push_back(selection);

    if (!applyDestination(destination, selections.back(), error)) {
      if (options.showBuildSettings) {
        printError("Could not configure request to show build settings: " +
                   error);
        return USAGE_ERROR;
      }

      printError(error);
      return SOFTWARE_ERROR;
    }

    for (const std::string &warning : selections.back().warnings)
      std::cerr << warning << std::endl;
  }

  if (selections.empty())
    selections.push_back(selection);

  if (options.showBuildSettings)
    return showBuildSettings(options, selections[0]);

  if (!options.dryRun) {
    for (const std::string &action : options.actions) {
      if (!isBuildAction(action) && action != "clean" &&
          action != "installsrc") {
        std::cerr << getOwnName(argv[0]) << ": error: the action '" << action
                  << "' is not supported; only build, build-for-testing, "
                     "analyze, clean, install, installhdrs, installsrc and "
                     "archive are"
                  << std::endl;
        return USAGE_ERROR;
      }

      // An archive is named after its scheme, and without -archivePath
      // Xcode puts it into its own list of archives.
      if (action == "archive" &&
          (!selection.scheme || options.archivePath.empty())) {
        std::cerr << getOwnName(argv[0])
                  << ": error: the action 'archive' needs -scheme and "
                     "-archivePath"
                  << std::endl;
        return USAGE_ERROR;
      }
    }
  }

  CompileCommands commands;

  for (const Selection &each : selections) {
    if (options.dryRun) {
      const int status = dryRun(options, container, each, commands);

      if (status != SUCCEEDED)
        return status;

      continue;
    }

    if (!checkDestination(each)) {
      printError(getNoDestinationMessage(each));
      return SOFTWARE_ERROR;
    }

    const int status = runActions(options, container, each, commands);

    if (status != SUCCEEDED)
      return status;
  }

  return SUCCEEDED;
}

} // namespace program

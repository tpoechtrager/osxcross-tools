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


#include "plan/plan.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/plist/openstep.h"
#include "common/base/plist/plist.h"
#include "build/defaults.h"
#include "build/install.h"
#include "common/base/util/file.h"
#include "common/base/util/glob.h"
#include "common/base/util/text.h"
#include "graph/graph.h"
#include "plan/flags.h"
#include "plan/asset-catalogs.h"
#include "plan/interface-builder.h"
#include "plan/analyze.h"
#include "plan/build-rules.h"
#include "plan/compiler-query.h"
#include "plan/legacy.h"
#include "plan/lex-yacc.h"
#include "plan/paths.h"
#include "plan/link-libraries.h"
#include "plan/program.h"
#include "plan/resources.h"
#include "plan/stub.h"
#include "plan/swift-flags.h"
#include "plan/swift-module-map.h"
#include "plan/tool-paths.h"
#include "plan/swift.h"
#include "project/sync-folders.h"
#include "settings/assignment.h"
#include "settings/plist.h"
#include "xcframework/xcframework.h"
#include "common/crypto/md5.h"
#include "common/codesign/profile/match.h"
#include "signing/entitlements.h"
#include "signing/identity.h"
#include "signing/provider.h"

namespace plan {
namespace {

std::vector<std::string> getList(const settings::Table &table,
                                 const std::string &name) {
  return table.getList(name);
}

bool isYes(const settings::Table &table, const std::string &name) {
  return table.isYes(name);
}

// A directory of a search path setting as Xcode passes it: without ".",
// ".." and extra slashes. A relative path keeps leading ".." components.
// Empty if nothing is left of a relative path other than ".", such as of
// "./" or "a/..", which Xcode leaves out.
std::string standardizeSearchPath(const std::string &path) {
  if (platform::isAbsolutePath(path))
    return platform::getAbsolutePath(path);

  if (path == ".")
    return path;

  std::vector<std::string> parts;

  for (size_t start = 0; start < path.size();) {
    size_t end = path.find('/', start);
    end = end == std::string::npos ? path.size() : end;
    const std::string part = path.substr(start, end - start);
    start = end + 1;

    if (part.empty() || part == ".")
      continue;

    if (part == ".." && !parts.empty() && parts.back() != "..")
      parts.pop_back();
    else
      parts.push_back(part);
  }

  if (parts.empty())
    return std::string();

  std::string out = parts[0];

  for (size_t i = 1; i < parts.size(); ++i)
    out += "/" + parts[i];

  return out;
}

// Adds dir and the directories below it to dirs, except those whose names
// match a pattern of EXCLUDED_RECURSIVE_SEARCH_PATH_SUBDIRECTORIES. A
// relative dir is relative to root, the project directory. Links
// are followed with RECURSIVE_SEARCH_PATHS_FOLLOW_SYMLINKS = YES; the
// depth is limited against loops of links.
void addDirectoryTree(const settings::Table &table, const std::string &dir,
                      const std::string &root, int depth,
                      std::vector<std::string> &dirs) {
  const auto locate = [&root](const std::string &path) {
    return platform::isAbsolutePath(path) ? path : root + path;
  };
  dirs.push_back(dir);
  std::vector<std::string> names;

  if (depth > 32 || !util::listDirectory(locate(dir), names))
    return;

  const std::vector<std::string> excluded =
      getList(table, "EXCLUDED_RECURSIVE_SEARCH_PATH_SUBDIRECTORIES");
  const bool followLinks =
      isYesByDefault(table, "RECURSIVE_SEARCH_PATHS_FOLLOW_SYMLINKS");

  for (const std::string &name : names) {
    const std::string path = util::joinPath(dir, name);
    bool skip = !util::isDirectory(locate(path)) ||
                (!followLinks && util::isSymlink(locate(path)));

    for (const std::string &pattern : excluded)
      skip |= settings::matchPattern(pattern, name);

    if (!skip)
      addDirectoryTree(table, path, root, depth + 1, dirs);
  }
}

} // unnamed namespace

bool isYesByDefault(const settings::Table &table, const std::string &name) {
  return !table.isDefined(name) || table.isYes(name);
}

std::vector<std::string> getSearchPaths(const settings::Table &table,
                                        const std::string &setting) {
  std::vector<std::string> dirs;
  const std::string root = table.get("SRCROOT") + "/";
  for (const std::string &entry : table.getList(setting)) {
    const bool recursive =
        entry.size() >= 3 && entry.compare(entry.size() - 3, 3, "/**") == 0;
    std::string dir = standardizeSearchPath(
        recursive ? entry.substr(0, entry.size() - 3) : entry);

    if (dir.empty() && recursive)
      dir = ".";

    if (dir.empty())
      continue;

    if (!recursive) {
      dirs.push_back(dir);
      continue;
    }

    std::vector<std::string> tree;
    addDirectoryTree(table, dir, root, 0, tree);

    for (const std::string &dir : tree)
      dirs.push_back(dir.compare(0, root.size(), root) == 0
                         ? dir.substr(root.size())
                         : dir);
  }

  return dirs;
}

namespace {

// A JSON string: quotes, backslashes and control characters escaped.
std::string toJSONString(const std::string &text) {
  static const char Hex[] = "0123456789abcdef";
  std::string out = "\"";

  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (byte < 0x20) {
      out += "\\u00";
      out += Hex[byte >> 4];
      out += Hex[byte & 15];
    } else {
      out += c;
    }
  }

  return out + "\"";
}

void append(std::vector<std::string> &to,
            const std::vector<std::string> &items) {
  to.insert(to.end(), items.begin(), items.end());
}

std::string getSuffix(const std::string &path) {
  const std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');
  return dot == std::string::npos ? std::string() : name.substr(dot + 1);
}

// The language of Swift sources, which clang does not compile.
const char *const Swift = "swift";

// The language of a type of source files for -x, or empty if they are not
// compiled.
std::string getLanguageOfType(std::string type) {
  const std::string preprocessed = ".preprocessed";

  // MMKV marks sources with #include and #if as
  // sourcecode.cpp.objcpp.preprocessed, so Xcode compiles them as the
  // language of the type without the suffix (the command is not measured).
  if (type.size() > preprocessed.size() &&
      type.compare(type.size() - preprocessed.size(), preprocessed.size(),
                   preprocessed) == 0)
    type.erase(type.size() - preprocessed.size());

  if (type == "sourcecode.c.c")
    return "c";
  if (type == "sourcecode.cpp.cpp" || type == "sourcecode.cpp.cxx")
    return "c++";
  if (type == "sourcecode.c.objc")
    return "objective-c";
  if (type == "sourcecode.cpp.objcpp")
    return "objective-c++";
  if (type == "sourcecode.asm")
    return "assembler-with-cpp";
  if (type == "sourcecode.swift")
    return Swift;

  return std::string();
}

std::string getLanguage(const project::FileReference &ref) {
  if (!ref.fileType().empty())
    return getLanguageOfType(ref.fileType());

  const std::string suffix = getSuffix(ref.path);

  if (suffix == "c")
    return "c";
  if (suffix == "cpp" || suffix == "cc" || suffix == "cxx" ||
      suffix == "c++" || suffix == "C")
    return "c++";
  if (suffix == "m")
    return "objective-c";
  if (suffix == "mm")
    return "objective-c++";
  if (suffix == "s" || suffix == "S")
    return "assembler-with-cpp";
  if (suffix == "swift")
    return Swift;

  return std::string();
}

// The absolute path of a file reference; empty if its base has no value.
std::string getPath(const project::Project &project,
                    const settings::Table &table, const std::string &id) {
  project::Location location;

  if (!project::locate(project, id, location))
    return std::string();

  if (location.base.empty())
    return platform::getAbsolutePath(location.path);

  const std::string base = location.base == "SOURCE_ROOT"
                               ? table.get("SRCROOT")
                               : table.get(location.base);

  if (base.empty())
    return std::string();

  // A source tree with a relative value is relative to SRCROOT.
  const std::string path =
      location.path.empty() ? base : util::joinPath(base, location.path);
  return platform::getAbsolutePath(
      platform::isAbsolutePath(path)
          ? path
          : util::joinPath(table.get("SRCROOT"), path));
}

// Code that xc-project-build cannot compile: a build that left it out would
// have a program without it. The other types of this prefix have no code
// for Xcode either.
bool isUnsupportedSource(const std::string &type) {
  if (!util::startsWith(type, "sourcecode.") || util::endsWith(type, ".h"))
    return false;

  for (const char *other :
       {"sourcecode.make", "sourcecode.module-map",
        "sourcecode.text-based-dylib-definition", "sourcecode.javascript",
        "sourcecode.typescript", "sourcecode.glsl"}) {
    if (type == other)
      return false;
  }

  return getLanguageOfType(type).empty();
}

// Types that Xcode compiles with tools that xc-project-build does not use.
bool needsOtherTool(const std::string &type) {
  for (const char *compiled :
       {"file.intentdefinition", "file.mlmodel", "file.storyboard",
        "file.xib", "folder.assetcatalog",
        "wrapper.scnassets", "wrapper.xcdatamodel", "wrapper.xcdatamodeld",
        "wrapper.xcmappingmodel"}) {
    if (type == compiled)
      return true;
  }

  return false;
}

// The type of a file, by its name if the project does not say.
std::string getType(const project::FileReference &ref) {
  return ref.fileType().empty()
             ? project::getFileTypeByName(ref.displayName())
             : ref.fileType();
}

struct Source {
  std::string path;
  std::string language;
  std::string compilerFlags;
  // The source of lex or yacc that 'path' is written from, if any.
  std::string origin;
  std::string originFlags;
  GeneratedSource generated;
  // Of an output of a build rule that runs for each architecture.
  std::string arch;
  // The architectures for which EXCLUDED_SOURCE_FILE_NAMES names the file.
  std::vector<std::string> excludedArchs;
};

// The patterns of EXCLUDED_SOURCE_FILE_NAMES and INCLUDED_SOURCE_FILE_NAMES.
struct SourcePatterns {
  std::vector<std::string> excluded;
  std::vector<std::string> included;
};

// chown as the steps run it. macOS and the BSDs have it in a directory of the
// system programs, which a PATH such as the one of cron lacks.
std::string getChown() {
  if (findInPath("chown").empty()) {
    for (const char *path : {"/usr/sbin/chown", "/sbin/chown"}) {
      if (util::isExecutable(path))
        return path;
    }
  }

  return "chown";
}

struct Planner {
  const project::Project &project;
  const project::Target &target;
  const settings::Table &table;
  const std::map<std::string, graph::TargetProduct> &products;
  BuildContext context;
  std::vector<Step> steps;
  std::vector<std::string> warnings;
  std::set<std::string> madeDirs;
  // The property list with the Info.plist keys of the app icon.
  std::string appIconPlist;
  // The asset catalogs that one actool call compiles, and the program,
  // which is looked up once.
  std::vector<std::string> assetCatalogs;
  std::string assetCatalogFolder;
  AssetSymbols assetSymbols;
  // Where the step belongs: after the last Resources phase with catalogs.
  size_t assetCatalogPosition = 0;
  ExternalProgram assetCompiler;
  bool assetCompilerKnown = false;
  // The settings and values of getProgram() that were reported.
  std::set<std::string> missingPrograms;
  // Folders of the product that something is copied into.
  std::set<std::string> usedDirs;
  // The program for interface files, looked up once.
  ExternalProgram interfaceProgram;
  bool interfaceProgramKnown = false;
  // The interface files that are compiled.
  std::set<std::string> compiledInterfaces;
  // The compiled storyboards, which one step links, and their steps.
  std::vector<InterfaceFile> storyboards;
  std::vector<Step> storyboardSteps;
  // Where the link belongs: after the last Resources phase with storyboards.
  size_t storyboardPosition = 0;
  // The partial Info.plist files of the compiled interface files.
  std::vector<std::string> interfacePlists;
  // The module maps in the directory of intermediate files.
  std::vector<std::string> moduleMaps;
  SwiftUnderlyingModule swiftModule;
  std::set<std::string> wrapperLinks; // that have a step
  // Frameworks that a Copy Files phase embeds.
  std::vector<std::string> embeddedFrameworks;
  // A Copy Files phase copies a framework.
  bool copiesFramework = false;
  // The entitlements for signing the product (.xcent), if it gets any.
  std::string entitlements;
  // Those for the sections of a product for a simulator.
  std::string simulatedEntitlements;
  // The profile that the product is signed with, if any.
  signing::TargetProfile provisioning;
  // A Copy Files phase copies code that can have a profile of its own.
  bool checksDevices = false;
  // The copies of watch apps and their extensions, which have to fit the
  // product.
  std::vector<std::string> watchContent;
  // The prefix of $(AppIdentifierPrefix), if a profile gives one.
  std::string appPrefix;
  // The source of lex or yacc for each file that is written from one.
  std::map<std::string, std::string> generatedBy;
  // The patterns of each architecture.
  std::map<std::string, SourcePatterns> archPatterns;
  // How many sources of an architecture have each name without suffix, at
  // most.
  std::map<std::string, size_t> stemCounts;
  // The XCFrameworks of the target, by the id of their file reference.
  struct XCFrameworkChoice {
    std::string product; // the library in BUILT_PRODUCTS_DIR
    std::string source;  // the library in the XCFramework
  };
  std::map<std::string, XCFrameworkChoice> xcframeworks;

  Planner(const project::Project &p, const project::Target &t,
          const settings::Table &s,
          const std::map<std::string, graph::TargetProduct> &all)
      : project(p), target(t), table(s), products(all) {}

  bool isDeployment() const { return isYes(table, "DEPLOYMENT_LOCATION"); }

  Step &addStep(const std::string &kind, const std::string &title) {
    Step step;
    step.kind = kind;
    step.title = title;
    step.dir = table.get("SRCROOT");
    steps.push_back(step);
    return steps.back();
  }

  void makeDir(const std::string &dir) {
    if (!madeDirs.insert(dir).second)
      return;

    // Apple's log creates the directory of the products before all
    // targets, not in the target that needs it first.
    if (dir == table.get("TARGET_BUILD_DIR") && !isDeployment()) {
      Step &step = addStep("CreateBuildDirectory", getTitlePath(dir));
      step.global = true;
      step.dir = table.get("PROJECT_FILE_PATH");
      step.command = {"builtin-create-build-directory", dir};
      step.outputs = {dir};
      return;
    }

    Step &step = addStep("MkDir", getTitlePath(dir));
    step.command = {"/bin/mkdir", "-p", dir};
    step.outputs = {dir};
  }

  // The path of the product of another project that a file reference stands
  // for, or of its binary; empty for other references.
  std::string getForeignProduct(const std::string &id,
                                bool binary = false) const {
    const auto found = context.foreignProducts.find(id);

    if (found == context.foreignProducts.end())
      return std::string();

    return binary && !found->second.executablePath.empty()
               ? found->second.executablePath
               : found->second.path;
  }

  // The path of a file. That of a product comes from the settings of its
  // target, not from the reference: PRODUCT_NAME can differ from it.
  std::string getFilePath(const std::string &id) const {
    auto choice = xcframeworks.find(id);

    if (choice != xcframeworks.end())
      return choice->second.product;

    const std::string foreign = getForeignProduct(id);

    if (!foreign.empty())
      return foreign;

    for (const auto &product : products) {
      if (product.second.reference == id &&
          !product.second.productPath.empty())
        return product.second.productPath;
    }

    return getPath(project, table, id);
  }

  std::string getWrapperDir() const {
    const std::string name = table.get("WRAPPER_NAME");
    return name.empty() ? std::string()
                        : util::joinPath(table.get("TARGET_BUILD_DIR"), name);
  }

  // A folder of a bundle: Apple's log has a MkDir for the bundle and for each
  // folder on the way to it (app.app, Contents, MacOS). Other folders get
  // one MkDir.
  void makeLayoutDir(const std::string &dir) {
    const std::string wrapper = getWrapperDir();

    if (wrapper.empty() || dir.compare(0, wrapper.size(), wrapper) != 0 ||
        (dir.size() > wrapper.size() && dir[wrapper.size()] != '/')) {
      makeDir(dir);
      return;
    }

    makeDir(wrapper);

    for (size_t pos = dir.find('/', wrapper.size() + 1);
         pos != std::string::npos && pos < dir.size();
         pos = dir.find('/', pos + 1))
      makeDir(dir.substr(0, pos));

    makeDir(dir);
  }

  // Only native targets have header maps; aggregate targets compile
  // nothing.
  void writeHeaderMaps() {
    if (!isYes(table, "USE_HEADERMAP") || target.kind != project::NATIVE)
      return;

    const std::string dir = table.get("TARGET_TEMP_DIR");

    for (const graph::HeaderMap &map :
         graph::makeHeaderMaps(project, target, products)) {
      const std::string path = util::joinPath(dir, map.name);
      Step &step = addStep("WriteAuxiliaryFile", getTitlePath(path));
      step.content = hmap::write(map.entries);
      step.outputs = {path};
    }
  }

  // The overlay of the product headers (all-product-headers.yaml). The
  // hash in Xcode's directory name is PROJECT_GUID, whose input is not
  // known; the MD5 of the project path takes its place.
  std::string getOverlayPath() const {
    const std::string hash =
        util::toHex(util::toBytes(crypto::md5(table.get("PROJECT_FILE_PATH"))));
    return util::joinPath(table.get("CONFIGURATION_TEMP_DIR"),
                          table.get("PROJECT_NAME") + "-" + hash + "-VFS" +
                              table.get("EFFECTIVE_PLATFORM_NAME") +
                              "/all-product-headers.yaml");
  }

  // A target with modules compiles with the overlay if any target of the
  // build graph defines a module, of this project or another one, but not
  // one that is not built (measured with Xcode 27.3). t has the settings of
  // an architecture. Swift sources always use modules.
  bool usesOverlay(const settings::Table &t, bool swift) const {
    if (!swift && !isYes(t, "CLANG_ENABLE_MODULES"))
      return false;

    return isYes(t, "DEFINES_MODULE") || context.moduleInBuild;
  }

  bool usesOverlay(const Step &step) const {
    return std::find(step.command.begin(), step.command.end(),
                     getOverlayPath()) != step.command.end();
  }

  // With the overlay, the framework headers of the other targets are found
  // in their products, which the overlay maps to the sources. Without it,
  // the map of all targets has them.
  std::vector<std::string> getHeaderMapFlags(const settings::Table &t,
                                             bool swift = false) {
    std::vector<std::string> flags;

    if (!isYes(table, "USE_HEADERMAP")) {
      // Swift sources import the module of their framework before it has its
      // module map, and maybe its headers.
      if (swift && swiftModule.importsObjC)
        flags = {"-ivfsoverlay", getOverlayPath()};

      return flags;
    }

    const std::string base =
        util::joinPath(table.get("TARGET_TEMP_DIR"), table.get("PRODUCT_NAME"));
    flags = {"-iquote", base + "-generated-files.hmap",
             "-I" + base + "-own-target-headers.hmap"};

    if (usesOverlay(t, swift))
      append(flags, {"-I" + base + "-all-non-framework-target-headers.hmap",
                     "-ivfsoverlay", getOverlayPath()});
    else
      flags.push_back("-I" + base + "-all-target-headers.hmap");

    append(flags, {"-iquote", base + "-project-headers.hmap"});
    return flags;
  }

  // The directories for #include: those of the settings and the ones of
  // generated files.
  std::vector<std::string> getHeaderSearchFlags(const settings::Table &t) {
    std::vector<std::string> flags;
    // With ALWAYS_SEARCH_USER_PATHS, which is the default, #include <...>
    // finds the user headers as well.
    const bool always = isYesByDefault(t, "ALWAYS_SEARCH_USER_PATHS");

    std::vector<std::string> searched =
        getSearchPaths(t, "USER_HEADER_SEARCH_PATHS");

    for (const std::string &dir : searched) {
      if (always)
        flags.push_back("-I" + dir);
      else
        append(flags, {"-iquote", dir});
    }

    for (const std::string &dir : getHeaderSearchPaths(t)) {
      flags.push_back("-I" + dir);
      searched.push_back(dir);
    }

    // Xcode leaves out directories that are searched already.
    for (const std::string &dir :
         getSearchPaths(t, "SYSTEM_HEADER_SEARCH_PATHS")) {
      if (std::find(searched.begin(), searched.end(), dir) != searched.end())
        continue;

      append(flags, {"-isystem", dir});
      searched.push_back(dir);
    }

    if (isYesByDefault(t, "ENABLE_DEFAULT_HEADER_SEARCH_PATHS")) {
      const std::string derived = t.get("DERIVED_FILE_DIR");
      flags.push_back("-I" + derived + "-" + t.get("CURRENT_VARIANT") + "/" +
                      t.get("CURRENT_ARCH"));
      flags.push_back("-I" + derived + "/" + t.get("CURRENT_ARCH"));
      flags.push_back("-I" + derived);
    }

    return flags;
  }

  std::vector<std::string> getSearchPathFlags(const settings::Table &t) {
    std::vector<std::string> flags = getHeaderSearchFlags(t);
    append(flags,
           settings::expandLists(t, "$(PER_ARCH_CFLAGS_$(CURRENT_ARCH)) "
                                    "$(WARNING_CFLAGS) "
                                    "$(OPTIMIZATION_CFLAGS)"));
    append(flags, getFrameworkFlags(t));
    return flags;
  }

  std::vector<std::string> getFrameworkFlags(const settings::Table &t) {
    std::vector<std::string> flags;

    for (const std::string &dir : getSearchPaths(t, "FRAMEWORK_SEARCH_PATHS"))
      flags.push_back("-F" + dir);

    for (const std::string &dir :
         getSearchPaths(t, "SYSTEM_FRAMEWORK_SEARCH_PATHS"))
      append(flags, {"-iframework", dir});

    return flags;
  }

  // The flags of a variant or an architecture come from OTHER_CFLAGS_...
  // for C++ as well.
  std::vector<std::string> getOtherCompilerFlags(const settings::Table &t,
                                                 bool cxx) {
    std::vector<std::string> flags =
        getList(t, cxx && t.isDefined("OTHER_CPLUSPLUSFLAGS")
                       ? "OTHER_CPLUSPLUSFLAGS"
                       : "OTHER_CFLAGS");
    append(flags, getList(t, "OTHER_CFLAGS_" + t.get("CURRENT_VARIANT")));
    return flags;
  }

  // Xcode writes the overlay for every build of a project, before the
  // targets; it maps the headers and module maps in the products of the
  // frameworks to their sources, so that a header has one identity for
  // #import and modules. Measured for frameworks; the headers of libraries,
  // which Xcode lists as well, are left out.
  void writeOverlay() {
    std::map<std::string, std::vector<std::pair<std::string, std::string>>>
        roots;

    for (const auto &product : products) {
      for (const auto &header : product.second.productHeaders)
        roots[util::getDirName(header.first)].push_back(
            std::make_pair(util::getBaseName(header.first), header.second));
    }

    std::string content = "{\"case-sensitive\":\"false\",\"roots\":[";

    for (auto root = roots.begin(); root != roots.end(); ++root) {
      std::sort(root->second.begin(), root->second.end());
      content += std::string(root == roots.begin() ? "" : ",") +
                 "{\"contents\":[";

      for (size_t i = 0; i < root->second.size(); ++i)
        content += std::string(i ? "," : "") + "{\"external-contents\":" +
                   toJSONString(root->second[i].second) +
                   ",\"name\":" + toJSONString(root->second[i].first) +
                   ",\"type\":\"file\"}";

      content += "],\"name\":" + toJSONString(root->first) +
                 ",\"type\":\"directory\"}";
    }

    content += "],\"version\":0}";
    Step &step =
        addStep("WriteAuxiliaryFile", getTitlePath(getOverlayPath()));
    step.global = true;
    step.dir = table.get("PROJECT_FILE_PATH");
    step.content = content;
    step.outputs = {getOverlayPath()};
  }

  std::string getTriple(const settings::Table &archTable,
                        const std::string &arch) {
    return arch + "-apple-" + archTable.get("LLVM_TARGET_TRIPLE_OS_VERSION") +
           archTable.get("LLVM_TARGET_TRIPLE_SUFFIX");
  }

  // The directory of the products' headers comes in front of
  // HEADER_SEARCH_PATHS also when a project sets the setting without
  // $(inherited) (measured with an .xcconfig file).
  std::vector<std::string> getHeaderSearchPaths(const settings::Table &t) {
    std::vector<std::string> dirs;
    const std::string products = t.get("BUILT_PRODUCTS_DIR") + "/include";
    const bool addProducts =
        isYesByDefault(t, "ENABLE_DEFAULT_HEADER_SEARCH_PATHS");

    if (addProducts)
      dirs.push_back(products);

    for (const std::string &dir : getSearchPaths(t, "HEADER_SEARCH_PATHS")) {
      if (!addProducts || dir != products)
        dirs.push_back(dir);
    }

    return dirs;
  }

  // A build file of a phase, or nullptr if it does not exist or its
  // platform filters (platformFilter) exclude the platform of the build.
  // True if the pattern matches the path. A pattern with slashes is compared
  // with as many parts at the end of the path.
  static bool matchesPattern(std::string part, std::string rest) {
    for (;;) {
      const size_t slash = rest.rfind('/');
      const size_t patternSlash = part.rfind('/');

      if (!util::matchGlob(part.substr(patternSlash + 1),
                           rest.substr(slash + 1)))
        return false;

      if (patternSlash == std::string::npos)
        return true;

      // An absolute pattern needs the whole path.
      if (slash == std::string::npos || patternSlash == 0 || slash == 0)
        return slash == 0 && patternSlash == 0;

      rest.resize(slash);
      part.resize(patternSlash);
    }
  }

  static bool matchesPatterns(const std::vector<std::string> &patterns,
                              const std::string &path) {
    return std::any_of(patterns.begin(), patterns.end(),
                       [&path](const std::string &pattern) {
                         return matchesPattern(pattern, path);
                       });
  }

  static SourcePatterns getPatterns(const settings::Table &t) {
    return SourcePatterns{getList(t, "EXCLUDED_SOURCE_FILE_NAMES"),
                          getList(t, "INCLUDED_SOURCE_FILE_NAMES")};
  }

  static bool isExcluded(const std::string &path,
                         const SourcePatterns &patterns) {
    return matchesPatterns(patterns.excluded, path) &&
           !matchesPatterns(patterns.included, path);
  }

  // The architectures for which a source is left out: the settings can have
  // the condition arch=, which has no effect in other phases.
  std::vector<std::string> getExcludedArchs(const std::string &path) {
    std::vector<std::string> archs;

    for (const std::string &arch : getArchs(table)) {
      auto patterns = archPatterns.find(arch);

      if (patterns == archPatterns.end())
        patterns = archPatterns
                       .emplace(arch, getPatterns(getArchSettings(table, arch)))
                       .first;

      if (isExcluded(path, patterns->second))
        archs.push_back(arch);
    }

    return archs;
  }

  // The architectures that a rule for a source runs for.
  std::vector<std::string> getRuleArchs(const std::string &path) {
    const std::vector<std::string> excluded = getExcludedArchs(path);
    std::vector<std::string> archs = getArchs(table);
    archs.erase(std::remove_if(archs.begin(), archs.end(),
                               [&](const std::string &arch) {
                                 return std::find(excluded.begin(),
                                                  excluded.end(),
                                                  arch) != excluded.end();
                               }),
                archs.end());
    return archs;
  }

  // The files of a reference: those of a localized group, or the file.
  std::vector<std::string> getAllFiles(const std::string &reference) const {
    auto ref = project.fileReferences.find(reference);

    if (ref != project.fileReferences.end() &&
        ref->second.isa == "PBXVariantGroup")
      return ref->second.children;

    return {reference};
  }

  // Without those that EXCLUDED_SOURCE_FILE_NAMES leaves out.
  std::vector<std::string> getFiles(const std::string &reference) const {
    std::vector<std::string> files = getAllFiles(reference);
    const SourcePatterns patterns = getPatterns(table);
    files.erase(std::remove_if(files.begin(), files.end(),
                               [&](const std::string &file) {
                                 return isExcluded(getFilePath(file),
                                                   patterns);
                               }),
                files.end());
    return files;
  }

  // The same for the Compile Sources phase: without those that are left out
  // for every architecture.
  std::vector<std::string> getSourceFiles(const std::string &reference) {
    const size_t archs = getArchs(table).size();

    if (!archs)
      return getFiles(reference);

    std::vector<std::string> files = getAllFiles(reference);
    files.erase(std::remove_if(files.begin(), files.end(),
                               [&](const std::string &file) {
                                 return getExcludedArchs(getFilePath(file))
                                            .size() == archs;
                               }),
                files.end());
    return files;
  }

  // A build file for the platform of the target; null for one that is not
  // built.
  const project::BuildFile *findBuildFile(const std::string &id) const {
    const project::BuildFile *file = findPlatformFile(id);
    return file && !getFiles(file->fileRef).empty() ? file : nullptr;
  }

  const project::BuildFile *findSourceFile(const std::string &id) {
    const project::BuildFile *file = findPlatformFile(id);
    return file && !getSourceFiles(file->fileRef).empty() ? file : nullptr;
  }

  const project::BuildFile *findPlatformFile(const std::string &id) const {
    auto file = project.buildFiles.find(id);

    if (file == project.buildFiles.end())
      return nullptr;

    if (file->second.platformFilters.empty())
      return &file->second;

    const sdk::Platform *platform = build::getPlatform(table);

    for (const std::string &filter : file->second.platformFilters) {
      if (platform && filter == platform->platformFilter)
        return &file->second;
    }

    return nullptr;
  }

  // The rule with a script for a file, or nullptr.
  const project::BuildRule *
  findScriptRule(const project::FileReference &ref,
                 const std::string &path) const {
    const project::BuildRule *rule = findBuildRule(getType(ref), path);
    return rule && isScriptRule(*rule) && !path.empty() ? rule : nullptr;
  }

  // Turns a source of lex or yacc into the one that is compiled. Its flags
  // are for lex or yacc.
  static void runGenerator(Source &source) {
    source.origin = source.path;
    source.path = source.generated.output;
    source.language = source.generated.language;
    source.originFlags.swap(source.compilerFlags);
  }

  // The outputs of a rule that are compiled or linked.
  void addRuleOutputs(const project::BuildRule &rule, const Source &input,
                      std::vector<Source> &sources) {
    for (const RuleRun &run :
         planRuleScript(rule, input.path, input.compilerFlags,
                        getRuleArchs(input.path), table)) {
      for (const RuleOutput &output : run.outputs) {
        Source source = Source();
        source.path = output.path;
        source.arch = run.arch;
        source.excludedArchs = input.excludedArchs;
        source.compilerFlags = output.compilerFlags;
        source.language = getSuffix(output.path) == "o"
                              ? std::string("object")
                              : getLanguageOfType(project::getFileTypeByName(
                                    util::getBaseName(output.path)));

        if (getGeneratedSource(getLexYaccType(output.path), output.path, table,
                               source.generated))
          runGenerator(source);

        if (!source.language.empty())
          sources.push_back(source);
      }
    }
  }

  // Runs the scripts of the rules for the files of Compile Sources.
  void runRules(const project::BuildPhase &phase) {
    for (const std::string &fileID : phase.files) {
      const project::BuildFile *file = findSourceFile(fileID);

      if (!file)
        continue;

      auto ref = project.fileReferences.find(file->fileRef);

      if (ref == project.fileReferences.end())
        continue;

      const std::string path = getPath(project, table, ref->first);
      const project::BuildRule *rule = findScriptRule(ref->second, path);

      if (rule)
        addRuleSteps(*rule, path, file->compilerFlags, getRuleArchs(path));
    }
  }

  void addRuleSteps(const project::BuildRule &rule, const std::string &path,
                    const std::string &flags,
                    const std::vector<std::string> &archs) {
    for (RuleRun &run : planRuleScript(rule, path, flags, archs, table,
                                       context.scriptTools)) {
      noteToolPaths(run.note, "a build rule");

      for (const RuleOutput &output : run.outputs)
        run.step.title += getTitlePath(output.path) + " ";

      run.step.title += getTitlePath(path) + " normal " +
                        (run.arch.empty() ? "undefined_arch" : run.arch);
      steps.push_back(run.step);
    }
  }

  std::vector<Source> getSources() {
    std::vector<Source> sources;
    // "Compile Sources As" replaces the language of every source.
    const std::string language =
        getLanguageOfType(table.get("GCC_INPUT_FILETYPE"));
    bool sourcesPhase = false;

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if (phase->type != project::SOURCES)
        continue;

      sourcesPhase = true;

      for (const std::string &fileID : phase->files) {
        const project::BuildFile *file = findSourceFile(fileID);

        if (!file)
          continue;

        auto ref = project.fileReferences.find(file->fileRef);

        if (ref == project.fileReferences.end())
          continue;

        Source source;
        source.language = getLanguage(ref->second);
        source.path = getPath(project, table, ref->first);
        source.compilerFlags = file->compilerFlags;
        source.generated = GeneratedSource();
        source.excludedArchs = getExcludedArchs(source.path);
        const project::BuildRule *rule =
            findScriptRule(ref->second, source.path);

        if (rule) {
          addRuleOutputs(*rule, source, sources);
          continue;
        }

        if (!source.path.empty() &&
            getGeneratedSource(getType(ref->second), source.path, table,
                               source.generated)) {
          runGenerator(source);
        }

        if (source.language.empty() || source.path.empty())
          continue;

        if (!language.empty() && source.language != Swift)
          source.language = language;

        const auto same = [&source](const Source &other) {
          return other.path == source.path;
        };

        // Two steps would write one object, and it would be linked twice.
        if (std::none_of(sources.begin(), sources.end(), same)) {
          sources.push_back(source);
          continue;
        }

        const std::string warning =
            "warning: Skipping duplicate build file in Compile Sources build "
            "phase: " + source.path + " (in target '" + target.name +
            "' from project '" + project.name + "')";

        warn(warning);
      }
    }

    // The objects of the target link with the generated file in front. A
    if (!assetSymbols.swift.empty()) {
      Source source;
      source.language = Swift;
      source.path = assetSymbols.swift;
      source.generated = GeneratedSource();
      sources.push_back(source);
    }

    // Compile Sources phase without files gets it too, so such a target is
    // linked (measured with Xcode 27.3).
    if (sourcesPhase && table.get("VERSIONING_SYSTEM") == "apple-generic")
      sources.insert(sources.begin(),
                     Source{getVersionSource(), "c", std::string(),
                            std::string(), std::string(), GeneratedSource(),
                            std::string(), std::vector<std::string>()});

    return sources;
  }

  std::string getVersionSource() const {
    return util::joinPath(table.get("DERIVED_FILE_DIR"),
                          table.get("VERSION_INFO_FILE"));
  }

  // The source with the version of the product for agvtool and what(1).
  // Without an exact number in CURRENT_PROJECT_VERSION, Xcode does not
  // change the text either and the compiler reports it.
  void writeVersionSource() {
    if (getSources().empty() ||
        table.get("VERSIONING_SYSTEM") != "apple-generic")
      return;

    const std::string name =
        table.expand("$(VERSION_INFO_PREFIX)$(PRODUCT_NAME:c99extidentifier)");
    const std::string suffix = table.get("VERSION_INFO_SUFFIX");
    const std::string string = name + "VersionString" + suffix;
    const std::string number = name + "VersionNumber" + suffix;
    const std::string declaration = table.get("VERSION_INFO_EXPORT_DECL");
    // Only major and minor of 1.2.3 make a number.
    std::string version = table.get("CURRENT_PROJECT_VERSION");
    const size_t dot = version.find('.');

    if (dot == std::string::npos)
      version = (version.empty() ? "0" : version) + ".";
    else
      version = version.substr(0, version.find('.', dot + 1));

    Step &step =
        addStep("WriteAuxiliaryFile", getTitlePath(getVersionSource()));
    step.content = declaration + " extern const unsigned char " + string +
                   "[];\n" + declaration + " extern const double " + number +
                   ";\n\n" + declaration + " const unsigned char " + string +
                   "[] __attribute__ ((used)) = " +
                   table.get("VERSION_INFO_STRING") + " \"\\n\";\n" +
                   declaration + " const double " + number +
                   " __attribute__ ((used)) = (double)" + version + ";\n";
    step.outputs = {getVersionSource()};
  }

  // Sources with the same name but another suffix (plain.c, plain.cpp)
  // get the MD5 of their path in the name of the object, as in Apple's
  // log: plain-826bc5e7e12295bf27f5d9b4af2115af.o.
  std::string getObjectPath(const settings::Table &archTable,
                            const Source &source) {
    // A rule wrote the object itself.
    if (source.language == "object")
      return source.path;

    if (stemCounts.empty()) {
      const std::vector<Source> sources = getSources();

      for (const std::string &arch : getArchs(table)) {
        std::map<std::string, size_t> counts;
        bool swift = false;

        for (const Source &each : sources) {
          if (each.language == "object" || !isForArch(each, arch))
            continue;

          ++counts[getStem(each.path)];
          swift |= each.language == Swift;
        }

        // The files that swiftc writes for the module as a whole. parser.d
        // and Parser.d are one file on most volumes of a Mac.
        if (swift) {
          for (const std::string &stem :
               getSwiftModuleStems(table.get("TARGET_NAME"))) {
            for (auto &count : counts) {
              if (util::asciiLower(count.first) == util::asciiLower(stem))
                ++count.second;
            }
          }
        }

        for (const auto &count : counts) {
          size_t &largest = stemCounts[count.first];
          largest = std::max(largest, count.second);
        }
      }
    }

    const std::string stem = getStem(source.path);
    const std::string name =
        stemCounts[stem] > 1
            ? stem + "-" + util::toHex(util::toBytes(crypto::md5(source.path)))
            : stem;
    return util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                          name + ".o");
  }

  // The prefix header (GCC_PREFIX_HEADER) of a source in one of the
  // dialects of GCC_PFE_FILE_C_DIALECTS, as an absolute path. It is
  // included as it is; Xcode precompiles it with
  // GCC_PRECOMPILE_PREFIX_HEADER, which only saves time.
  std::string getPrefixHeader(const settings::Table &archTable,
                              const Source &source) const {
    const std::string header = archTable.get("GCC_PREFIX_HEADER");

    if (header.empty())
      return std::string();

    for (const std::string &dialect :
         getList(archTable, "GCC_PFE_FILE_C_DIALECTS")) {
      if (dialect == source.language)
        return platform::getAbsolutePath(
            header[0] == '/'
                ? header
                : util::joinPath(archTable.get("SRCROOT"), header));
    }

    return std::string();
  }

  // The program that a setting such as CC names in place of the tool that
  // xcrun finds, as in Xcode (findProgram()). Without such a program, the
  // build fails.
  Program getProgram(const settings::Table &archTable, const char *setting,
                     const char *tool) {
    Program program;
    const std::string value = archTable.get(setting);

    if (findProgram(value, table.get("SRCROOT"), tool, program))
      return program;

    // The origin of an .xcconfig file is "path:line".
    std::string origin = archTable.getOrigin(setting);

    if (!origin.empty() && origin[0] == '/')
      origin = "in " + origin;

    if (missingPrograms.insert(setting + value).second)
      addError(setting, std::string(setting) + " is '" + value + "'" +
                            (origin.empty() ? ""
                                            : " (set " + origin + ")") +
                            ", which is not a program that can run");

    return program;
  }

  static bool isForArch(const Source &source, const std::string &arch) {
    return (source.arch.empty() || source.arch == arch) &&
           std::find(source.excludedArchs.begin(), source.excludedArchs.end(),
                     arch) == source.excludedArchs.end();
  }

  // Runs lex or yacc, once for all architectures.
  void generate(const Source &source) {
    for (Step &step :
         planLexYacc(source.generated, source.origin,
                     table.expandList(source.originFlags), table)) {
      step.title = step.kind == "Rename"
                       ? getTitlePath(step.inputs[0]) + " " +
                             util::getBaseName(step.outputs[0])
                       : getTitlePath(source.origin);
      steps.push_back(step);
    }
  }

  void compile(const Source &source, const std::string &arch) {
    const settings::Table archTable = getArchSettings(table, arch);
    const std::string object = getObjectPath(archTable, source);
    const std::string base = object.substr(0, object.size() - 2);
    Language language = LANGUAGE_C;
    parseLanguage(source.language, language);
    const bool cxx = language == LANGUAGE_CXX || language == LANGUAGE_OBJCXX;
    // C++ uses CPLUSPLUS, and CC without it.
    const char *setting =
        cxx && !archTable.get("CPLUSPLUS").empty() ? "CPLUSPLUS" : "CC";
    const Program compiler = getProgram(archTable, setting, "clang");

    Step &step = addStep(
        "CompileC", getTitlePath(object) + " " + getTitlePath(source.path) +
                        " normal " + arch + " " + source.language +
                        " com.apple.compilers.llvm.clang.1_0.compiler");
    std::vector<std::string> &c = step.command;
    c = {"-target", getTriple(archTable, arch)};
    append(c, getCompilerOptions(archTable, language));
    append(c, getHeaderMapFlags(archTable));
    append(c, getSearchPathFlags(archTable));
    append(c, getOtherCompilerFlags(archTable, cxx));
    // Xcode keeps the order for a compiler that is set by its name alone,
    // such as CC=clang, and then uses no response file.
    const std::string name = archTable.get(setting);

    if (name.empty() || name.find('/') != std::string::npos)
      c = sortCompilerArguments(c);

    c.insert(c.begin(), {"-x", source.language});
    c.insert(c.begin(), compiler.command.begin(), compiler.command.end());
    append(c, archTable.expandList(source.compilerFlags));

    const std::string prefixHeader = getPrefixHeader(archTable, source);

    if (!prefixHeader.empty())
      append(c, {"-include", prefixHeader});

    // Definitions that Xcode leaves out of precompiled headers and passes
    // with each file, after the prefix header (measured with prefix-header,
    // with and without GCC_PRECOMPILE_PREFIX_HEADER).
    for (const std::string &definition : getList(
             archTable, "GCC_PREPROCESSOR_DEFINITIONS_NOT_USED_IN_PRECOMPS"))
      c.push_back("-D" + definition);

    append(c, getList(archTable, "GCC_OTHER_CFLAGS_NOT_USED_IN_PRECOMPS"));
    const std::vector<std::string> arguments = c;
    append(c, {"-MMD", "-MT", "dependencies", "-MF", base + ".d",
               "--serialize-diagnostics", base + ".dia", "-c", source.path,
               "-o", object});
    // The header maps and headers of the target come in finish().
    step.inputs = {source.path};

    if (!prefixHeader.empty())
      step.inputs.push_back(prefixHeader);

    if (!compiler.file.empty())
      step.inputs.push_back(compiler.file);
    step.outputs = {object};
    step.dependencyFile = base + ".d";

    if (isAnalyzed(archTable, source.language))
      // A copy: the step moves when the next one is added.
      analyze(source, arch, arguments, compiler.command.size(),
              std::vector<std::string>(step.inputs), getStem(object));
  }

  std::string getBridgingHeader(const settings::Table &archTable) const {
    const std::string header = archTable.get("SWIFT_OBJC_BRIDGING_HEADER");
    return header.empty() ? header : getSourcePath(header);
  }

  // The files that swiftc writes for a module have these names, next to the
  // objects.
  void checkSwiftNames() {
    const std::string module = getSwiftModuleName(table);
    const std::string header = getSwiftHeaderName(table);

    if (module.find('/') != std::string::npos)
      addError(target.name, "the name of the Swift module is '" + module +
                                "', which is a path");

    // One in a subdirectory works in Xcode 27.3, but not "../<name>".
    if (!header.empty() &&
        platform::getAbsolutePath("/" + header) != "/" + header)
      addError(target.name, "SWIFT_OBJC_INTERFACE_HEADER_NAME is '" + header +
                                "', which is not a name for a file in the "
                                "directory of the objects");

    // Xcode 27.3 does not find the module either, also if MODULEMAP_FILE has
    // the other name.
    if (swiftModule.importsObjC && module != table.get("PRODUCT_MODULE_NAME"))
      addError(target.name,
               "SWIFT_MODULE_NAME is '" + module +
                   "' and PRODUCT_MODULE_NAME '" +
                   table.get("PRODUCT_MODULE_NAME") +
                   "': the Swift sources of a framework import its "
                   "Objective-C headers as a module with the same name");
  }

  // Runs swiftc once for each architecture, with all Swift sources of the
  // target, and copies the module and the Objective-C header.
  void compileSwift(const std::vector<Source> &sources) {
    std::vector<std::string> archs;
    std::vector<Step> verifications;

    // swiftc reads its sources from a list with one path in each line.
    for (const Source &source : sources) {
      if (source.language == Swift &&
          source.path.find_first_of("\r\n") != std::string::npos)
        addError(target.name, "the path of the Swift source '" +
                                  getTitlePath(source.path) +
                                  "' has a line break");
    }

    for (const std::string &arch : getArchs(table)) {
      const settings::Table archTable = getArchSettings(table, arch);
      SwiftInputs inputs;

      for (const Source &source : sources) {
        if (source.language == Swift && isForArch(source, arch))
          inputs.sources.push_back(
              {source.path, getObjectPath(archTable, source)});
      }

      if (inputs.sources.empty())
        continue;

      inputs.arch = arch;
      inputs.triple = getTriple(archTable, arch);
      inputs.headerArguments = getHeaderMapFlags(archTable, /*swift=*/true);
      inputs.underlyingModule = swiftModule;
      append(inputs.headerArguments, getHeaderSearchFlags(archTable));
      inputs.moduleDirs = context.moduleDirs;
      inputs.bridgingHeader = getBridgingHeader(archTable);
      inputs.jobs = context.jobs;
      Step verification;
      const std::vector<Step> compile =
          planSwiftCompile(archTable, inputs, verification);

      if (!verification.command.empty())
        verifications.push_back(verification);

      steps.insert(steps.end(), compile.begin(), compile.end());
      archs.push_back(arch);
    }

    if (archs.empty())
      return;

    checkSwiftNames();

    for (const std::string &name : getIgnoredSwiftSettings(table))
      warn("warning: " + name + " has no effect, swiftc does not get it" +
           getWhere());

    const std::string header = getSwiftHeaderPath(table);

    if (!header.empty()) {
      useFrameworkDir(util::getDirName(header));

      // Clang finds the header in <framework>/Headers, a link that must not
      // wait for the end of the target: a script may stand in between.
      if (installsSwiftHeader(table) && hasVersions()) {
        linkVersion();
        // The name of the header can have a directory of its own.
        linkFolder(util::getBaseName(table.get("PUBLIC_HEADERS_FOLDER_PATH")));
      }

      steps.push_back(planSwiftHeader(table, archs, header));
    }

    const std::string dir = getSwiftModuleDir(table);

    if (!dir.empty()) {
      useFrameworkDir(util::getDirName(dir));

      for (const SwiftModuleFile &file :
           getSwiftModuleFiles(table, archs, dir))
        addRenamedCopy(file.source, file.destination).usesSwift = true;
    }

    // The interfaces are checked with the Swift header in place:
    // addHeaderInputs() makes the check wait for it.
    steps.insert(steps.end(), verifications.begin(), verifications.end());
  }

  // For a folder of the framework that gets a file. Other directories are
  // made by the step that writes into them.
  void useFrameworkDir(const std::string &dir) {
    const std::string wrapper = getWrapperDir();

    if (wrapper.empty() || !util::startsWith(dir, wrapper + "/"))
      return;

    makeLayoutDir(dir);
    usedDirs.insert(dir);
  }

  // The step of the static analyzer for a file that is compiled with
  // 'command', whose first 'programs' words name the compiler. Its result is
  // a property list; warnings are printed.
  void analyze(const Source &source, const std::string &arch,
               std::vector<std::string> command, size_t programs,
               std::vector<std::string> inputs,
               const std::string &name) {
    // CLANG_ANALYZER_EXEC names another program than the compiler's.
    const std::string exec = table.get("CLANG_ANALYZER_EXEC");

    if (!exec.empty() && exec != "clang") {
      const Program analyzer =
          getProgram(table, "CLANG_ANALYZER_EXEC", "clang");
      command.erase(command.begin(),
                    command.begin() + static_cast<long>(programs));
      command.insert(command.begin(), analyzer.command.begin(),
                     analyzer.command.end());

      if (!analyzer.file.empty())
        inputs.push_back(analyzer.file);
    }

    const std::string base = table.get("CLANG_ANALYZER_OUTPUT_DIR");
    const std::string dir = util::joinPath(
        base.empty() ? table.get("TARGET_TEMP_DIR") : getSourcePath(base),
        "StaticAnalyzer/" + project.name + "/" + target.name + "/normal/" +
            arch);
    const std::string plist = util::joinPath(dir, name + ".plist");
    const std::string dependencies = util::joinPath(dir, name + ".d");
    Step &step = addStep(getAnalyzeKind(table),
                         getTitlePath(source.path) + " normal " + arch);
    append(command, getAnalyzerFlags(table, source.language));
    append(command, {"-MMD", "-MT", "dependencies", "-MF", dependencies,
                     "--analyze", source.path, "-o", plist});
    step.command = command;
    step.inputs = inputs;
    step.outputs = {plist};
    step.dependencyFile = dependencies;
  }

  // What the build copies out of XCFrameworks, and where from, as a link
  // names the files.
  std::map<std::string, std::string> getXCFrameworkCopies() const {
    std::map<std::string, std::string> copies;

    for (const auto &entry : xcframeworks) {
      std::string product = entry.second.product;
      std::string source = entry.second.source;

      if (getSuffix(source) == "framework") {
        product = util::joinPath(product, getStem(product));
        source = util::joinPath(source, getStem(source));
      }

      copies[product] = source;
    }

    return copies;
  }

  // The flags of the files in the Frameworks phase. 'files' receives the
  // paths of the files, as far as they are known: the binary of a
  // framework, the library itself. 'staticOnly' is for libtool, which takes
  // the static libraries of the phase into the archive and nothing else.
  std::vector<std::string>
  getLinkedLibraries(std::vector<std::string> &files, bool staticOnly) {
    std::vector<std::string> flags;

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if (phase->type != project::FRAMEWORKS)
        continue;

      for (const std::string &fileID : phase->files) {
        const project::BuildFile *file = findBuildFile(fileID);

        if (!file)
          continue;

        auto ref = project.fileReferences.find(file->fileRef);

        if (ref == project.fileReferences.end())
          continue;

        const std::string foreign =
            getForeignProduct(ref->first, /*binary=*/true);
        const std::string path = getFilePath(ref->first);
        const std::string name =
            util::getBaseName(path.empty() ? ref->second.path : path);
        // The kind of the file is that of the reference, or that of the
        // library of an XCFramework.
        const std::string suffix = getSuffix(
            xcframeworks.count(ref->first) ? path : ref->second.path);
        // "Optional" in the Frameworks phase.
        bool weak =
            std::find(file->attributes.begin(), file->attributes.end(),
                      "Weak") != file->attributes.end();

        if (staticOnly) {
          if (foreign.empty() ? suffix != "a" : getSuffix(foreign) != "a")
            continue;

          if (weak)
            warn("warning: Product " + table.get("FULL_PRODUCT_NAME") +
                 " cannot weak-link static library " + name + getWhere());

          weak = false;
        }

        // Apple's xcodebuild links the products of other projects by path,
        // frameworks too.
        if (!foreign.empty()) {
          files.push_back(foreign);

          if (weak)
            flags.push_back("-weak_library");

          flags.push_back(foreign);
          continue;
        }

        if (!path.empty())
          files.push_back(suffix == "framework"
                              ? util::joinPath(path, getStem(name))
                              : path);

        if (suffix == "framework") {
          flags.push_back(weak ? "-weak_framework" : "-framework");
          flags.push_back(getStem(name));
        } else if (name.compare(0, 3, "lib") == 0 &&
                   (suffix == "a" || suffix == "dylib" || suffix == "tbd")) {
          flags.push_back((weak ? "-weak-l" : "-l") + getStem(name).substr(3));
        } else {
          if (weak)
            flags.push_back("-weak_library");

          flags.push_back(path.empty() ? name : path);
        }
      }
    }

    return flags;
  }

  // libtool gets -l<name> for a library of the Frameworks phase, as from
  // Xcode 27.3, and takes the first lib<name>.a of its -L directories, which
  // need not be the file of the phase. 'files' gets the path that it takes.
  void findLibtoolInputs(const settings::Table &archTable,
                         const std::vector<std::string> &command,
                         std::vector<std::string> &files) const {
    for (std::string &file : files) {
      const std::string name = util::getBaseName(file);

      if (!util::startsWith(name, "lib") || getSuffix(name) != "a" ||
          std::find(command.begin(), command.end(),
                    "-l" + getStem(name).substr(3)) == command.end())
        continue;

      for (const std::string &arg : command) {
        if (!util::startsWith(arg, "-L"))
          continue;

        std::string candidate = util::joinPath(arg.substr(2), name);

        if (!platform::isAbsolutePath(candidate))
          candidate = util::joinPath(archTable.get("SRCROOT"), candidate);

        // A product of the build may not be there yet.
        if (context.products.count(candidate) || util::pathExists(candidate)) {
          file = candidate;
          break;
        }
      }
    }
  }

  // The files that the options of the link name. A relative path is passed
  // as it is; the linker runs in SRCROOT.
  void addLinkInputs(const settings::Table &archTable,
                     std::vector<std::string> &inputs) {
    for (const char *setting : {"EXPORTED_SYMBOLS_FILE",
                                "UNEXPORTED_SYMBOLS_FILE", "ORDER_FILE"}) {
      const std::string file = archTable.get(setting);

      if (!file.empty())
        inputs.push_back(file[0] == '/'
                             ? file
                             : util::joinPath(archTable.get("SRCROOT"), file));
    }
  }

  // The file in which the linker or libtool lists what it reads.
  static std::string
  getLinkDependencyFile(const std::vector<std::string> &command) {
    auto arg = std::find(command.begin(), command.end(), "-dependency_info");

    while (arg != command.end() && ++arg != command.end()) {
      if (*arg != "-Xlinker")
        return *arg;
    }

    return std::string();
  }

  // Links the objects of one architecture into output.
  void link(const std::vector<Source> &sources, const std::string &arch,
            const std::string &output, bool single) {
    const settings::Table archTable = getArchSettings(table, arch);
    const std::string machOType = archTable.get("MACH_O_TYPE");
    // Without the suffix of a sanitizer that the objects' directory has.
    const std::string fileList =
        archTable.expand("$(OBJECT_FILE_DIR)-$(CURRENT_VARIANT)/"
                         "$(CURRENT_ARCH)/$(PRODUCT_NAME).LinkFileList");
    std::string objects;
    std::vector<Language> languages;
    bool hasSwift = false;

    for (const Source &source : sources) {
      if (!isForArch(source, arch))
        continue;

      if (source.language == Swift) {
        hasSwift = true;
      } else if (source.language != "object") {
        Language language = LANGUAGE_C;
        parseLanguage(source.language, language);
        languages.push_back(language);
      }

      objects += getObjectPath(archTable, source) + "\n";
    }

    Step &list = addStep("WriteAuxiliaryFile", getTitlePath(fileList));
    list.content = objects;
    list.outputs = {fileList};
    std::vector<std::string> inputs = {fileList};

    for (const Source &source : sources) {
      if (isForArch(source, arch))
        inputs.push_back(getObjectPath(archTable, source));
    }

    if (machOType == "staticlib") {
      const Program libtool = getProgram(archTable, "LIBTOOL", "libtool");

      if (!libtool.file.empty())
        inputs.push_back(libtool.file);

      // As for Ld, the title has no architecture if there is one.
      Step &step =
          addStep("Libtool", getTitlePath(output) + " normal" +
                               (single ? "" : " " + arch));
      step.outputs = {output};
      step.command = libtool.command;
      append(step.command, {"-static", "-arch_only", arch});

      if (isYesByDefault(archTable, "LIBTOOL_DETERMINISTIC_MODE"))
        step.command.push_back("-D");

      append(step.command, {"-syslibroot", archTable.get("SDKROOT")});

      for (const std::string &dir :
           getSearchPaths(archTable, "LIBRARY_SEARCH_PATHS"))
        step.command.push_back("-L" + dir);

      append(step.command, getLinkOptions(archTable, LINK_ARCHIVE));
      // Xcode 27.3 puts the static libraries before -dependency_info.
      const std::vector<std::string> libraries =
          getLinkedLibraries(inputs, /*staticOnly=*/true);
      step.command.insert(std::find(step.command.begin(), step.command.end(),
                                    "-dependency_info"),
                          libraries.begin(), libraries.end());
      append(step.command, {"-o", output});
      findLibtoolInputs(archTable, step.command, inputs);
      step.usesSwiftRuntime =
          hasSwift || linksSwiftLibrary(archTable, arch, /*staticOnly=*/true,
                                        step.command, context.products,
                                        getXCFrameworkCopies());

      if (step.usesSwiftRuntime)
        step.swiftLibraryArch = arch;

      addLinkInputs(archTable, inputs);
      step.inputs = inputs;
      step.dependencyFile = getLinkDependencyFile(step.command);
      return;
    }

    const Program linker = getLinker(archTable, arch, sources);

    if (!linker.file.empty())
      inputs.push_back(linker.file);

    // The log has no architecture in the title of the only Ld step
    // (measured with one architecture, link-opts).
    Step &step =
        addStep("Ld", getTitlePath(output) + " normal" +
                          (single ? "" : " " + arch));
    step.mappedDependencies = getOwnProductPaths();
    std::vector<std::string> &c = step.command;
    c = linker.command;

    if (isYesByDefault(archTable, "LD_DETERMINISTIC_MODE"))
      append(c, {"-Xlinker", "-reproducible"});

    append(c, {"-target", getTriple(archTable, arch)});
    settings::Table optionTable =
        hasSwift ? getSwiftLinkSettings(archTable) : archTable;
    addSanitizerRunpath(archTable, optionTable);
    append(c, getLinkOptions(optionTable, LINK_BEFORE_PATHS));

    // The directory of the eager linking stubs is only in the log; see
    // SKIPPED_ARGUMENT_REGEXES in tests/scripts/oracle-compare.py.
    if (machOType != "mh_object") {
      for (const std::string &dir :
           getSearchPaths(archTable, "LIBRARY_SEARCH_PATHS"))
        c.push_back("-L" + dir);
    }

    append(c, getFrameworkFlags(archTable));
    append(c, getLinkOptions(optionTable, LINK_AFTER_PATHS));
    std::string error;

    if (context.queryTools &&
        !removeRejectedLinkerOptions(getLinkQuery(linker, archTable, arch), c,
                                     error))
      step.error = "cannot ask the linker which options it takes: " + error;

    if (context.queryTools && machOType == "mh_object" &&
        rejectsObjectLinking(getLinkQuery(linker, archTable, arch), error))
      step.error = "the linker cannot write an object file (-r); ld64.lld "
                   "does not support it, the ld64 of cctools does";

    addLinkInputs(archTable, inputs);
    const std::string infoSection = getInfoSectionPath(archTable);

    if (!infoSection.empty()) {
      append(c, {"-sectcreate", "__TEXT", "__info_plist", infoSection});
      inputs.push_back(infoSection);
    }

    append(c, getLinkerDriverOptions(archTable, languages, hasSwift));
    // The Swift options go here, once it is known what is linked.
    const size_t swiftPosition = c.size();
    append(c, getLinkOptions(archTable, LINK_OTHER));

    // Test bundles of Swift also need this library of XCTest.
    if (isUnitTest() && isInSearchPaths({"LIBRARY_SEARCH_PATHS"},
                                        "libXCTestSwiftSupport.dylib"))
      append(c, {"-Xlinker", "-needed-lXCTestSwiftSupport",
                 "-lXCTestSwiftSupport"});

    if (!simulatedEntitlements.empty()) {
      const std::string der = simulatedEntitlements + ".der";
      append(c, {"-Xlinker", "-sectcreate", "-Xlinker", "__TEXT", "-Xlinker",
                 "__entitlements", "-Xlinker", simulatedEntitlements,
                 "-Xlinker", "-sectcreate", "-Xlinker", "__TEXT", "-Xlinker",
                 "__ents_der", "-Xlinker", der});
      append(inputs, {simulatedEntitlements, der});
    }

    append(c, getLinkedLibraries(inputs, /*staticOnly=*/false));

    // Only if Xcode signs the product (measured with ios-app for the iOS
    // simulator).
    if (isYes(archTable, "AD_HOC_CODE_SIGNING_ALLOWED") &&
        isYes(archTable, "CODE_SIGNING_ALLOWED") &&
        !getIdentity().empty() &&
        machOType != "mh_object")
      append(c, {"-Xlinker", "-no_adhoc_codesign"});

    // Without DYLIB_COMPATIBILITY_VERSION and DYLIB_CURRENT_VERSION in the
    // project, Apple's link line has neither option.
    if (machOType == "mh_dylib") {
      if (!archTable.get("DYLIB_COMPATIBILITY_VERSION").empty())
        append(c, {"-compatibility_version",
                   archTable.get("DYLIB_COMPATIBILITY_VERSION")});

      if (!archTable.get("DYLIB_CURRENT_VERSION").empty())
        append(c, {"-current_version", archTable.get("DYLIB_CURRENT_VERSION")});
    }

    append(c, {"-o", output});

    const bool swift =
        hasSwift || linksSwiftLibrary(archTable, arch, /*staticOnly=*/false, c,
                                      context.products, getXCFrameworkCopies());

    // A relocatable object gets the runtime with what links it.
    if (swift && machOType == "mh_object") {
      step.swiftLibraryArch = arch;
    } else if (swift) {
      const std::vector<std::string> options =
          getSwiftLinkOptions(archTable, arch, hasSwift, c);
      c.insert(c.begin() + static_cast<long>(swiftPosition), options.begin(),
               options.end());
      step.usesSwiftRuntime = true;
    }

    step.inputs = inputs;
    step.outputs = {output};
    step.dependencyFile = getLinkDependencyFile(c);
  }

  void compileAndLink(bool linkNow, bool &linked) {
    const std::vector<Source> sources = getSources();
    const std::vector<std::string> archs = getArchs(table);

    if (!linkNow) {
      for (const project::BuildPhase *phase :
           graph::getPhases(project, target)) {
        if (phase->type == project::SOURCES)
          runRules(*phase);
      }

      for (const Source &source : sources) {
        if (!source.origin.empty())
          generate(source);
      }

      compileSwift(sources);

      for (const Source &source : sources) {
        for (const std::string &arch : archs) {
          if (source.language != "object" && source.language != Swift &&
              isForArch(source, arch))
            compile(source, arch);
        }
      }

      return;
    }

    if (linked || sources.empty() || archs.empty() ||
        table.get("MACH_O_TYPE").empty())
      return;

    linked = true;
    const std::string product = util::joinPath(
        table.get("TARGET_BUILD_DIR"), table.get("EXECUTABLE_PATH"));
    makeLayoutDir(util::getDirName(product));

    if (archs.size() == 1) {
      link(sources, archs[0], product, /*single=*/true);
      generateDSYM(product);
      return;
    }

    std::vector<std::string> binaries;

    for (const std::string &arch : archs) {
      const settings::Table archTable = getArchSettings(table, arch);
      const std::string binary =
          util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                         "Binary/" + archTable.get("EXECUTABLE_NAME"));
      link(sources, arch, binary, /*single=*/false);
      binaries.push_back(binary);
    }

    std::string archList;

    for (const std::string &arch : archs)
      archList += (archList.empty() ? "" : "\\ ") + arch;

    Step &step =
        addStep("CreateUniversalBinary",
                getTitlePath(product) + " normal " + archList);
    step.command = {"xcrun", "lipo", "-create"};
    append(step.command, binaries);
    append(step.command, {"-output", product});
    step.inputs = binaries;
    step.outputs = {product};
    generateDSYM(product);
  }

  // Installed products are stripped.
  void strip() {
    if (!isYes(table, "DEPLOYMENT_POSTPROCESSING") ||
        !isYes(table, "STRIP_INSTALLED_PRODUCT"))
      return;

    const std::string binary = util::joinPath(table.get("TARGET_BUILD_DIR"),
                                              table.get("EXECUTABLE_PATH"));
    const std::string style = table.get("STRIP_STYLE");
    Step &step = addStep("Strip", getTitlePath(binary));
    step.command = {"xcrun", "strip", "-D"};

    if (style == "debugging")
      step.command.push_back("-S");
    else if (style == "non-global")
      step.command.push_back("-x");

    append(step.command, getList(table, "STRIPFLAGS"));
    step.command.push_back(binary);
    step.barrier = true;
    step.afterChanges = true;
  }

  // The program of a product such as a watch app of watchOS 2 is one of
  // Apple's and is not linked.
  bool addStubProgram(const build::ProductExtras &extras) {
    const std::vector<std::string> archs = getArchs(table);

    // As for a target with sources, there is no program then.
    if (archs.empty())
      return false;

    std::string source;
    std::string error;
    bool extract = false;

    if (!readStubProgram(table, extras.stubSetting, archs, source, extract,
                         error)) {
      addError(target.name, error);
      return false;
    }

    const std::string product = util::joinPath(
        table.get("TARGET_BUILD_DIR"), table.get("EXECUTABLE_PATH"));
    makeLayoutDir(util::getDirName(product));
    copyStubProgram(source, product, extract, archs);

    // What the archive gets: a folder of the product, or a copy next to the
    // intermediates.
    const char *folder =
        extras.stubFolder ? extras.stubFolder : extras.archiveFolder;

    if (folder) {
      const std::string dir = util::joinPath(
          extras.stubFolder ? getWrapperDir() : table.get("TARGET_TEMP_DIR"),
          folder);
      makeLayoutDir(dir);
      copyStubProgram(source,
                      util::joinPath(dir, extras.stubName), extract,
                      archs);
    }

    return true;
  }

  void copyStubProgram(const std::string &source,
                       const std::string &destination, bool extract,
                       const std::vector<std::string> &archs) {
    Step &step =
        addStep("CopyAndPreserveArchs", getTitlePath(destination));

    if (extract) {
      step.command = {"xcrun", "lipo", source, "-output", destination};

      for (const std::string &arch : archs)
        append(step.command, {"-extract", arch});
    } else {
      step.command = {"builtin-copyProgram", source, destination};
    }

    step.inputs = {source};
    step.outputs = {destination};
  }

  // The icons next to the program of a stub, which Xcode compiles with those
  // of the project.
  void addStubCatalog(const build::ProductExtras &extras) {
    const std::string catalog = util::joinPath(
        util::getDirName(table.get(extras.stubSetting)), extras.stubCatalog);

    if (!util::isDirectory(catalog)) {
      warn(std::string("warning: the icons '") + catalog +
           "' of the program are missing and are left out" + getWhere());
      return;
    }

    if (!compilesAssetCatalogs())
      return;

    if (assetCatalogs.empty()) {
      const std::string folder = util::joinPath(
          table.get("TARGET_BUILD_DIR"),
          table.get("UNLOCALIZED_RESOURCES_FOLDER_PATH"));
      makeLayoutDir(folder);
      assetCatalogPosition = steps.size();
      takeAssetCatalog(catalog, folder);
      return;
    }

    assetCatalogs.insert(assetCatalogs.begin(), catalog);
  }

  // Xcode checks that the watch app and its extension that a product embeds
  // fit it.
  void validateWatchContent() {
    const std::string infoPlist = util::joinPath(table.get("TARGET_BUILD_DIR"),
                                                 table.get("INFOPLIST_PATH"));

    for (const std::string &copied : watchContent) {
      Step &step = addStep("ValidateEmbeddedBinary", getTitlePath(copied));
      step.command = {"builtin-validateEmbeddedBinary", copied, infoPlist};
      step.inputs = {copied, infoPlist};
    }
  }

  void generateDSYM(const std::string &binary) {
    if (table.get("DEBUG_INFORMATION_FORMAT") != "dwarf-with-dsym" ||
        !isYesByDefault(table, "GCC_GENERATE_DEBUGGING_SYMBOLS") ||
        table.get("MACH_O_TYPE") == "staticlib" ||
        table.get("MACH_O_TYPE") == "mh_object")
      return;

    const std::string dsym = util::joinPath(table.get("DWARF_DSYM_FOLDER_PATH"),
                                            table.get("DWARF_DSYM_FILE_NAME"));
    Step &step = addStep("GenerateDSYMFile",
                         getTitlePath(dsym) + " " + getTitlePath(binary));
    step.command = {"xcrun", "dsymutil", binary, "-o", dsym};
    step.inputs = {binary};
    step.outputs = {dsym};
  }

  bool runsInThisBuild(const project::BuildPhase &phase) {
    return !phase.runOnlyForDeploymentPostprocessing ||
           isYes(table, "DEPLOYMENT_POSTPROCESSING");
  }

  // builtin-copy of Xcode: the options are those of the log. 'phase' is
  // true for a Copy Files phase, which also has -remove-static-executable,
  // and 'framework' for a framework in it.
  std::vector<std::string> getCopyCommand(const std::string &source,
                                          const std::string &dir, bool phase,
                                          bool framework) {
    static const struct {
      const char *setting;
      const char *name;
    } Folders[] = {
        {"REMOVE_CVS_FROM_RESOURCES", "CVS"},
        {"REMOVE_SVN_FROM_RESOURCES", ".svn"},
        {"REMOVE_GIT_FROM_RESOURCES", ".git"},
        {"REMOVE_HG_FROM_RESOURCES", ".hg"},
    };
    std::vector<std::string> c = {"builtin-copy", "-exclude", ".DS_Store"};

    for (const auto &folder : Folders) {
      if (isYes(table, folder.setting))
        append(c, {"-exclude", folder.name});
    }

    if (framework)
      append(c, {"-exclude", "Headers", "-exclude", "PrivateHeaders",
                 "-exclude", "Modules", "-exclude", "*.tbd"});

    // The program of the toolchain; the strip of Apple's toolchain is the
    // one that xcrun finds.
    if (isYes(table, "COPY_PHASE_STRIP"))
      append(c, {"-strip-unsigned-binaries", "-strip-deterministic",
                 "-strip-tool", "strip"});

    c.push_back("-resolve-src-symlinks");

    if (phase)
      c.push_back("-remove-static-executable");

    append(c, {source, dir});
    return c;
  }

  // A step that copies source into dir.
  Step &addCopy(const std::string &kind, const std::string &source,
                const std::string &dir, bool phase, bool framework) {
    const std::string destination =
        util::joinPath(dir, util::getBaseName(source));
    Step &step =
        addStep(kind, getTitlePath(destination) + " " + getTitlePath(source));
    step.command = getCopyCommand(source, dir, phase, framework);
    step.inputs = {source};
    step.outputs = {destination};
    step.copiesFiles = util::isRegularFile(source);
    return step;
  }

  // A step that copies the file source to another name.
  Step &addRenamedCopy(const std::string &source,
                       const std::string &destination) {
    Step &step = addStep("Copy", getTitlePath(destination) + " " +
                                     getTitlePath(source));
    step.command = getCopyCommand(source, destination, /*phase=*/false,
                                  /*framework=*/false);
    step.command.insert(step.command.end() - 2, "-rename");
    step.inputs = {source};
    step.outputs = {destination};
    step.copiesFiles = util::isRegularFile(source);
    return step;
  }

  void copyHeaders(const project::BuildPhase &phase) {
    for (const std::string &fileID : phase.files) {
      const project::BuildFile *file = findBuildFile(fileID);

      if (!file)
        continue;

      bool isPublic = false;
      bool isPrivate = false;

      for (const std::string &attribute : file->attributes) {
        isPublic |= attribute == "Public";
        isPrivate |= attribute == "Private";
      }

      const std::string folder = table.get(
          isPublic ? "PUBLIC_HEADERS_FOLDER_PATH"
                   : "PRIVATE_HEADERS_FOLDER_PATH");

      if ((!isPublic && !isPrivate) || folder.empty())
        continue;

      // An absolute folder (/usr/local/include of a library) is below
      // TARGET_BUILD_DIR, as in Apple's log.
      const std::string source =
          getPath(project, table, file->fileRef);
      // An installed one is below DSTROOT, also with SKIP_INSTALL.
      const std::string dir =
          folder[0] == '/' ? table.get(isDeployment() ? "INSTALL_ROOT"
                                                      : "TARGET_BUILD_DIR") +
                                 folder
                           : util::joinPath(table.get("TARGET_BUILD_DIR"),
                                            folder);

      // Apple's log has no MkDir for the headers of an absolute folder.
      if (folder[0] != '/')
        makeLayoutDir(dir);

      usedDirs.insert(dir);
      addCopy("CpHeader", source, dir, /*phase=*/false, /*framework=*/false);
    }
  }

  // The folder of a Copy Files phase; empty if it is not known.
  std::string getCopyDestination(const project::BuildPhase &phase) {
    static const struct {
      int spec;
      const char *setting;
    } Folders[] = {
        {project::WRAPPER, "WRAPPER_NAME"},
        {project::EXECUTABLES, "EXECUTABLE_FOLDER_PATH"},
        {project::RESOURCES_FOLDER, "UNLOCALIZED_RESOURCES_FOLDER_PATH"},
        {project::FRAMEWORKS_FOLDER, "FRAMEWORKS_FOLDER_PATH"},
        {project::SHARED_FRAMEWORKS, "SHARED_FRAMEWORKS_FOLDER_PATH"},
        {project::SHARED_SUPPORT, "SHARED_SUPPORT_FOLDER_PATH"},
        {project::PLUGINS, "PLUGINS_FOLDER_PATH"},
        {project::JAVA_RESOURCES, "JAVA_FOLDER_PATH"},
    };
    const std::string subpath = table.expand(phase.dstPath);

    if (phase.dstSubfolderSpec == project::ABSOLUTE_PATH)
      return table.get("INSTALL_ROOT") + subpath;

    if (phase.dstSubfolderSpec == project::PRODUCTS_DIRECTORY)
      return util::joinPath(table.get("BUILT_PRODUCTS_DIR"), subpath);

    for (const auto &folder : Folders) {
      if (phase.dstSubfolderSpec == folder.spec)
        return util::joinPath(
            util::joinPath(table.get("TARGET_BUILD_DIR"),
                           table.get(folder.setting)),
            subpath);
    }

    return std::string();
  }

  void copyFiles(const project::BuildPhase &phase) {
    std::string dir = getCopyDestination(phase);

    while (dir.size() > 1 && dir[dir.size() - 1] == '/')
      dir.erase(dir.size() - 1);

    if (dir.empty())
      return;

    // The log creates the folder of the bundle, not the subfolder (dstPath).
    std::string folder = dir;
    std::string subpath = table.expand(phase.dstPath);

    while (!subpath.empty() && subpath[subpath.size() - 1] == '/')
      subpath.erase(subpath.size() - 1);

    if (!subpath.empty() && dir.size() > subpath.size() &&
        dir.compare(dir.size() - subpath.size(), subpath.size(), subpath) ==
            0)
      folder = dir.substr(0, dir.size() - subpath.size() - 1);

    for (const std::string &fileID : phase.files) {
      const project::BuildFile *file = findBuildFile(fileID);

      if (!file)
        continue;

      for (const std::string &id : getFiles(file->fileRef))
        copyFile(phase, *file, id, folder, dir);
    }
  }

  // Copies one file of a Copy Files phase to dir, or to the .lproj folder in
  // dir if it is in one. The step for the layout creates folder.
  void copyFile(const project::BuildPhase &phase,
                const project::BuildFile &file, const std::string &id,
                const std::string &folder, std::string dir) {
    // An XCFramework embeds its library for the platform.
    const auto choice = xcframeworks.find(id);
    const bool fromXCFramework = choice != xcframeworks.end();
    const std::string source =
        fromXCFramework ? choice->second.source : getFilePath(id);

    if (source.empty())
      return;

    bool codeSign = false;
    bool removeHeaders = false;

    for (const std::string &attribute : file.attributes) {
      codeSign |= attribute == "CodeSignOnCopy";
      removeHeaders |= attribute == "RemoveHeadersOnCopy";
    }

    makeLayoutDir(folder);
    usedDirs.insert(folder);
    // A framework links XPCServices, which only a subfolder names.
    usedDirs.insert(dir);
    dir = addLanguage(dir, source);

    if (isYes(table, "APPLY_RULES_IN_COPY_FILES") &&
        copyPropertyList(source, dir))
      return;

    const std::string copied = util::joinPath(dir, util::getBaseName(source));
    Step &copy = addCopy("Copy", source, dir, /*phase=*/true, removeHeaders);

    // The host app lists the extensions and services that it embeds for
    // the privacy files. A framework with XPC services does not.
    if ((getSuffix(source) == "appex" || getSuffix(source) == "xpc") &&
        build::isApplication(table.get("PRODUCT_TYPE")))
      embeddedFrameworks.push_back(copied);

    if ((getSuffix(source) == "app" &&
         util::getBaseName(dir) == "Watch") ||
        (getSuffix(source) == "appex" &&
         table.get("PRODUCT_TYPE") ==
             "com.apple.product-type.application.watchapp2"))
      watchContent.push_back(copied);

    if (getSuffix(source) != "framework") {
      const auto dependency = context.provisioned.find(source);
      const bool signs =
          codeSign && dependency == context.provisioned.end() &&
          (hasCode(id) || (fromXCFramework && getSuffix(source) != "a"));

      // An app or extension with its own profile must fit the product.
      bool bound = false;

      if (getSuffix(source) == "appex" || getSuffix(source) == "app" ||
          getSuffix(source) == "xpc") {
        if (codeSign && dependency != context.provisioned.end())
          checkDependencySigner(copied, dependency->second);

        bound = checkEmbeddedProfile(
            source, copied, signs,
            dependency != context.provisioned.end());
      }

      if (signs)
        signCopy(copied, bound);

      return;
    }

    // Xcode copies a framework again in every build, signs the copy and the
    // product again and processes the Info.plist again (measured with
    // multi-target and embed).
    copy.always = true;
    copiesFramework = true;

    if (phase.dstSubfolderSpec == project::FRAMEWORKS_FOLDER)
      embeddedFrameworks.push_back(copied);

    if (codeSign)
      signCopy(copied, /*bound=*/false);
  }

  // The folder in dir for a copy of source: that of its language if source
  // is in a .lproj folder, otherwise dir.
  static std::string addLanguage(const std::string &dir,
                                 const std::string &source) {
    const std::string parent = util::getBaseName(util::getDirName(source));
    return getSuffix(parent) == "lproj" ? util::joinPath(dir, parent) : dir;
  }

  // True if Xcode signs the copies of a file: by its type, so not for a
  // "wrapper.plug-in", the type of bundles that no target builds.
  bool hasCode(const std::string &id) const {
    const auto ref = project.fileReferences.find(id);

    if (ref == project.fileReferences.end())
      return false;

    const std::string &type = ref->second.fileType();
    return util::startsWith(type, "compiled.mach-o") ||
           type == "wrapper.application" || type == "wrapper.app-extension" ||
           type == "wrapper.extensionkit-extension" ||
           type == "wrapper.cfbundle" || type == "wrapper.xpc-service";
  }

  // The identity of this target: what codesign gets and the SHA-1 of the
  // certificate, which is empty for an ad hoc signature or one that is not
  // looked up.
  void getSigner(std::string &argument, std::string &fingerprint) {
    argument = provisioning.found ? provisioning.identity : getIdentity();
    fingerprint = provisioning.found ? provisioning.fingerprint
                                     : std::string();

    if (provisioning.found || !context.signing ||
        !context.signing->resolvesIdentities() || argument.empty() ||
        argument == "-")
      return;

    signing::IdentityRequest request;
    request.selector = argument;
    request.keychains =
        signing::getKeychains(getList(table, "OTHER_CODE_SIGN_FLAGS"));
    request.macOS = table.get("PLATFORM_NAME") == "macosx";
    std::string found, sha1, ignored;

    // Without one, codesign tells why.
    if (signing::resolveIdentity(request, found, sha1, ignored)) {
      argument = found;
      fingerprint = sha1;
    }
  }

  // Adds a step that fails the build.
  void addCopyError(const std::string &path, const std::string &error) {
    Step &step = addStep("CheckEmbeddedProfile", getTitlePath(path));
    step.command = {"builtin-checkEmbeddedProfile", path, "keep"};
    step.error = error;
    step.barrier = true;
    step.afterChanges = true;
  }

  // A dependency keeps its signature: it must be of the team of the product,
  // and another certificate of that team is worth a warning.
  void checkDependencySigner(const std::string &copied,
                             const BuildContext::Provisioned &signer) {
    std::string team = provisioning.found ? provisioning.team
                                          : table.get("DEVELOPMENT_TEAM");

    if (team.empty())
      team = signing::getSpecifierTeam(
          table.get("PROVISIONING_PROFILE_SPECIFIER"));

    if (!team.empty() && !signer.team.empty() && team != signer.team) {
      addCopyError(copied, util::getBaseName(copied) +
                               " is signed by the team " + signer.team +
                               ", the product by " + team + ".");
      return;
    }

    std::string argument, fingerprint;
    getSigner(argument, fingerprint);

    if (!fingerprint.empty() && !signer.fingerprint.empty() &&
        fingerprint != signer.fingerprint)
      warn("warning: " + util::getBaseName(copied) +
           " is signed with another certificate than the product" +
           getWhere());
  }

  // The check of the profile that a copied bundle has embedded: it must not
  // have expired, and one that is signed again (resigned) needs the identity
  // of this signature in it. Returns whether the signature is bound to that.
  bool checkEmbeddedProfile(const std::string &source,
                            const std::string &copied, bool resigned,
                            bool dependency) {
    const std::string identity = getIdentity();
    const bool signs = resigned && isYes(table, "CODE_SIGNING_ALLOWED") &&
                       !identity.empty();
    const bool embedded =
        util::pathExists(source + "/embedded.mobileprovision") ||
        util::pathExists(source + "/Contents/embedded.provisionprofile");

    if (!context.signing || isSimulator() ||
        (!embedded && !dependency && !provisioning.found))
      return false;

    checksDevices = true;
    std::string argument, fingerprint;

    if (signs)
      getSigner(argument, fingerprint);

    Step &step = addStep("CheckEmbeddedProfile", getTitlePath(copied));
    step.command = {"builtin-checkEmbeddedProfile", copied,
                    signs ? "resign" : "keep"};
    step.content = fingerprint + "\n";
    step.barrier = true;
    step.afterChanges = true;
    return signs && embedded;
  }

  // Signs again what a flag of --deep would sign with the identity and
  // entitlements of the product: an error if there is code with a profile.
  void checkDeepSigning(const std::string &path) {
    if (!signing::hasDeepFlag(getList(table, "OTHER_CODE_SIGN_FLAGS")))
      return;

    Step &step = addStep("CheckDeepSigning", getTitlePath(path));
    step.command = {"builtin-checkDeepSigning", path};
    step.barrier = true;
    step.afterChanges = true;
  }

  // The app and its extensions, and apart from them those for the watch,
  // must have a device in common.
  void checkProductDevices(const std::string &path) {
    if (!checksDevices || isSimulator() ||
        !build::isApplication(table.get("PRODUCT_TYPE")))
      return;

    Step &step = addStep("CheckProductDevices", getTitlePath(path));
    step.command = {"builtin-checkProductDevices", path};

    for (const std::string &device : context.signing->getDestinationDevices(
             table.get("PLATFORM_NAME")))
      step.content += "main " + device + "\n";

    for (const std::string &device :
         context.signing->getDestinationDevices("watchos"))
      step.content += "watch " + device + "\n";

    step.barrier = true;
    step.afterChanges = true;
  }

  // The names of the libraries of the sanitizers that Xcode copies into the
  // product, such as "ubsan". CLANG_*_SANITIZER alone does not copy any.
  // With the stable ABI of ENABLE_SYSTEM_SANITIZERS, the system has the
  // library of ASan.
  static std::vector<std::string>
  getSanitizers(const settings::Table &archTable) {
    std::vector<std::string> names;

    if (archTable.isYes("ENABLE_UNDEFINED_BEHAVIOR_SANITIZER"))
      names.push_back("ubsan");

    if (archTable.isYes("ENABLE_ADDRESS_SANITIZER") &&
        !archTable.isYes("ENABLE_SYSTEM_SANITIZERS"))
      names.push_back("asan");

    if (archTable.isYes("ENABLE_THREAD_SANITIZER"))
      names.push_back("tsan");

    return names;
  }

  // The products that get the libraries (measured with Xcode 27.3): not
  // frameworks, libraries, plain bundles and tools.
  bool takesSanitizerLibraries() const {
    const std::string type = table.get("PRODUCT_TYPE");

    if (build::isApplication(type))
      return true;

    for (const char *name : {"app-extension", "extensionkit-extension",
                             "xpc-service", "bundle.unit-test"}) {
      if (type == std::string("com.apple.product-type.") + name)
        return true;
    }

    return false;
  }

  // Only apps get an rpath to them, also for the ASan of the system.
  // Extensions and services have those of the project, unit test bundles one
  // by default.
  void addSanitizerRunpath(const settings::Table &archTable,
                           settings::Table &linkTable) const {
    if (!build::isApplication(table.get("PRODUCT_TYPE")) ||
        (getSanitizers(archTable).empty() &&
         !archTable.isYes("ENABLE_ADDRESS_SANITIZER")))
      return;

    const std::string runpath =
        table.get("PLATFORM_NAME") == "macosx"
            ? "@executable_path/../Frameworks"
            : "@executable_path/Frameworks";
    const std::vector<std::string> runpaths =
        linkTable.getList("LD_RUNPATH_SEARCH_PATHS");

    if (std::find(runpaths.begin(), runpaths.end(), runpath) == runpaths.end())
      linkTable.push("LD_RUNPATH_SEARCH_PATHS", "$(inherited) " + runpath);
  }

  // The <os> of libclang_rt.<sanitizer>_<os>_dynamic.dylib.
  std::string getRuntimeOS() const {
    static const std::pair<const char *, const char *> Names[] = {
        {"macosx", "osx"},        {"iphoneos", "ios"},
        {"iphonesimulator", "iossim"}, {"appletvos", "tvos"},
        {"appletvsimulator", "tvossim"}, {"watchos", "watchos"},
        {"watchsimulator", "watchossim"}, {"xros", "xros"},
        {"xrsimulator", "xrossim"},
    };
    const std::string platform = table.get("PLATFORM_NAME");

    for (const auto &name : Names) {
      if (platform == name.first)
        return name.second;
    }

    return platform;
  }

  // The program that links the objects of one architecture.
  Program getLinker(const settings::Table &archTable, const std::string &arch,
                    const std::vector<Source> &sources) {
    bool cxx = false;

    for (const Source &source : sources) {
      cxx |= isForArch(source, arch) && (source.language == "c++" ||
                                         source.language == "objective-c++");
    }

    return getProgram(archTable, cxx ? "LDPLUSPLUS" : "LD",
                      cxx ? "clang++" : "clang");
  }

  LinkQuery getLinkQuery(const Program &linker,
                         const settings::Table &archTable,
                         const std::string &arch) {
    LinkQuery link;
    link.command = linker.command;
    link.dir = table.get("SRCROOT");
    const std::string sdk = table.get("SDKROOT");

    if (!arch.empty())
      append(link.command, {"-target", getTriple(archTable, arch)});

    if (!sdk.empty()) {
      append(link.command, {"-isysroot", sdk});
      link.environment.push_back("SDKROOT=" + sdk);
    }

    // What selects the toolchain, the linker and the runtime libraries.
    const std::vector<std::string> options =
        getLinkOptions(archTable, LINK_OTHER);

    for (size_t i = 0; i < options.size(); ++i) {
      if (util::startsWith(options[i], "-Xarch_")) {
        // The next argument is only for that architecture.
        if (options[i].substr(7) != arch)
          ++i;
      } else if (options[i] == "-Xlinker") {
        ++i;
      } else if ((options[i] == "-B" || options[i] == "-resource-dir") &&
                 i + 1 < options.size()) {
        append(link.command, {options[i], options[i + 1]});
        ++i;
      } else {
        for (const char *prefix : {"-B", "-fuse-ld=", "--ld-path=",
                                   "-resource-dir=", "--gcc-toolchain="}) {
          if (util::startsWith(options[i], prefix))
            link.command.push_back(options[i]);
        }
      }
    }

    return link;
  }

  // The library for the architectures with this sanitizer, from the compilers
  // that link them; each must have one. Empty with a message in error if none
  // of those has all the architectures.
  std::string findSanitizerLibrary(const std::string &name,
                                   const std::vector<std::string> &archs,
                                   std::string &error) {
    const std::vector<Source> sources = getSources();
    std::vector<std::string> libraries;
    std::vector<std::string> wanted;
    std::string list;

    for (const std::string &arch : archs) {
      const settings::Table archTable =
          arch.empty() ? table : getArchSettings(table, arch);
      const Program linker = getLinker(archTable, arch, sources);
      libraries.push_back(findRuntimeLibrary(
          getLinkQuery(linker, archTable, arch), name, error));

      if (!error.empty()) {
        error = "cannot ask the compiler for " + name + ": " + error;
        return std::string();
      }

      if (libraries.back().empty()) {
        error = "the compiler has no " + name +
                ", which the sanitizer needs; see compiler-rt";
        return std::string();
      }

      if (!arch.empty()) {
        wanted.push_back(arch);
        list += " " + arch;
      }
    }

    for (const std::string &library : libraries) {
      if (hasArchitectures(library, wanted))
        return library;
    }

    error = "the compiler has no " + name + " for all of" + list;
    return std::string();
  }

  // Xcode copies the sanitizer libraries of its compiler into Frameworks and
  // signs them.
  void copySanitizerLibraries() {
    const std::string folder = table.get("FRAMEWORKS_FOLDER_PATH");

    if (!takesSanitizerLibraries() || folder.empty())
      return;

    const std::string dir =
        util::joinPath(table.get("TARGET_BUILD_DIR"), folder);
    std::vector<std::string> archs = getArchs(table);

    // Without any, Xcode still copies them.
    if (archs.empty())
      archs.push_back(std::string());

    // The architectures that use each sanitizer.
    std::map<std::string, std::vector<std::string>> sanitizers;

    for (const std::string &arch : archs) {
      for (const std::string &sanitizer : getSanitizers(
               arch.empty() ? table : getArchSettings(table, arch)))
        sanitizers[sanitizer].push_back(arch);
    }

    for (const char *sanitizer : {"ubsan", "asan", "tsan"}) {
      const std::vector<std::string> &users = sanitizers[sanitizer];

      if (users.empty())
        continue;

      const std::string name = std::string("libclang_rt.") + sanitizer + "_" +
                               getRuntimeOS() + "_dynamic.dylib";
      std::string error;
      // Where it comes from is only known after asking the compiler.
      const std::string library =
          context.queryTools ? findSanitizerLibrary(name, users, error)
                             : name;

      if (library.empty()) {
        Step &step = addStep("Copy", getTitlePath(util::joinPath(dir, name)));
        step.command = {"builtin-copy", name, dir};
        step.error = error;
        continue;
      }

      makeLayoutDir(dir);
      usedDirs.insert(dir);
      addCopy("Copy", library, dir, /*phase=*/true, /*framework=*/false);
      signCopy(util::joinPath(dir, name), /*bound=*/false);
    }
  }

  // Removes the options that Xcode passes by default, or for a setting of its
  // own, and that the linker of this link does not take, as ld64 711 or
  // ld64.lld do with some of them. OTHER_LDFLAGS is not part of arguments.
  // False with a message in error if the linker cannot be asked.
  bool removeRejectedLinkerOptions(const LinkQuery &link,
                                   std::vector<std::string> &arguments,
                                   std::string &error) {
    for (size_t i = 0; i + 1 < arguments.size();) {
      const std::string &option = arguments[i + 1];
      bool rejected = false;

      if (arguments[i] == "-Xlinker" &&
          (option == "-reproducible" ||
           option == "-no_warn_duplicate_libraries" ||
           option == "-warn_duplicate_libraries" ||
           option == "-make_mergeable" ||
           option == "-add_mergeable_debug_hook"))
        rejected = rejectsLinkerOption(link, option, error);

      if (!error.empty())
        return false;

      if (rejected) {
        const auto first = arguments.begin() + static_cast<long>(i);
        arguments.erase(first, first + 2);
      } else {
        ++i;
      }
    }

    return true;
  }

  // Signs a file or bundle that was copied into the product. The signature
  // is that of the version folder of a macOS framework. A product with a
  // profile signs all its code with the identity that was found for it, and a
  // copy with a profile of its own (bound) the one that was checked against
  // it.
  void signCopy(const std::string &copied, bool bound) {
    std::string identity =
        provisioning.found ? provisioning.identity : getIdentity();
    std::string fingerprint = provisioning.fingerprint;

    // A file with another identity at the same path signs again.
    if (!provisioning.found && (bound || util::isRegularFile(identity)))
      getSigner(identity, fingerprint);

    if (!isYes(table, "CODE_SIGNING_ALLOWED") || identity.empty())
      return;

    const std::string path =
        getSuffix(copied) == "framework" &&
                table.get("PLATFORM_NAME") == "macosx"
            ? util::joinPath(copied,
                             "Versions/" + table.get("FRAMEWORK_VERSION"))
            : copied;
    checkDeepSigning(path);
    Step &step = addStep("CodeSign", getTitlePath(path));
    step.command = {"codesign", "--force", "--sign", identity};
    append(step.command, getList(table, "OTHER_CODE_SIGN_FLAGS"));

    if (provisioning.found || bound)
      step.error = getOverrideError();

    step.toolIdentity = fingerprint;

    if (isYes(table, "ENABLE_HARDENED_RUNTIME") && !isSimulator())
      append(step.command, {"-o", "runtime"});

    if (!isYes(table, "DEPLOYMENT_POSTPROCESSING"))
      step.command.push_back("--timestamp=none");

    append(step.command, {"--preserve-metadata=identifier,entitlements,flags",
                    "--generate-entitlement-der",
                    "--strip-disallowed-xattrs", path});
    step.barrier = true;
    step.afterChanges = true;

    if (bound && !fingerprint.empty())
      checkSignature(path, "certificate leaf = H\"" + fingerprint + "\"");
  }

  // The steps of Xcode's rules for .plist, .strings and .stringsdict files,
  // which can convert them; false for other files.
  bool copyPropertyList(const std::string &source, const std::string &dir) {
    const std::string name = util::getBaseName(source);
    const std::string suffix = getSuffix(name);
    const bool strings = suffix == "strings" || suffix == "stringsdict";

    if (!strings && suffix != "plist")
      return false;

    Step &step = addStep(strings ? "CopyStringsFile" : "CopyPlistFile",
                         getTitlePath(util::joinPath(dir, name)) + " " +
                             getTitlePath(source));

    if (strings) {
      const std::string encoding = table.get("STRINGS_FILE_OUTPUT_ENCODING");
      step.command = {"builtin-copyStrings", "--validate",
                      "--outputencoding",
                      encoding.empty() ? "UTF-16" : encoding,
                      "--outfilename", name};
    } else {
      step.command = {"builtin-copyPlist"};

      const std::string format = table.get("PLIST_FILE_OUTPUT_FORMAT");

      if (format == "binary" || format == "XML")
        append(step.command,
               {"--convert", format == "XML" ? "xml1" : "binary1"});
    }

    append(step.command, {"--outdir", dir, "--", source});
    step.inputs = {source};
    step.outputs = {util::joinPath(dir, name)};
    return true;
  }

  // The files of a Resources phase. The files of a localized group go to
  // the .lproj folder that they are in.
  void copyResource(const std::string &id) {
    const std::string source = getPath(project, table, id);

    if (source.empty())
      return;

    const std::string folder =
        util::joinPath(table.get("TARGET_BUILD_DIR"),
                       table.get("UNLOCALIZED_RESOURCES_FOLDER_PATH"));
    const std::string dir = addLanguage(folder, source);
    makeLayoutDir(folder);
    usedDirs.insert(folder);

    if (util::endsWith(source, ".xcstrings")) {
      compileStringCatalog(source, folder);
      return;
    }

    if (util::endsWith(source, ".xcassets")) {
      if (compilesAssetCatalogs()) {
        takeAssetCatalog(source, folder);
        return;
      }

      takeAppIcon(source, folder);
    }

    if (!copyPropertyList(source, dir))
      addCopy("CpResource", source, dir, /*phase=*/false, /*framework=*/false);
  }

  // A string catalog becomes .strings and .stringsdict files in the
  // directory of intermediate files, which are copied like those of a
  // localized group.
  void compileStringCatalog(const std::string &source,
                            const std::string &folder) {
    const std::string temp = table.get("TARGET_TEMP_DIR");
    std::vector<resources::LanguageTables> tables;
    std::vector<std::string> found;
    std::string error;
    Step &step = addStep("CompileXCStrings",
                         getTitlePath(temp) + "/ " + getTitlePath(source));
    step.command = {"builtin-xcstringstool", "compile", "--output-directory",
                    temp, source};
    step.inputs = {source};

    if (!readStringCatalog(source, tables, found, error)) {
      step.error = error;
      return;
    }

    step.outputs = getStringCatalogFiles(source, temp, tables);

    for (const std::string &warning : found)
      warn(warning + " (in target '" + target.name + "' from project '" +
           project.name + "')");

    const std::vector<std::string> files = step.outputs;

    for (const std::string &file : files)
      copyPropertyList(file, addLanguage(folder, file));
  }

  // The app icon set that the target names, if it makes an app and this
  // catalog has it; empty otherwise.
  std::string findAppIcon(const std::string &catalog) const {
    const std::string name = table.get("ASSETCATALOG_COMPILER_APPICON_NAME");

    if (name.empty() || !build::isApplication(table.get("PRODUCT_TYPE")))
      return std::string();

    return findIconSet(catalog, name);
  }

  void takeAppIcon(const std::string &catalog, const std::string &folder) {
    const std::string set = findAppIcon(catalog);

    if (set.empty() || !appIconPlist.empty())
      return;

    const std::string name = table.get("ASSETCATALOG_COMPILER_APPICON_NAME");
    std::vector<std::string> found;
    std::string error;
    const resources::IconSelection selection =
        selectIconFiles(set, name, table, found, error);

    for (const std::string &warning : found)
      warn(warning + " (in target '" + target.name + "' from project '" +
           project.name + "')");

    if (error.empty() && selection.files.empty())
      return;

    appIconPlist = util::joinPath(table.get("TARGET_TEMP_DIR"),
                                  "assetcatalog_generated_info.plist");
    Step &step = addStep("CompileAssetCatalog",
                         getTitlePath(folder) + " " + getTitlePath(catalog));
    step.command = {"builtin-actool", catalog, "--compile", folder,
                    "--app-icon", name, "--output-partial-info-plist",
                    appIconPlist};
    step.error = error;
    step.inputs = {util::joinPath(set, "Contents.json")};

    for (const resources::IconSelection::File &file : selection.files)
      step.inputs.push_back(util::joinPath(set, file.source));

    step.outputs = getIconOutputs(selection, name, folder);
    step.outputs.push_back(appIconPlist);
  }

  // Without an actool, only the app icon is taken from a catalog, and the
  // catalog is copied.
  const ExternalProgram &getAssetCompiler() {
    if (assetCompilerKnown || !context.external || !hasAssetCompiler(table))
      return assetCompiler;

    assetCompilerKnown = true;
    std::vector<std::string> notes;
    assetCompiler = context.external->findAssetCompiler(table, notes);

    for (const std::string &note : notes) {
      if (context.external->isFirstTime(note))
        warn(note);
    }

    return assetCompiler;
  }

  bool compilesAssetCatalogs() {
    const ExternalProgram::Status status = getAssetCompiler().status;
    return status == ExternalProgram::FOUND ||
           status == ExternalProgram::INVALID;
  }

  // Xcode generates the symbols of the catalogs before it compiles the
  // sources, so that the catalogs are looked up before the phases run.
  void findAssetSymbols() {
    if (!wantsAssetSymbols(table))
      return;

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if (phase->type != project::RESOURCES || !runsInThisBuild(*phase))
        continue;

      for (const std::string &fileID : phase->files) {
        const project::BuildFile *file = findBuildFile(fileID);

        if (!file)
          continue;

        for (const std::string &id : getFiles(file->fileRef)) {
          const std::string path = getPath(project, table, id);
          auto ref = project.fileReferences.find(id);

          if (!util::endsWith(path, ".xcassets") ||
              (ref != project.fileReferences.end() &&
               findScriptRule(ref->second, path)) ||
              std::find(assetSymbols.catalogs.begin(),
                        assetSymbols.catalogs.end(),
                        path) != assetSymbols.catalogs.end())
            continue;

          assetSymbols.catalogs.push_back(path);
        }
      }
    }

    const std::vector<Source> sources = getSources();

    if (assetSymbols.catalogs.empty() || sources.empty() ||
        !compilesAssetCatalogs() ||
        getAssetCompiler().status != ExternalProgram::FOUND)
      return;

    const std::string dir = table.get("DERIVED_FILE_DIR");
    assetSymbols.generate = true;
    assetSymbols.header = util::joinPath(dir, "GeneratedAssetSymbols.h");
    assetSymbols.index =
        util::joinPath(dir, "GeneratedAssetSymbols-Index.plist");

    const auto isSwift = [](const Source &source) {
      return source.language == Swift;
    };
    if (std::any_of(sources.begin(), sources.end(), isSwift))
      assetSymbols.swift = util::joinPath(dir, "GeneratedAssetSymbols.swift");
  }

  void takeAssetCatalog(const std::string &catalog,
                        const std::string &folder) {
    if (std::find(assetCatalogs.begin(), assetCatalogs.end(), catalog) ==
        assetCatalogs.end())
      assetCatalogs.push_back(catalog);

    assetCatalogFolder = folder;
  }

  // Xcode compiles the catalogs in the Resources phase, so that the scripts
  // after it see them. storyboardLinks: a step was inserted before.
  void compileAssetCatalogs(bool storyboardLinks) {
    if (assetCatalogs.empty())
      return;

    const ExternalProgram &program = getAssetCompiler();
    size_t position = assetCatalogPosition;

    if (storyboardLinks && storyboardPosition <= position)
      ++position;

    if (program.status == ExternalProgram::INVALID) {
      addStep("CompileAssetCatalog", getTitlePath(assetCatalogFolder)).error =
          program.error;
      return;
    }

    std::string appIcon;

    // The extension of an iMessage app has an icon of its own.
    if (build::isApplication(table.get("PRODUCT_TYPE")) ||
        table.get("PRODUCT_TYPE") ==
            "com.apple.product-type.app-extension.messages")
      appIcon = table.get("ASSETCATALOG_COMPILER_APPICON_NAME");

    // The default icon of a stub is in the catalog next to its program.
    const build::ProductExtras *extras =
        build::getProductExtras(table.get("PRODUCT_TYPE"));

    if (extras && extras->stubIcon && appIcon == extras->stubIcon &&
        !util::isDirectory(util::joinPath(
            util::getDirName(table.get(extras->stubSetting)),
            extras->stubCatalog)))
      appIcon.clear();

    appIconPlist = util::joinPath(table.get("TARGET_TEMP_DIR"),
                                  "external/assets/partial.plist");
    steps.insert(steps.begin() + static_cast<long>(position),
                 planAssetCatalogs(assetCatalogs, table, program,
                                   assetCatalogFolder, appIcon,
                                   appIconPlist));
  }

  static bool isInterfaceType(const std::string &type) {
    return type == "file.xib" || type == "file.storyboard";
  }

  // The program that compiles interface files; OFF unless the user asked for
  // one. Each problem is reported once.
  const ExternalProgram &getInterfaceProgram() {
    if (interfaceProgramKnown || !context.external)
      return interfaceProgram;

    interfaceProgramKnown = true;
    std::vector<std::string> notes;
    interfaceProgram =
        context.external->find(InterfaceBuilderTool, table, notes);
    const std::string tool = InterfaceBuilderTool.name;

    if (interfaceProgram.status == ExternalProgram::NOT_FOUND)
      notes.push_back("note: no '" + tool + "' found; one with Apple's "
                      "command line would be used (xcrun, PATH or " +
                      InterfaceBuilderTool.setting + ")");

    for (const std::string &note : notes) {
      if (context.external->isFirstTime(note))
        warn(note);
    }

    if (interfaceProgram.status == ExternalProgram::INVALID)
      addError(InterfaceBuilderTool.setting, interfaceProgram.error);

    return interfaceProgram;
  }

  // Whether the Copy Bundle Resources phase compiles interface files. Another
  // platform than those with a known command line gets a note.
  bool compilesInterfaces() {
    const ExternalProgram::Status status = getInterfaceProgram().status;

    if (status != ExternalProgram::FOUND)
      return false;

    if (hasInterfaceCompiler(table))
      return true;

    const std::string note = "note: interface files are not compiled for " +
                             table.get("PLATFORM_NAME");

    if (context.external->isFirstTime(note))
      warn(note);

    return false;
  }

  // What the warning about a copied interface file says about a program that
  // the user could ask for.
  std::string getInterfaceHint() {
    if (!context.external || getInterfaceProgram().status !=
                                 ExternalProgram::OFF ||
        !hasInterfaceCompiler(table))
      return std::string();

    const std::string path =
        context.external->findAvailable(InterfaceBuilderTool, table);

    if (path.empty())
      return std::string();

    return std::string("; to compile it with '") + path + "', set " +
           InterfaceBuilderTool.setting + " or " + ExternalToolsSetting +
           "=YES";
  }

  // Whether a build rule takes a file from the compiler for resources.
  bool hasResourceRule(const std::string &id) const {
    const auto ref = project.fileReferences.find(id);

    if (ref == project.fileReferences.end())
      return false;

    const std::string path = getPath(project, table, id);
    const project::BuildRule *rule = findBuildRule(getType(ref->second), path);
    return findScriptRule(ref->second, path) || (rule && !selectsClang(*rule));
  }

  static std::string getLproj(const std::string &path) {
    const std::string dir = util::getBaseName(util::getDirName(path));
    return getSuffix(dir) == "lproj" ? dir : std::string();
  }

  // Compiles the interface files among the files of one build file, which are
  // those of a localized group or one file. Returns the ids of the files that
  // need no copy: the compiled ones and the .strings files that go to the
  // compiler.
  std::set<std::string>
  compileInterfaces(const std::vector<std::string> &ids) {
    std::set<std::string> taken;
    std::vector<std::pair<std::string, InterfaceFile>> found; // id, file
    // Folder and name without suffix of each interface file of the group.
    std::set<std::string> interfaces;

    for (const std::string &id : ids) {
      const auto ref = project.fileReferences.find(id);

      if (ref == project.fileReferences.end() ||
          !isInterfaceType(getType(ref->second)) || hasResourceRule(id) ||
          !compilesInterfaces())
        continue;

      InterfaceFile file;
      file.source = getPath(project, table, id);

      if (file.source.empty())
        continue;

      file.lproj = getLproj(file.source);
      file.storyboard = getType(ref->second) == "file.storyboard";
      interfaces.insert(file.lproj + "/" + getStem(file.source));
      found.push_back(std::make_pair(id, file));
    }

    for (auto &entry : found) {
      InterfaceFile &file = entry.second;
      taken.insert(entry.first);

      // Only a file in Base.lproj is localized with strings.
      for (const std::string &id : ids) {
        const std::string path = getPath(project, table, id);
        const std::string lproj = getLproj(path);

        if (file.lproj != "Base.lproj" || lproj.empty() ||
            lproj == "Base.lproj" || getSuffix(path) != "strings" ||
            getStem(path) != getStem(file.source) ||
            interfaces.count(lproj + "/" + getStem(path)) ||
            hasResourceRule(id))
          continue;

        file.strings.push_back(
            std::make_pair(lproj.substr(0, lproj.size() - 6), path));
        taken.insert(id);
      }

      if (compiledInterfaces.insert(file.source).second)
        addInterfaceSteps(file);
    }

    return taken;
  }

  void addInterfaceSteps(const InterfaceFile &file) {
    const std::string folder =
        util::joinPath(table.get("TARGET_BUILD_DIR"),
                       table.get("UNLOCALIZED_RESOURCES_FOLDER_PATH"));
    makeLayoutDir(folder);
    usedDirs.insert(folder);
    const Step step =
        planInterfaceCompile(file, table, getInterfaceProgram(), folder);
    steps.push_back(step);
    interfacePlists.push_back(step.external.scratch + "/PartialInfo.plist");

    if (file.storyboard) {
      storyboards.push_back(file);
      storyboardSteps.push_back(step);
      storyboardPosition = steps.size();
    }
  }

  // All storyboards of a target are linked at once, after their Resources
  // phases, so that a script after them sees the result.
  void linkStoryboards(const std::vector<const project::BuildPhase *> &phases) {
    if (storyboards.empty())
      return;

    const std::string folder =
        util::joinPath(table.get("TARGET_BUILD_DIR"),
                       table.get("UNLOCALIZED_RESOURCES_FOLDER_PATH"));
    const Step link = planStoryboardLink(storyboards, storyboardSteps, table,
                                         getInterfaceProgram(), folder);
    steps.insert(steps.begin() + static_cast<long>(storyboardPosition), link);

    // A script between Resources phases with storyboards would see none.
    bool first = false, script = false;

    for (const project::BuildPhase *phase : phases) {
      if (!runsInThisBuild(*phase))
        continue;

      if (phase->type == project::SHELL_SCRIPT) {
        script = first;
      } else if (phase->type == project::RESOURCES && hasStoryboard(*phase)) {
        if (script) {
          addError("storyboards", "the storyboards of the target '" +
                                      target.name + "' are in Resources "
                                      "phases with a script phase between "
                                      "them; they are linked at once");
          return;
        }

        first = true;
      }
    }
  }

  bool hasStoryboard(const project::BuildPhase &phase) const {
    for (const std::string &fileID : phase.files) {
      const project::BuildFile *file = findBuildFile(fileID);

      if (!file)
        continue;

      for (const std::string &id : getFiles(file->fileRef)) {
        const std::string path = getPath(project, table, id);

        if (std::any_of(storyboards.begin(), storyboards.end(),
                        [&path](const InterfaceFile &storyboard) {
                          return storyboard.source == path;
                        }))
          return true;
      }
    }

    return false;
  }

  void warnOfExternalProgram() {
    if (compiledInterfaces.empty())
      return;

    const ExternalProgram &program = getInterfaceProgram();
    std::string ignored;

    for (const std::string &name : getIgnoredInterfaceSettings(table))
      ignored += (ignored.empty() ? "" : ", ") + name;

    if (!ignored.empty())
      warn("warning: the build settings " + ignored +
           " are not passed to '" + program.path + "'" + getWhere());

    const size_t count = compiledInterfaces.size();
    warn("warning: using the external program '" + program.path + "' for " +
         std::to_string(count) + (count == 1 ? " file" : " files") +
         "; xc-project-build checks only that its outputs exist and have the "
         "expected type" +
         getWhere());
  }

  // Two steps that write one file of an external program, or one of it and a
  // copy, would leave one of the two.
  void checkExternalOutputs() {
    std::map<std::string, const Step *> writers;
    std::vector<std::string> conflicts;

    for (const Step &step : steps) {
      if (step.kind == "MkDir" || step.kind == "CreateBuildDirectory")
        continue;

      for (const std::string &path : step.outputs) {
        const auto other = writers.emplace(path, &step);

        if (!other.second && (!step.external.scratch.empty() ||
                              !other.first->second->external.scratch.empty()))
          conflicts.push_back("Multiple commands produce '" + path + "': '" +
                              other.first->second->kind + " " +
                              other.first->second->title + "' and '" +
                              step.kind + " " + step.title + "'");
      }
    }

    for (const std::string &conflict : conflicts)
      addError("outputs", conflict);
  }

  void copyResources(const project::BuildPhase &phase) {
    for (const std::string &fileID : phase.files) {
      const project::BuildFile *file = findBuildFile(fileID);

      if (!file)
        continue;

      const std::vector<std::string> ids = getFiles(file->fileRef);
      const std::set<std::string> compiled = compileInterfaces(ids);

      for (const std::string &id : ids) {
        if (compiled.count(id))
          continue;

        auto ref = project.fileReferences.find(id);
        const std::string path = getPath(project, table, id);
        const project::BuildRule *rule =
            ref == project.fileReferences.end()
                ? nullptr
                : findScriptRule(ref->second, path);

        if (rule)
          addRuleSteps(*rule, path, file->compilerFlags, {});
        else
          copyResource(id);
      }
    }
  }

  bool hasPublicHeader(const std::string &name) {
    for (const project::BuildPhase *phase : graph::getPhases(project, target)) {
      if (phase->type != project::HEADERS)
        continue;

      for (const std::string &fileID : phase->files) {
        const project::BuildFile *file = findBuildFile(fileID);

        if (!file)
          continue;

        bool isPublic = false;

        for (const std::string &attribute : file->attributes)
          isPublic |= attribute == "Public";

        auto ref = project.fileReferences.find(file->fileRef);

        if (isPublic && ref != project.fileReferences.end() &&
            util::getBaseName(ref->second.path) == name)
          return true;
      }
    }

    return false;
  }

  // An absolute path without "." and ".."; a relative one is in SRCROOT.
  // Steps find each other by the paths of their files, so that those of
  // settings and of script phases have to be the same.
  std::string getSourcePath(const std::string &path) const {
    return platform::getAbsolutePath(
        path[0] == '/' ? path : util::joinPath(table.get("SRCROOT"), path));
  }

  std::string getModuleMapPath(const std::string &setting) const {
    const std::string file = table.get(setting);
    return file.empty() ? file : getSourcePath(file);
  }

  // The product of the target, as a linker finds it. Code that imports the
  // module of its own target makes the linker read it.
  std::vector<std::string> getOwnProductPaths() const {
    std::vector<std::string> paths;
    const std::string wrapper = table.get("WRAPPER_NAME");

    for (const char *setting : {"BUILT_PRODUCTS_DIR", "TARGET_BUILD_DIR"}) {
      const std::string dir = table.get(setting);
      paths.push_back(util::joinPath(dir, table.get("EXECUTABLE_PATH")));

      if (!wrapper.empty())
        paths.push_back(util::joinPath(util::joinPath(dir, wrapper),
                                       table.get("EXECUTABLE_NAME")));
    }

    return paths;
  }

  // A script phase can write the module map of the project. No other step runs
  // together with a script, so that those that read the map come after it.
  void moveModuleMaps() {
    if (moduleMaps.empty())
      return;

    for (const char *setting : {"MODULEMAP_FILE", "MODULEMAP_PRIVATE_FILE"}) {
      const std::string source = getModuleMapPath(setting);
      const auto has = [&source](const std::vector<std::string> &paths) {
        return std::find(paths.begin(), paths.end(), source) != paths.end();
      };
      bool compiled = false;

      for (auto step = steps.begin(); step != steps.end(); ++step) {
        compiled |= isCompile(*step);

        if (step->kind != "PhaseScriptExecution" || !has(step->outputs))
          continue;

        // A cycle in Xcode 27.3.
        if (compiled) {
          addError(target.name, "the sources need '" + source +
                                    "', but a script phase after Compile "
                                    "Sources writes it");
          return;
        }

        std::stable_partition(steps.begin(), step + 1,
                              [&has](const Step &each) {
                                return (each.kind != "Concatenate" &&
                                        each.kind != "Copy") ||
                                       !has(each.inputs);
                              });
        break;
      }
    }
  }

  // The module maps of a framework with DEFINES_MODULE: those of the project
  // or the one that Xcode writes. Without the umbrella header <module>.h
  // among the public headers, Xcode writes none (measured), except for the
  // Swift header of a target with Swift sources.
  void writeModuleMaps() {
    if (table.get("WRAPPER_EXTENSION") != "framework")
      return;

    // As Xcode 27.3; 26.6 copied them.
    if (!isYes(table, "DEFINES_MODULE")) {
      for (const char *setting :
           {"MODULEMAP_FILE", "MODULEMAP_PRIVATE_FILE"}) {
        if (!table.get(setting).empty())
          warnings.push_back(project.path + ": warning: " + setting +
                             " has no effect if DEFINES_MODULE is not set" +
                             getWhere());
      }

      return;
    }

    const std::string temp = table.get("TARGET_TEMP_DIR");
    writeModuleMap(util::joinPath(temp, "module.modulemap"));
    const std::string source = getModuleMapPath("MODULEMAP_PRIVATE_FILE");

    if (!source.empty()) {
      const std::string file = util::joinPath(temp, "module.private.modulemap");
      addRenamedCopy(source, file);
      moduleMaps.push_back(file);
    }
  }

  void writeModuleMap(const std::string &file) {
    const std::string source = getModuleMapPath("MODULEMAP_FILE");
    const std::string name = table.get("PRODUCT_MODULE_NAME");
    const bool hasObjC = !source.empty() || hasPublicHeader(name + ".h");
    const bool hasSwift = hasSwiftSources();
    const bool hasSwiftHeader = hasSwift && installsSwiftHeader(table);

    if (!hasObjC && !hasSwiftHeader) {
      warnings.push_back(project.path + ": warning: DEFINES_MODULE was set, "
                         "but no umbrella header could be found to "
                         "generate the module map" + getWhere());
      return;
    }

    moduleMaps.push_back(file);
    swiftModule.importsObjC = hasObjC && hasSwift;
    const std::string umbrella = "framework module " + name +
                                 " {\n  umbrella header \"" + name +
                                 ".h\"\n  export *\n\n"
                                 "  module * { export * }\n}\n";

    if (hasObjC && hasSwiftHeader) {
      const SwiftModuleMap maps = planSwiftModuleMap(table, umbrella, source);
      steps.insert(steps.end(), maps.steps.begin(), maps.steps.end());
      swiftModule.overlay = maps.overlay;
      swiftModule.unextended = maps.unextended;
      swiftModule.mapped = maps.mapped;
    } else if (!source.empty()) {
      addRenamedCopy(source, file);
    } else {
      Step &step = addStep("WriteAuxiliaryFile", getTitlePath(file));
      step.content = hasObjC ? umbrella : formatSwiftOnlyModuleMap(table);
      step.outputs = {file};
    }
  }

  bool hasSwiftSources() {
    const std::vector<Source> sources = getSources();
    return std::any_of(
        sources.begin(), sources.end(),
        [](const Source &source) { return source.language == Swift; });
  }

  void copyModuleMaps() {
    if (moduleMaps.empty())
      return;

    const std::string dir = util::joinPath(table.get("TARGET_BUILD_DIR"),
                                           table.get("MODULES_FOLDER_PATH"));
    makeLayoutDir(table.get("CONTENTS_FOLDER_PATH").empty()
                      ? getWrapperDir()
                      : util::joinPath(table.get("TARGET_BUILD_DIR"),
                                       table.get("CONTENTS_FOLDER_PATH")));
    usedDirs.insert(dir);

    for (const std::string &file : moduleMaps)
      addCopy("Copy", file, dir, /*phase=*/false, /*framework=*/false);
  }

  // The module maps in the framework that the overlays of a Swift compile
  // replace.
  std::vector<std::string> getMappedModuleMaps(const Step &step) const {
    std::vector<std::string> maps;

    if (!swiftModule.mapped.empty())
      maps.push_back(swiftModule.mapped);

    const auto product = products.find(target.id);

    if (product != products.end() && usesOverlay(step)) {
      for (const auto &header : product->second.productHeaders) {
        if (header.first != swiftModule.mapped &&
            std::count(moduleMaps.begin(), moduleMaps.end(), header.second))
          maps.push_back(header.first);
      }
    }

    return maps;
  }

  // The Info.plist of a bundle.
  // The source of the Info.plist: INFOPLIST_FILE, or, with
  // GENERATE_INFOPLIST_FILE, the empty property list that Xcode writes as
  // the start of the generated file (empty-<name>.plist, measured). Empty
  // without either.
  std::string getInfoPlistSource() const {
    const std::string file = table.get("INFOPLIST_FILE");

    if (!file.empty())
      return file[0] == '/' ? file
                            : util::joinPath(table.get("SRCROOT"), file);

    if (!isYes(table, "GENERATE_INFOPLIST_FILE"))
      return std::string();

    return util::joinPath(table.get("TARGET_TEMP_DIR"),
                          "empty-" + table.get("PRODUCT_NAME") + ".plist");
  }

  // The Info.plist of a tool for its section __TEXT,__info_plist
  // (CREATE_INFOPLIST_SECTION_IN_BINARY), one for each architecture as in
  // Apple's log. Empty if the product has none.
  std::string getInfoSectionPath(const settings::Table &archTable) {
    if (!isYes(table, "CREATE_INFOPLIST_SECTION_IN_BINARY") ||
        !getWrapperDir().empty() || getInfoPlistSource().empty() ||
        table.get("MACH_O_TYPE") != "mh_execute")
      return std::string();

    return util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                          "Processed-Info.plist");
  }

  // The Info.plist of a bundle, or that of the section of a tool.
  void processInfoPlist() {
    const std::string source = getInfoPlistSource();

    if (source.empty())
      return;

    std::vector<std::string> outputs;

    if (!getWrapperDir().empty()) {
      outputs.push_back(util::joinPath(table.get("TARGET_BUILD_DIR"),
                                       table.get("INFOPLIST_PATH")));
      makeLayoutDir(util::getDirName(outputs[0]));
      usedDirs.insert(util::getDirName(outputs[0]));
    } else {
      for (const std::string &arch : getArchs(table)) {
        const std::string path =
            getInfoSectionPath(getArchSettings(table, arch));

        if (!path.empty())
          outputs.push_back(path);
      }
    }

    if (outputs.empty())
      return;

    // The file that each output is made from.
    std::vector<std::string> sources(outputs.size(), source);

    if (isYes(table, "INFOPLIST_PREPROCESS") &&
        !table.get("INFOPLIST_FILE").empty())
      sources = preprocessInfoPlist(source);

    if (table.get("INFOPLIST_FILE").empty()) {
      Step &empty = addStep("WriteAuxiliaryFile", getTitlePath(source));
      empty.content = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                      "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                      "<plist version=\"1.0\">\n<dict/>\n</plist>\n";
      empty.outputs = {source};
    }

    for (size_t i = 0; i < outputs.size(); ++i)
      processInfoPlist(sources[i], outputs[i]);
  }

  // The steps of INFOPLIST_PREPROCESS: the preprocessor runs over the file
  // for each architecture. A bundle has one Info.plist, so the results are
  // merged. Returns the file that each Info.plist step reads.
  std::vector<std::string> preprocessInfoPlist(const std::string &source) {
    const std::vector<std::string> archs = getArchs(table);
    std::vector<std::string> results;

    for (const std::string &arch : archs) {
      const settings::Table archTable = getArchSettings(table, arch);
      const std::string output = util::joinPath(
          table.get("TARGET_TEMP_DIR"),
          "normal/" + arch + "/Preprocessed-Info.plist");
      Step &step = addStep("Preprocess", getTitlePath(output) + " " +
                                             getTitlePath(source));
      std::vector<std::string> &c = step.command;
      c = {"xcrun", "clang", "-E", "-P", "-x", "c", "-Wno-trigraphs", source,
           "-F" + table.get("BUILT_PRODUCTS_DIR"), "-target",
           getTriple(archTable, arch), "-isysroot", table.get("SDKROOT")};
      append(c, getList(archTable, "INFOPLIST_OTHER_PREPROCESSOR_FLAGS"));

      for (const std::string &definition :
           getList(archTable, "INFOPLIST_PREPROCESSOR_DEFINITIONS"))
        c.push_back("-D" + definition);

      step.inputs = {source};
      const std::string prefix = archTable.get("INFOPLIST_PREFIX_HEADER");

      if (!prefix.empty()) {
        append(c, {"-include", prefix});
        step.inputs.push_back(prefix[0] == '/'
                                  ? prefix
                                  : util::joinPath(table.get("SRCROOT"),
                                                   prefix));
      }

      step.dependencyFile = output + ".d";
      append(c, {"-MMD", "-MT", "dependencies", "-MF", step.dependencyFile,
                 "-o", output});
      step.outputs = {output};
      results.push_back(output);
    }

    if (getWrapperDir().empty())
      return results;

    const std::string merged = util::joinPath(table.get("TARGET_TEMP_DIR"),
                                              "Preprocessed-Info.plist");
    Step &step = addStep("MergeInfoPlistFile",
                         getTitlePath(merged) + " " +
                             getTitlePath(results.empty() ? source
                                                          : results[0]));
    step.command = {"builtin-mergeInfoPlist", merged};
    append(step.command, results);
    step.inputs = results;
    step.outputs = {merged};
    return {merged};
  }

  void processInfoPlist(const std::string &source, const std::string &output) {
    const std::string productType = table.get("PRODUCT_TYPE");
    Step &step = addStep("ProcessInfoPlistFile",
                         getTitlePath(output) + " " + getTitlePath(source));
    std::vector<std::string> &c = step.command;
    c = {"builtin-infoPlistUtility", source, "-producttype", productType};
    step.inputs = {source};
    step.outputs = {output};
    step.always = copiesFramework;

    if (isYes(table, "GENERATE_PKGINFO_FILE")) {
      const std::string pkgInfo = util::joinPath(
          table.get("TARGET_BUILD_DIR"), table.get("PKGINFO_PATH"));
      append(c, {"-genpkginfo", pkgInfo});
      step.outputs.push_back(pkgInfo);
    }

    if (isYes(table, "INFOPLIST_EXPAND_BUILD_SETTINGS"))
      c.push_back("-expandbuildsettings");

    if (table.get("INFOPLIST_OUTPUT_FORMAT") != "same-as-input")
      append(c, {"-format", table.get("INFOPLIST_OUTPUT_FORMAT")});

    append(c, {"-platform", table.get("PLATFORM_NAME")});

    // Measured with arm64 and with arm64 arm64e: the first architecture.
    const std::vector<std::string> archs = getList(table, "ARCHS");

    std::vector<std::string> embedded = embeddedFrameworks;
    std::sort(embedded.begin(), embedded.end());

    for (const std::string &framework : embedded)
      append(c, {"-scanforprivacyfile", framework});

    if (table.get("PLATFORM_NAME") == "iphoneos" && !archs.empty())
      append(c, {"-requiredArchitecture", archs[0]});

    if (!appIconPlist.empty()) {
      append(c, {"-additionalcontentfile", appIconPlist});
      step.inputs.push_back(appIconPlist);
    }

    for (const std::string &partial : interfacePlists) {
      append(c, {"-interfacecontentfile", partial});
      step.inputs.push_back(partial);
    }

    append(c, {"-o", output});
  }

  // The links of a framework with versions: Versions/Current and one for
  // each folder and the executable.
  void linkFramework(bool withExecutable = true) {
    if (!hasVersions())
      return;

    const std::string contents = util::joinPath(
        table.get("TARGET_BUILD_DIR"), table.get("CONTENTS_FOLDER_PATH"));
    linkVersion();
    std::vector<std::string> names;

    for (const char *setting :
         {"PUBLIC_HEADERS_FOLDER_PATH", "PRIVATE_HEADERS_FOLDER_PATH",
          "MODULES_FOLDER_PATH", "UNLOCALIZED_RESOURCES_FOLDER_PATH",
          "FRAMEWORKS_FOLDER_PATH", "PLUGINS_FOLDER_PATH",
          "XPCSERVICES_FOLDER_PATH"}) {
      const std::string dir = util::joinPath(table.get("TARGET_BUILD_DIR"),
                                             table.get(setting));

      if (usedDirs.count(dir) && util::getDirName(dir) == contents)
        names.push_back(util::getBaseName(dir));
    }

    if (withExecutable)
      names.push_back(table.get("EXECUTABLE_NAME"));

    for (const std::string &name : names)
      linkFolder(name);
  }

  // A shallow framework has no versions: its folder is the wrapper.
  bool hasVersions() const {
    return !table.get("VERSIONS_FOLDER_PATH").empty() &&
           !getWrapperDir().empty() &&
           table.get("CONTENTS_FOLDER_PATH") != table.get("WRAPPER_NAME");
  }

  void linkVersion() {
    addWrapperLink("Versions/Current", table.get("FRAMEWORK_VERSION"));
  }

  void linkFolder(const std::string &name) {
    addWrapperLink(name, "Versions/Current/" + name);
  }

  void addWrapperLink(const std::string &name, const std::string &value) {
    if (wrapperLinks.insert(name).second)
      addSymLink(util::joinPath(getWrapperDir(), name), value);
  }

  void addSymLink(const std::string &path, const std::string &value) {
    Step &step = addStep("SymLink",
                         getTitlePath(path) + " " + getTitlePath(value));
    step.command = {"/bin/ln", "-sfh", value, path};
    step.outputs = {path};
  }

  // The modification time of a bundle changes when it is finished.
  void touchWrapper() {
    const std::string wrapper = getWrapperDir();

    if (wrapper.empty())
      return;

    // Xcode touches the bundle only in the build that creates it, not
    // when a later build links or signs it again (measured with
    // header-maps and multi-target).
    Step &step = addStep("Touch", getTitlePath(wrapper));
    step.command = {"/usr/bin/touch", "-c", wrapper};
    step.barrier = true;
  }

  // The link in the directory of the products to a product that is built
  // somewhere else.
  void linkProduct() {
    const std::string name = table.get("FULL_PRODUCT_NAME");
    const std::string dir = table.get("BUILT_PRODUCTS_DIR");
    const std::string target =
        util::joinPath(table.get("TARGET_BUILD_DIR"), name);

    if (!isDeployment() || name.empty() || !table.get("TEST_HOST").empty() ||
        util::getDirName(target) == dir)
      return;

    addSymLink(util::joinPath(dir, name), getRelativePath(target, dir));
  }

  // path as seen from the directory dir; both are absolute.
  static std::string getRelativePath(const std::string &path,
                                     const std::string &dir) {
    const std::string from = platform::getAbsolutePath(dir) + "/";
    const std::string to = platform::getAbsolutePath(path);
    size_t common = 0;

    for (size_t i = 0; i < from.size() && i < to.size() && from[i] == to[i];
         ++i) {
      if (from[i] == '/')
        common = i + 1;
    }

    std::string result;

    for (size_t i = common; i < from.size(); ++i) {
      if (from[i] == '/')
        result += "../";
    }

    return result + to.substr(common);
  }

  // An installed product gets INSTALL_OWNER, INSTALL_GROUP and
  // INSTALL_MODE_FLAG. Without root, another owner fails here, as with
  // Xcode. DEPLOYMENT_POSTPROCESSING = YES alone only strips.
  void setPermissions() {
    if (!isYes(table, "DEPLOYMENT_POSTPROCESSING") ||
        !isYes(table, "DEPLOYMENT_LOCATION"))
      return;

    const std::string wrapper = getWrapperDir();
    const std::string path =
        !wrapper.empty() ? wrapper
                         : util::joinPath(table.get("TARGET_BUILD_DIR"),
                                          table.get("EXECUTABLE_PATH"));
    std::string owner = table.get("INSTALL_OWNER");
    const std::string group = table.get("INSTALL_GROUP");
    const std::string mode = table.get("INSTALL_MODE_FLAG");

    if (!group.empty())
      owner += ":" + group;

    const auto add = [&](const char *kind, const std::string &tool,
                         const std::string &value) {
      if (value.empty())
        return;

      Step &step = addStep(kind, value + " " + getTitlePath(path));
      step.command = {tool, "-R", value, path};
      step.barrier = true;
      step.afterChanges = true;
    };

    add("SetOwnerAndGroup", getChown(), owner);
    add("SetMode", "chmod", mode);
  }

  // installhdrs copies the headers and module maps of a target, and nothing
  // is compiled.
  void planHeaders() {
    writeModuleMaps();

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if (phase->type == project::HEADERS && runsInThisBuild(*phase))
        copyHeaders(*phase);
    }

    copyModuleMaps();

    if (!getWrapperDir().empty() && !usedDirs.empty()) {
      linkProduct();
      linkFramework(/*withExecutable=*/false);
      touchWrapper();
    }
  }

  // A path of a script phase; a relative one is in SRCROOT, where the script
  // runs. Without "." and "..", as in Xcode. Empty if the setting that it
  // consists of is.
  std::string getScriptPath(const std::string &path) const {
    const std::string expanded = table.expand(path);

    if (expanded.empty())
      return expanded;

    return getSourcePath(expanded);
  }

  // The files that a file list (.xcfilelist) of a script phase names, one in
  // each line. Only a line that starts with '#' is a comment, and quotes are
  // part of the name (measured with Xcode 27.3).
  std::vector<std::string> parseFileList(const std::string &text) const {
    std::vector<std::string> files;
    std::istringstream lines(text);
    std::string line;

    while (std::getline(lines, line)) {
      line = util::trimSpace(line);

      if (line.empty() || line[0] == '#')
        continue;

      const std::string path = getScriptPath(line);

      if (!path.empty())
        files.push_back(path);
    }

    return files;
  }

  // Adds the steps that write the file lists of a script phase with the
  // settings and relative paths in them resolved, and the variables of the
  // script for them. type is "Input" or "Output". The files in the lists are
  // added to files, and the lists themselves to inputs. The name of a resolved
  // list has the MD5 of the path of the original (measured with Xcode 27.3).
  void addFileLists(const project::BuildPhase &phase, const std::string &type,
                    const std::vector<std::string> &lists, Step &script,
                    std::vector<std::string> &files) {
    const std::string variable = type == "Input" ? "SCRIPT_INPUT_FILE_LIST_"
                                                 : "SCRIPT_OUTPUT_FILE_LIST_";

    for (size_t i = 0; i < lists.size(); ++i) {
      const std::string path = getScriptPath(lists[i]);
      std::string resolved;
      util::Bytes data;

      if (!path.empty()) {
        std::string name = util::getBaseName(path);
        name = name.substr(0, name.rfind('.'));
        resolved = util::joinPath(
            table.get("TARGET_TEMP_DIR"),
            type + "FileList-" + phase.id + "-" + name + "-" +
                util::toHex(util::toBytes(crypto::md5(path))) +
                "-resolved.xcfilelist");
        script.inputs.push_back(path);

        if (util::readRegularFile(path, data)) {
          const std::vector<std::string> entries =
              parseFileList(util::toString(data));
          append(files, entries);
          Step &step = addStep("WriteAuxiliaryFile", getTitlePath(resolved));
          step.outputs = {resolved};

          for (const std::string &entry : entries)
            step.content += entry + "\n";
        } else {
          script.error = "Unable to load contents of file list: '" + path + "'";
        }
      }

      script.environment.push_back(variable + std::to_string(i) + "=" +
                                   resolved);
    }

    script.environment.push_back(variable + "COUNT=" +
                                 std::to_string(lists.size()));
  }

  void runScript(const project::BuildPhase &phase) {
    const std::string name = phase.name.empty() ? "Run Script" : phase.name;
    const std::string script = util::joinPath(
        table.get("TARGET_TEMP_DIR"), "Script-" + phase.id + ".sh");
    const std::string shell =
        phase.shellPath.empty() ? "/bin/sh" : phase.shellPath;
    // The script file of Xcode ends with one more newline (measured: 179
    // bytes for a script of 168 bytes with /bin/sh).
    Step &file = addStep("WriteAuxiliaryFile", getTitlePath(script));
    const ToolPaths text =
        replaceToolPaths(phase.shellScript, shell, context.scriptTools);
    file.content = "#!" + shell + "\n" + text.script + "\n";
    noteToolPaths(text.note, "script phase '" + name + "'");
    file.outputs = {script};

    // Added at the end, after the steps of the file lists.
    Step step;
    step.kind = "PhaseScriptExecution";
    step.title = quotePlanArgument(name) + " " + getTitlePath(script);
    step.dir = table.get("SRCROOT");
    // sh reads the argument as a command line, so a path with spaces or
    // parentheses ("Tool (Mac).build") is quoted in it.
    step.command = {"/bin/sh", "-c", quotePlanArgument(script)};
    step.inputs = {script};

    for (const std::string &path : phase.inputPaths)
      step.inputs.push_back(getScriptPath(path));

    for (const std::string &path : phase.outputPaths)
      step.outputs.push_back(getScriptPath(path));

    // The variables of Apple's log for the paths of the phase.
    for (size_t i = 1; i < step.inputs.size(); ++i)
      step.environment.push_back("SCRIPT_INPUT_FILE_" + std::to_string(i - 1) +
                                 "=" + step.inputs[i]);

    for (size_t i = 0; i < step.outputs.size(); ++i)
      step.environment.push_back("SCRIPT_OUTPUT_FILE_" + std::to_string(i) +
                                 "=" + step.outputs[i]);

    step.environment.push_back("SCRIPT_INPUT_FILE_COUNT=" +
                               std::to_string(step.inputs.size() - 1));
    addFileLists(phase, "Input", phase.inputFileListPaths, step, step.inputs);
    step.environment.push_back("SCRIPT_OUTPUT_FILE_COUNT=" +
                               std::to_string(step.outputs.size()));
    addFileLists(phase, "Output", phase.outputFileListPaths, step,
                 step.outputs);

    if (!phase.dependencyFile.empty())
      step.dependencyFile = getScriptPath(phase.dependencyFile);

    // Without outputs, Xcode cannot tell whether the script is needed.
    step.barrier = true;
    step.always = phase.alwaysOutOfDate || step.outputs.empty();

    if (!phase.alwaysOutOfDate && step.outputs.empty())
      step.warning =
          "warning: Run script build phase '" + name + "' will be run "
          "during every build because it does not specify any outputs. To "
          "address this issue, either add output dependencies to the script "
          "phase, or configure it to run in every build by unchecking "
          "\"Based on dependency analysis\" in the script phase. (in target '" +
          target.name + "' from project '" + project.name + "')";

    steps.push_back(step);
  }

  bool isSimulator() {
    return util::endsWith(table.get("PLATFORM_NAME"), "simulator");
  }

  // A product for a simulator is always signed.
  std::string getIdentity() {
    const std::string identity = table.get("CODE_SIGN_IDENTITY");
    return identity.empty() && isSimulator() ? "-" : identity;
  }

  // True if the target links a product and signs it.
  bool willSign() { return signsProducts() && !getArchs(table).empty(); }

  bool signsProducts() {
    return isYes(table, "CODE_SIGNING_ALLOWED") &&
           !getIdentity().empty() &&
           !table.get("MACH_O_TYPE").empty() && !getSources().empty();
  }

  // True if EXCLUDED_ARCHS or VALID_ARCHS leave nothing to compile. Xcode
  // then still processes the entitlements of a bundle, links the folders of
  // a framework and touches the bundle.
  bool hasNoArchs() {
    return !table.get("MACH_O_TYPE").empty() && !getSources().empty() &&
           getArchs(table).empty();
  }

  // Projects without PRODUCT_BUNDLE_IDENTIFIER have the identifier only in
  // their Info.plist.
  std::string getBundleIdentifier() const {
    const std::string identifier = table.get("PRODUCT_BUNDLE_IDENTIFIER");
    util::Bytes data;
    plist::Value info;
    std::string error;

    if (!identifier.empty() || table.get("INFOPLIST_FILE").empty() ||
        !util::readFile(getInfoPlistSource(), data))
      return identifier;

    const std::string text = util::toString(data);

    if (!plist::parse(text, info) && !plist::parseOpenStep(text, info, error))
      return identifier;

    return table.expand(info["CFBundleIdentifier"].string);
  }

  // The entitlements of the signature, or with simulated those that a
  // product for a simulator has in its sections, as Simulator does not read
  // the signature. source has those of CODE_SIGN_ENTITLEMENTS.
  plist::Value getEntitlements(const plist::Value &source, bool simulated) {
    const std::string bundleIdentifier = getBundleIdentifier();
    const std::string team = table.get("DEVELOPMENT_TEAM");
    const bool executable = table.get("MACH_O_TYPE") == "mh_execute";
    const bool hasBase =
        executable &&
        isYesByDefault(table, "CODE_SIGN_INJECT_BASE_ENTITLEMENTS");
    // A product without a bundle gets its identifier here.
    const bool addIdentifier = getWrapperDir().empty() &&
                               table.get("CODE_SIGN_ENTITLEMENTS").empty();
    plist::Value value = plist::makeDict();

    if (simulated) {
      const std::string identifier =
          (team.empty() ? "FAKETEAMID" : team) + "." + bundleIdentifier;

      for (size_t i = 0; i < source.size(); ++i) {
        const std::string &key = source.keys[i];

        if (!util::startsWith(key, "com.apple.security.") ||
            key == "com.apple.security.application-groups" ||
            key == "com.apple.security.hardened-process" ||
            key == "com.apple.security.system-groups")
          value.set(key, source.values[i]);
      }

      if ((hasBase || addIdentifier) &&
          value["application-identifier"].type == plist::Value::NONE)
        value.set("application-identifier", plist::makeString(identifier));

      if (addIdentifier) {
        plist::Value groups = plist::makeArray();
        groups.append(plist::makeString(identifier));
        value.set("keychain-access-groups", groups);
      }

      addTypeEntitlement(value);
      return value;
    }

    if (isSimulator())
      return value;

    value = source;
    addTypeEntitlement(value);

    if (addIdentifier)
      value.set("com.apple.application-identifier",
                plist::makeString(bundleIdentifier));

    // Lets a debugger attach.
    const char *const debugging = "com.apple.security.get-task-allow";

    if (!isYes(table, "DEPLOYMENT_POSTPROCESSING")) {
      if (hasBase && value[debugging].type == plist::Value::NONE)
        value.set(debugging, plist::makeBoolean(true));
    } else if (!isYes(table, "ENTITLEMENTS_DONT_REMOVE_GET_TASK_ALLOW")) {
      value.remove(debugging);
    }

    addCapabilities(value);
    return value;
  }

  // The product types of some apps have an entitlement of their own, which
  // does not depend on CODE_SIGN_INJECT_BASE_ENTITLEMENTS.
  void addTypeEntitlement(plist::Value &value) const {
    const char *const key =
        build::getDefaultEntitlement(table.get("PRODUCT_TYPE"));

    if (key && value[key].type == plist::Value::NONE)
      value.set(key, plist::makeBoolean(true));
  }

  // Adds the entitlements of the settings for the sandbox and the hardened
  // runtime. Xcode does not require ENABLE_APP_SANDBOX or
  // ENABLE_HARDENED_RUNTIME for the others.
  void addCapabilities(plist::Value &value) {
    static const struct {
      const char *setting;
      const char *entitlement;
    } Capabilities[] = {
        {"ENABLE_APP_SANDBOX", "app-sandbox"},
        {"ENABLE_INCOMING_NETWORK_CONNECTIONS", "network.server"},
        {"ENABLE_OUTGOING_NETWORK_CONNECTIONS", "network.client"},
        {"ENABLE_RESOURCE_ACCESS_AUDIO_INPUT", "device.audio-input"},
        {"ENABLE_RESOURCE_ACCESS_BLUETOOTH", "device.bluetooth"},
        {"ENABLE_RESOURCE_ACCESS_CALENDARS",
         "personal-information.calendars"},
        {"ENABLE_RESOURCE_ACCESS_CAMERA", "device.camera"},
        {"ENABLE_RESOURCE_ACCESS_CONTACTS",
         "personal-information.addressbook"},
        {"ENABLE_RESOURCE_ACCESS_LOCATION", "personal-information.location"},
        {"ENABLE_RESOURCE_ACCESS_PHOTO_LIBRARY",
         "personal-information.photos-library"},
        {"ENABLE_RESOURCE_ACCESS_PRINTING", "print"},
        {"ENABLE_RESOURCE_ACCESS_USB", "device.usb"},
        {"AUTOMATION_APPLE_EVENTS", "automation.apple-events"},
        {"RUNTIME_EXCEPTION_ALLOW_DYLD_ENVIRONMENT_VARIABLES",
         "cs.allow-dyld-environment-variables"},
        {"RUNTIME_EXCEPTION_ALLOW_JIT", "cs.allow-jit"},
        {"RUNTIME_EXCEPTION_ALLOW_UNSIGNED_EXECUTABLE_MEMORY",
         "cs.allow-unsigned-executable-memory"},
        {"RUNTIME_EXCEPTION_DEBUGGING_TOOL", "cs.debugger"},
        {"RUNTIME_EXCEPTION_DISABLE_EXECUTABLE_PAGE_PROTECTION",
         "cs.disable-executable-page-protection"},
        {"RUNTIME_EXCEPTION_DISABLE_LIBRARY_VALIDATION",
         "cs.disable-library-validation"},
    };
    static const struct {
      const char *setting;
      const char *entitlement;
    } FileAccess[] = {
        {"ENABLE_FILE_ACCESS_DOWNLOADS_FOLDER", "files.downloads"},
        {"ENABLE_FILE_ACCESS_MOVIES_FOLDER", "assets.movies"},
        {"ENABLE_FILE_ACCESS_MUSIC_FOLDER", "assets.music"},
        {"ENABLE_FILE_ACCESS_PICTURE_FOLDER", "assets.pictures"},
        {"ENABLE_USER_SELECTED_FILES", "files.user-selected"},
    };
    const std::string prefix = "com.apple.security.";
    const plist::Value yes = plist::makeBoolean(true);

    for (const auto &capability : Capabilities) {
      if (isYes(table, capability.setting))
        value.set(prefix + capability.entitlement, yes);
    }

    for (const auto &access : FileAccess) {
      const std::string mode = table.get(access.setting);

      if (mode == "readonly")
        value.set(prefix + access.entitlement + ".read-only", yes);
      else if (mode == "readwrite")
        value.set(prefix + access.entitlement + ".read-write", yes);
    }
  }

  // Writes a file with entitlements and returns its path. Entitlements of
  // the project that are empty get no file in the derived files.
  std::string packEntitlements(const plist::Value &value,
                               const std::string &source,
                               const std::string &suffix, bool hasSource) {
    const std::string content = plist::writeXML(value);

    if (value.size() > 0 || !hasSource) {
      const std::string derived =
          util::joinPath(table.get("DERIVED_FILE_DIR"),
                         "Entitlements" + suffix + ".plist");
      Step &aux = addStep("WriteAuxiliaryFile", getTitlePath(derived));
      aux.content = content;
      aux.outputs = {derived};
    }

    const std::string path = util::joinPath(
        table.get("TARGET_TEMP_DIR"),
        table.get("FULL_PRODUCT_NAME") + suffix + ".xcent");
    Step &step = addStep("ProcessProductPackaging",
                         (source.empty() ? "\"\"" : getTitlePath(source)) +
                             " " + getTitlePath(path));
    step.command = {"builtin-productPackagingUtility"};

    if (!source.empty()) {
      step.command.push_back(source);
      step.inputs = {source};
    }

    append(step.command, {"-entitlements", "-format", "xml", "-o", path});
    step.content = content;
    step.outputs = {path};

    if (isSimulator()) {
      Step &der = addStep("ProcessProductPackagingDER",
                          getTitlePath(path) + " " +
                              getTitlePath(path + ".der"));
      der.command = {"/usr/bin/derq", "query",       "-f", "xml", "-i", path,
                     "-o",            path + ".der", "--raw"};
      der.inputs = {path};
      der.outputs = {path + ".der"};
    }

    return path;
  }

  // The file of CODE_SIGN_ENTITLEMENTS is read here, as the log of Xcode
  // shows the entitlements when it plans the build; the step fails later if
  // the file cannot be read.
  void processEntitlements() {
    if (!signsProducts() ||
        (getArchs(table).empty() && getWrapperDir().empty()))
      return;

    const std::string file = table.get("CODE_SIGN_ENTITLEMENTS");
    const std::string contents = table.get("CODE_SIGN_ENTITLEMENTS_CONTENTS");
    const bool hasSource = !file.empty() || !contents.empty();
    const bool executable = table.get("MACH_O_TYPE") == "mh_execute";
    std::string path;
    plist::Value source = plist::makeDict();

    // Frameworks and bundles only get those that the project has.
    if (!hasSource && !executable && !getWrapperDir().empty())
      return;

    if (!file.empty()) {
      path = file[0] == '/' ? file
                            : util::joinPath(table.get("SRCROOT"), file);
      util::Bytes data;

      if (util::readFile(path, data))
        readEntitlements(util::toString(data), source);
    }

    readEntitlements(contents, source);
    plist::Value value = getEntitlements(source, /*simulated=*/false);

    if (isProvisionable())
      provision(path, contents, source, value);

    // Without any entitlement, Xcode writes no file and signs without.
    if (hasSource || value.size() > 0 ||
        (executable && !isSimulator() &&
         isYesByDefault(table, "CODE_SIGN_INJECT_BASE_ENTITLEMENTS")))
      entitlements = packEntitlements(value, path, "", hasSource);

    if (!isSimulator())
      return;

    const plist::Value simulated =
        getEntitlements(source, /*simulated=*/true);

    if (simulated.size() > 0)
      simulatedEntitlements =
          packEntitlements(simulated, path, "-Simulated", hasSource);
  }

  // OTHER_CODE_SIGN_FLAGS must not change what a provisioning profile
  // decided.
  std::string getOverrideError() const {
    const std::string flag = signing::findOverridingFlag(
        getList(table, "OTHER_CODE_SIGN_FLAGS"));
    return flag.empty()
               ? std::string()
               : "OTHER_CODE_SIGN_FLAGS has '" + flag +
                     "', which would override what the provisioning profile "
                     "decides";
  }

  // True if the product is one that a provisioning profile is embedded in:
  // an app, app extension or XPC service that is signed with an identity
  // for a device.
  bool isProvisionable() {
    return context.signing && willSign() && !isSimulator() &&
           !getWrapperDir().empty() &&
           table.get("MACH_O_TYPE") == "mh_execute" && getIdentity() != "-";
  }

  // Looks up the profile of the product and completes its entitlements.
  // 'file' and 'contents' are the entitlements of the project.
  void provision(const std::string &file, const std::string &contents,
                 plist::Value &source, plist::Value &value) {
    signing::TargetRequest request;
    request.table = &table;
    request.target = target.name;
    request.bundleID = getBundleIdentifier();
    request.identity = getIdentity();
    request.keychains =
        signing::getKeychains(getList(table, "OTHER_CODE_SIGN_FLAGS"));
    request.macOS = table.get("PLATFORM_NAME") == "macosx";
    request.entitlements = value;
    plist::Value accepted;

    signing::ProfileEntitlements options;
    options.bundleID = request.bundleID;
    options.team = table.get("DEVELOPMENT_TEAM");

    if (options.team.empty())
      options.team = signing::getSpecifierTeam(
          table.get("PROVISIONING_PROFILE_SPECIFIER"));

    options.macOS = request.macOS;
    options.injectBase =
        isYesByDefault(table, "CODE_SIGN_INJECT_BASE_ENTITLEMENTS");
    options.postprocessing = isYes(table, "DEPLOYMENT_POSTPROCESSING");
    options.keepGetTaskAllow =
        isYes(table, "ENTITLEMENTS_DONT_REMOVE_GET_TASK_ALLOW");
    const plist::Value original = source;

    // The entitlements depend on the prefix of the profile, which is not
    // always the team.
    request.authorize = [&](const profile::Profile &candidate,
                            std::string &error) {
      plist::Value candidateSource = original;
      plist::Value candidateValue = value;
      std::string prefix;
      const std::string previous = appPrefix;

      if (profile::getAppPrefix(candidate, prefix)) {
        appPrefix = prefix + ".";
        candidateSource = plist::makeDict();
        util::Bytes data;

        if (!file.empty() && util::readFile(file, data))
          readEntitlements(util::toString(data), candidateSource);

        readEntitlements(contents, candidateSource);
        candidateValue = getEntitlements(candidateSource,
                                         /*simulated=*/false);
      }

      bool usable = signing::addProfileEntitlements(
          candidate, options, candidateSource, candidateValue, error);

      for (const std::string &device :
           context.signing->getDestinationDevices(
               table.get("PLATFORM_NAME"))) {
        if (usable && !candidate.provisionsAllDevices &&
            !profile::shareDevice({device}, candidate.devices)) {
          error = "Provisioning profile '" + candidate.name +
                  "' doesn't include the device " + device + ".";
          usable = false;
        }
      }

      if (usable) {
        source = candidateSource;
        accepted = candidateValue;
      } else {
        appPrefix = previous;
      }

      return usable;
    };

    provisioning = context.signing->resolve(request);

    if (!provisioning.warning.empty())
      warn(provisioning.warning + getWhere());

    if (provisioning.found)
      value = accepted;
  }

  // Embeds the profile into the product and returns the path there.
  std::string embedProfile(const std::string &product) {
    const std::string path = util::joinPath(
        product, table.get("PLATFORM_NAME") == "macosx"
                     ? "Contents/embedded.provisionprofile"
                     : "embedded.mobileprovision");
    Step &step =
        addStep("ProcessProductPackaging", "\"\" " + getTitlePath(path));
    step.command = {"builtin-productPackagingUtility", "-o", path};
    step.content = util::toString(provisioning.profile.data);
    step.outputs = {path};
    return path;
  }

  // Adds the entitlements of a property list to value.
  void readEntitlements(const std::string &text, plist::Value &value) {
    const std::string team = table.get("DEVELOPMENT_TEAM");
    settings::Table references = table;
    plist::Value read;

    if (!plist::parse(text, read) || !read.isDict())
      return;

    references.push("CFBundleIdentifier", "$(PRODUCT_BUNDLE_IDENTIFIER)");
    references.push("TeamIdentifierPrefix", team.empty() ? "" : team + ".");
    references.push("AppIdentifierPrefix",
                    !appPrefix.empty() ? appPrefix
                    : !team.empty() ? team + "."
                    : isSimulator() ? "FAKETEAMID."
                                    : "");
    settings::expandPropertyList(read, references, /*expandKeys=*/true);

    for (size_t i = 0; i < read.size(); ++i)
      value.set(read.keys[i], read.values[i]);
  }

  void codeSign() {
    const std::string identity = getIdentity();

    if (!isYes(table, "CODE_SIGNING_ALLOWED") || identity.empty() ||
        table.get("MACH_O_TYPE").empty())
      return;

    // A framework or bundle without an Info.plist is not signed.
    if (!getWrapperDir().empty() &&
        table.get("MACH_O_TYPE") != "mh_execute" &&
        getInfoPlistSource().empty())
      return;

    const std::string path = table.get("CODESIGNING_FOLDER_PATH");
    const std::string profile =
        provisioning.found ? embedProfile(path) : std::string();

    if (provisioning.found) {
      Step &check = addStep("CheckProductIdentifier", getTitlePath(path));
      check.command = {"builtin-checkProductIdentifier",
                       util::joinPath(table.get("TARGET_BUILD_DIR"),
                                      table.get("INFOPLIST_PATH")),
                       getBundleIdentifier()};
      check.barrier = true;
      check.afterChanges = true;
    }

    checkDeepSigning(path);
    Step &step = addStep("CodeSign", getTitlePath(path));
    step.command = {"codesign", "--force", "--sign",
                    provisioning.found ? provisioning.identity : identity};
    step.error = provisioning.error;
    append(step.command, getList(table, "OTHER_CODE_SIGN_FLAGS"));

    if (provisioning.found) {
      if (step.error.empty())
        step.error = getOverrideError();

      // A file with another identity at the same path signs again.
      step.toolIdentity = provisioning.fingerprint;
    } else if (util::isRegularFile(identity)) {
      std::string argument;
      getSigner(argument, step.toolIdentity);
    }

    if (isYes(table, "ENABLE_HARDENED_RUNTIME") && !isSimulator())
      append(step.command, {"-o", "runtime"});

    if (!entitlements.empty()) {
      append(step.command, {"--entitlements", entitlements});
      step.inputs = {entitlements};
    }

    if (!profile.empty())
      step.inputs.push_back(profile);

    // A product to install gets a secure timestamp, if the identity is not
    // that for ad-hoc signatures.
    if (!isYes(table, "DEPLOYMENT_POSTPROCESSING"))
      step.command.push_back("--timestamp=none");

    append(step.command, {"--generate-entitlement-der",
                          "--strip-disallowed-xattrs", path});
    step.barrier = true;
    step.afterChanges = true;

    if (provisioning.found && !provisioning.fingerprint.empty())
      checkSignature(path, "identifier \"" + getBundleIdentifier() +
                               "\" and certificate leaf = H\"" +
                               provisioning.fingerprint + "\"");

    checkProductDevices(path);
  }

  // The signature must have the identifier and the certificate that the
  // profile was chosen for.
  void checkSignature(const std::string &path,
                      const std::string &requirement) {
    Step &step = addStep("ValidateProvisionedSignature", getTitlePath(path));
    step.command = {"codesign", "--verify", "--test-requirement",
                    "=" + requirement, path};
    step.barrier = true;
    step.afterChanges = true;
  }

  static bool isCompile(const Step &step) {
    return step.kind == "CompileC" || step.kind == SwiftCompileKind ||
           step.kind == SwiftVerificationKind ||
           util::startsWith(step.kind, "Analyze");
  }

  // Compiling waits for the header maps and the headers of the target.
  void addHeaderInputs() {
    std::vector<std::string> headers;

    for (const Step &step : steps) {
      if (step.kind == "RuleScriptExecution") {
        for (const std::string &output : step.outputs) {
          const std::string type =
              project::getFileTypeByName(util::getBaseName(output));

          if (util::endsWith(type, ".h"))
            headers.push_back(output);
        }
      }

      if (step.kind == "CpHeader" || step.kind == "Yacc" ||
          (step.kind == "WriteAuxiliaryFile" && !step.outputs.empty() &&
           getSuffix(step.outputs[0]) == "hmap"))
        append(headers, step.outputs);
    }

    append(headers, moduleMaps);

    for (const Step &step : steps) {
      if (step.kind == "ProcessXCFramework")
        append(headers, step.outputs);
    }

    // The Swift compile writes this header, so that only the sources in the
    // other languages wait for it.
    std::vector<std::string> swiftHeaders;

    for (const Step &step : steps) {
      if (step.kind != SwiftHeaderKind)
        continue;

      append(swiftHeaders, step.outputs);

      // The paths through the links make the compile wait for them. The
      // links as inputs would have the time of the directory.
      if (installsSwiftHeader(table) && hasVersions()) {
        const std::string name = "Headers/" + getSwiftHeaderName(table);
        const std::string wrapper = getWrapperDir();
        append(swiftHeaders,
               {util::joinPath(wrapper, name),
                util::joinPath(wrapper, "Versions/Current/" + name)});
      }
    }

    for (Step &step : steps) {
      if (!isCompile(step))
        continue;

      append(step.inputs, headers);

      if (step.kind != SwiftCompileKind)
        append(step.inputs, swiftHeaders);
      else if (swiftModule.importsObjC)
        step.mappedDependencies = getMappedModuleMaps(step);

      if (usesOverlay(step))
        step.inputs.push_back(getOverlayPath());
    }
  }

  // The build rule of the target for a file of this type and path: the first
  // that matches, or nullptr. A type also matches the types below it.
  const project::BuildRule *findBuildRule(const std::string &type,
                                          const std::string &path) const {
    for (const std::string &id : target.buildRules) {
      auto rule = project.buildRules.find(id);

      if (rule == project.buildRules.end())
        continue;

      const std::string &fileType = rule->second.fileType;

      if (fileType != "pattern.proxy") {
        if (type == fileType || util::startsWith(type, fileType + "."))
          return &rule->second;

        continue;
      }

      for (const std::string &pattern :
           settings::splitList(rule->second.filePatterns)) {
        if (matchesPattern(pattern, path))
          return &rule->second;
      }
    }

    return nullptr;
  }

  // If the rule compiles with the compiler that is used without it.
  static bool selectsClang(const project::BuildRule &rule) {
    return util::startsWith(rule.compilerSpec,
                            "com.apple.compilers.llvm.clang");
  }

  static bool selectsDefault(const project::BuildRule &rule,
                             const std::string &language) {
    return language == Swift
               ? rule.compilerSpec == "com.apple.xcode.tools.swift.compiler"
               : selectsClang(rule);
  }

  static std::string describeRule(const project::BuildRule &rule) {
    if (!rule.name.empty())
      return "the build rule '" + rule.name + "'";

    return "the build rule for '" +
           (rule.fileType == "pattern.proxy" ? rule.filePatterns
                                             : rule.fileType) +
           "'";
  }

  // A script needs outputs, and no two runs write the same one.
  void checkScriptRule(const project::BuildRule &rule, const std::string &path,
                       bool sources) {
    std::string error;

    if (rule.outputFiles.empty())
      error = "shell script build rule for '" + path +
              "' must declare at least one output file";

    const std::vector<std::string> archs =
        sources ? getRuleArchs(path) : std::vector<std::string>();

    for (const RuleRun &run :
         planRuleScript(rule, path, std::string(), archs, table)) {
      for (const RuleOutput &output : run.outputs) {
        std::vector<std::string> paths = {output.path};
        GeneratedSource generated;

        // lex and yacc write one file for all architectures.
        if (sources &&
            getGeneratedSource(getLexYaccType(output.path), output.path, table,
                               generated))
          paths.push_back(generated.output);

        for (const std::string &written : paths) {
          const auto other = generatedBy.emplace(written, path);

          if (!other.second && error.empty())
            error = "multiple commands produce '" + written + "': " +
                    other.first->second + " and " + path;
        }
      }
    }

    if (!error.empty()) {
      Step &step = addStep("Unsupported", getTitlePath(path));
      step.error = error;
    }
  }

  // Tells about the files that are not built as Xcode builds them: an error
  // for code, which stops the build before the first step, and a warning
  // otherwise.
  void checkFileTypes(const project::BuildPhase &phase) {
    const bool sources = phase.type == project::SOURCES;
    const std::string where = " (in target '" + target.name +
                              "' from project '" + project.name + "')";

    for (const std::string &fileID : phase.files) {
      const project::BuildFile *file =
          sources ? findSourceFile(fileID) : findBuildFile(fileID);

      if (!file)
        continue;

      for (const std::string &id : sources ? getSourceFiles(file->fileRef)
                                           : getFiles(file->fileRef)) {
        auto ref = project.fileReferences.find(id);

        if (ref == project.fileReferences.end())
          continue;

        const std::string type = getType(ref->second);
        std::string path = getPath(project, table, id);

        if (path.empty())
          path = ref->second.displayName();

        // Of the other rules, one that selects the compiler of a file changes
        // nothing.
        const std::string language = getLanguage(ref->second);
        const bool compiled = !language.empty();
        const project::BuildRule *rule =
            sources ? findBuildRule(type, path) : nullptr;

        if (const project::BuildRule *script = findBuildRule(type, path)) {
          if (isScriptRule(*script) && !getPath(project, table, id).empty()) {
            checkScriptRule(*script, path, sources);
            continue;
          }
        }

        if (rule && (!selectsDefault(*rule, language) ||
                     (!compiled && !util::endsWith(type, ".h")))) {
          Step &step = addStep("Unsupported", getTitlePath(path));
          step.error = "cannot compile " + path + " of type " + type + ": " +
                       describeRule(*rule) + " is not supported";
          continue;
        }

        const std::string suffix = getSuffix(path);

        // Build rules also apply to the files of Copy Bundle Resources.
        const project::BuildRule *resourceRule =
            sources ? nullptr : findBuildRule(type, path);

        if (resourceRule && !selectsClang(*resourceRule)) {
          const bool compiled =
              suffix == "xcstrings" || (type == "folder.assetcatalog" &&
                                        compilesAssetCatalogs());
          warn("warning: " + path +
               (compiled ? " is compiled as without it, "
                                      : " is copied as it is, ") +
               describeRule(*resourceRule) + " is not run" + where);
          continue;
        }

        const bool interface = !sources && isInterfaceType(type);

        if (interface && compilesInterfaces())
          continue;

        if (!sources && type == "folder.assetcatalog" &&
            compilesAssetCatalogs())
          continue;

        if (needsOtherTool(type) || suffix == "icon" ||
            suffix == "rcproject") {
          std::string how =
              sources ? "it is left out" : "it is copied as it is";

          if (!sources && type == "folder.assetcatalog" &&
              !findAppIcon(path).empty())
            how = "only the app icon '" +
                  table.get("ASSETCATALOG_COMPILER_APPICON_NAME") +
                  "' is taken from it, and it is copied as it is";

          if (interface)
            how += getInterfaceHint();

          warn("warning: " + path + ": " + type + " is not compiled, " + how +
               where);
          continue;
        }

        if (!sources)
          continue;

        std::string error;
        GeneratedSource generated;

        if (getGeneratedSource(type, path, table, generated)) {
          // All sources of yacc have the same names for their output.
          const std::string written =
              generated.yacc
                  ? util::joinPath(table.get("DERIVED_FILE_DIR"), "y.tab.c")
                  : generated.output;
          auto other = generatedBy.emplace(written, path).first;

          if (other->second == path)
            continue;

          error = "multiple commands produce '" + written +
                  "': " + other->second + " and " + path;
          Step &step = addStep("Unsupported", getTitlePath(path));
          step.error = error;
          continue;
        }

        if (compiled) {
          if (!getPath(project, table, id).empty())
            continue;

          error = "cannot find " + path + " of type " + type;
        } else if (isUnsupportedSource(type)) {
          error = "cannot compile " + path + " of type " + type;
        } else {
          if (!util::endsWith(type, ".h") && type != "sourcecode.make")
            warn("warning: no rule to process file '" + path +
                 "' of type " + type + where);

          continue;
        }

        Step &step = addStep("Unsupported", getTitlePath(path));
        step.error = error;
      }
    }
  }

  bool isUnitTest() const {
    return table.get("PRODUCT_TYPE") == build::UnitTestProductType;
  }

  // True if a directory of one of the settings has the file or directory.
  bool isInSearchPaths(const std::vector<std::string> &settings,
                       const std::string &name) const {
    for (const std::string &setting : settings) {
      for (std::string dir : getSearchPaths(table, setting)) {
        if (dir[0] != '/')
          dir = util::joinPath(table.get("SRCROOT"), dir);

        if (util::pathExists(util::joinPath(dir, name)))
          return true;
      }
    }

    return false;
  }

  // Test bundles link XCTest, which is not part of the SDK.
  void checkTestFramework() {
    if (!isUnitTest() || getSources().empty())
      return;

    const std::string name = "XCTest.framework";

    if (isInSearchPaths({"FRAMEWORK_SEARCH_PATHS",
                         "SYSTEM_FRAMEWORK_SEARCH_PATHS"},
                        name) ||
        util::isDirectory(table.get("SDKROOT") +
                          "/System/Library/Frameworks/" + name))
      return;

    Step &step = addStep("Unsupported", getTitlePath(name));
    step.error = "a unit test bundle needs XCTest.framework, which is not in "
                 "the SDK; add the directory that has it to "
                 "FRAMEWORK_SEARCH_PATHS";
  }

  // Another step could write the header that has the interface of the Swift
  // sources: a header of the project with its name, or a script.
  void checkSwiftHeaderPath() {
    for (const Step &step : steps) {
      if (step.kind != SwiftHeaderKind)
        continue;

      const std::string header = step.outputs[0];

      for (const Step &other : steps) {
        if (other.kind != SwiftHeaderKind &&
            std::find(other.outputs.begin(), other.outputs.end(), header) !=
                other.outputs.end()) {
          addError(target.name, "Multiple commands produce '" + header +
                                    "': '" + other.kind + " " + other.title +
                                    "' and the header that swiftc generates");
          return;
        }
      }
    }
  }

  // A header that a script writes after the Swift compile is missing in the
  // first build and old in the next ones.
  void checkSwiftHeaders() {
    std::set<std::string> late, needed, possible;
    // By name; the overlay maps the headers of the framework to these files.
    std::map<std::string, std::string> headers;

    for (const Step &step : steps) {
      if (step.kind == SwiftCompileKind)
        needed.insert(
            getBridgingHeader(getArchSettings(table, step.swiftArch)));
      else if (step.kind == "PhaseScriptExecution" && !needed.empty())
        late.insert(step.outputs.begin(), step.outputs.end());
      else if (step.kind == "CpHeader")
        headers[util::getBaseName(step.inputs[0])] = step.inputs[0];
    }

    if (late.empty())
      return;

    if (swiftModule.importsObjC)
      findNeededHeaders(headers, needed, possible);

    for (const std::string &header : late) {
      const std::string text = " '" + header +
                               "', but a script phase after Compile Sources "
                               "writes it";

      if (needed.count(header)) {
        addError(target.name, "the Swift sources need" + text);
        return;
      }

      if (possible.count(header))
        warn("warning: the Swift sources may need" + text + getWhere());
    }
  }

  // The headers of the framework that its Swift sources need, as they are in
  // its module, and those of which this is not known.
  void findNeededHeaders(const std::map<std::string, std::string> &headers,
                         std::set<std::string> &needed,
                         std::set<std::string> &possible) const {
    std::string file = getModuleMapPath("MODULEMAP_FILE");

    const auto umbrella =
        headers.find(table.get("PRODUCT_MODULE_NAME") + ".h");

    if (file.empty() && umbrella != headers.end()) {
      file = umbrella->second;
      needed.insert(file);
    }

    const std::string framework = getStem(table.get("WRAPPER_NAME"));
    ModuleHeaders module = findModuleHeaders(file, framework, headers);
    needed.insert(module.files.begin(), module.files.end());
    possible = module.maybe;
    const std::string privateMap = getModuleMapPath("MODULEMAP_PRIVATE_FILE");

    // The sources can import the private module or not.
    if (!privateMap.empty()) {
      const ModuleHeaders other =
          findModuleHeaders(privateMap, framework, headers);
      possible.insert(other.files.begin(), other.files.end());
      possible.insert(other.maybe.begin(), other.maybe.end());
      module.complete &= other.complete;
    }

    if (!module.complete) {
      for (const auto &header : headers)
        possible.insert(header.second);
    }
  }

  void addError(const std::string &title, const std::string &error) {
    Step &step = addStep("Unsupported", getTitlePath(title));
    step.error = error;
  }

  // A target that xc-project-build cannot build has no product.
  void checkTarget() {
    if (target.kind != project::AGGREGATE &&
             !build::isSupportedProductType(target.productType))
      addError(target.name, "the product type '" + target.productType +
                                "' is not supported");

    const build::ProductExtras *extras =
        build::getProductExtras(target.productType);

    if (extras && extras->removedIn &&
        sdk::isVersionAtLeast(
            table.get(table.get("DEPLOYMENT_TARGET_SETTING_NAME")),
            extras->removedIn))
      addError(target.name, "deprecated product type '" + target.productType +
                                "' for platform '" +
                                table.get("PLATFORM_FAMILY_NAME") + "'. " +
                                extras->removedReason);
  }

  std::string getWhere() const {
    return " (in target '" + target.name + "' from project '" + project.name +
           "')";
  }

  // Tells about the phases and files that are left out.
  void checkPhase(const project::BuildPhase &phase) {
    if (phase.type == project::REZ || phase.type == project::APPLE_SCRIPT) {
      std::string first;

      for (const std::string &fileID : phase.files) {
        const project::BuildFile *file = findBuildFile(fileID);

        if (file && first.empty())
          first = getFilePath(file->fileRef);
      }

      if (!first.empty())
        warn(std::string("warning: the ") +
             (phase.type == project::REZ ? "Rez" : "AppleScript") +
             " build phase is not run, its files are not built, such as " +
             first + getWhere());
    } else if (phase.type == project::COPY_FILES && !phase.files.empty() &&
               getCopyDestination(phase).empty()) {
      warn("warning: the Copy Files phase '" + phase.name +
           "' has an unknown destination (dstSubfolderSpec " +
           std::to_string(phase.dstSubfolderSpec) +
           "), its files are not copied" + getWhere());
    }
  }

  // Swift packages are not resolved, built or linked.
  void checkPackages() {
    std::vector<std::string> ids = target.packageProductDependencies;

    for (const project::BuildPhase *phase : graph::getPhases(project, target)) {
      for (const std::string &fileID : phase->files) {
        const project::BuildFile *file = findPlatformFile(fileID);

        if (file && !file->productRef.empty())
          ids.push_back(file->productRef);
      }
    }

    std::vector<std::string> names;

    for (const std::string &id : ids) {
      auto object = project.objects.find(id);
      std::string name;

      if (object != project.objects.end())
        name = object->second.fields["productName"].string;

      if (!name.empty() &&
          std::find(names.begin(), names.end(), name) == names.end())
        names.push_back(name);
    }

    if (names.empty())
      return;

    std::sort(names.begin(), names.end());
    std::string list;

    for (const std::string &name : names)
      list += (list.empty() ? "" : ", ") + name;

    warn("warning: Swift packages are not supported, these products are not "
         "built or linked: " +
         list + getWhere());
  }

  // A build copies the library of an XCFramework for the platform into the
  // directory of the products, once for all targets, and links or embeds
  // the one there.
  void processXCFrameworks() {
    // The files that the XCFrameworks put there, and the one they come from.
    std::map<std::string, std::string> copied;
    std::set<std::string> seen;

    for (const project::BuildPhase *phase : graph::getPhases(project, target)) {
      if ((phase->type != project::FRAMEWORKS &&
           phase->type != project::COPY_FILES) ||
          !runsInThisBuild(*phase))
        continue;

      for (const std::string &fileID : phase->files) {
        const project::BuildFile *file = findBuildFile(fileID);

        if (!file || !seen.insert(file->fileRef).second)
          continue;

        const std::string path = getFilePath(file->fileRef);

        if (getSuffix(path) == "xcframework")
          processXCFramework(file->fileRef, path, copied);
      }
    }
  }

  void processXCFramework(const std::string &id, const std::string &path,
                          std::map<std::string, std::string> &copied) {
    xcframework::XCFramework framework;
    xcframework::Library library;
    std::vector<xcframework::File> files;
    std::string platform;
    std::string variant;
    std::string error;

    if (!xcframework::getPlatform(table.get("PLATFORM_NAME"),
                                  table.get("LLVM_TARGET_TRIPLE_SUFFIX"),
                                  platform, variant)) {
      addError(path, "XCFrameworks have no libraries for the platform " +
                         table.get("PLATFORM_NAME"));
      return;
    }

    const std::string products = table.get("BUILT_PRODUCTS_DIR");

    if (!xcframework::read(path, framework, error) ||
        !xcframework::select(framework, path, platform, variant, library,
                             error) ||
        !xcframework::getFiles(path, library, products, files, error)) {
      addError(path, error);
      return;
    }

    std::string missing;

    for (const std::string &arch : getArchs(table)) {
      if (std::find(library.archs.begin(), library.archs.end(), arch) ==
          library.archs.end())
        missing += (missing.empty() ? "" : ", ") + arch;
    }

    if (!missing.empty())
      warn("note: '" + path + "' is missing architecture(s) required by this "
           "target (" +
           missing + "), but may still be link-compatible." + getWhere());

    XCFrameworkChoice &choice = xcframeworks[id];
    choice.product = util::joinPath(products, library.libraryPath);
    choice.source = util::joinPath(util::joinPath(path, library.identifier),
                                   library.libraryPath);
    Step &step = addStep("ProcessXCFramework",
                         getTitlePath(path) + " " +
                             getTitlePath(choice.product) + " " + platform +
                             (variant.empty() ? "" : " " + variant));
    step.global = true;
    step.dir = table.get("PROJECT_FILE_PATH");
    step.command = {"builtin-process-xcframework", "--xcframework", path,
                    "--platform", platform};

    if (!variant.empty())
      append(step.command, {"--environment", variant});

    append(step.command, {"--library-identifier", library.identifier,
                          "--target-path", products});
    step.inputs = {util::joinPath(path, "Info.plist")};
    step.outputs = {choice.product};

    // The linker reads the binary of a framework through this path, which
    // is a link in a framework with versions.
    if (getSuffix(choice.product) == "framework")
      step.outputs.push_back(
          util::joinPath(choice.product, getStem(choice.product)));

    std::vector<std::string> conflicts;

    for (const xcframework::File &item : files) {
      step.inputs.push_back(item.from);

      if (item.to != choice.product)
        step.outputs.push_back(item.to);

      const auto taken = copied.insert(std::make_pair(item.to, path));

      if (!taken.second && taken.first->second != path)
        conflicts.push_back(item.to);
    }

    // Another step can move the one above in memory.
    for (const std::string &file : conflicts)
      addError(file, "Multiple commands produce '" + file + "'");
  }

  // Settings that change what Xcode builds and have no effect here. Only
  // values that would change the product are named.
  void checkSettings() {
    if (willSign() && !getWrapperDir().empty() && getIdentity() != "-" &&
        !isProvisionable()) {
      for (const char *setting :
           {"PROVISIONING_PROFILE_SPECIFIER", "PROVISIONING_PROFILE"}) {
        if (table.get(setting).empty())
          continue;

        warn(std::string("warning: ") + setting +
             " has no effect, no provisioning profile is embedded" +
             getWhere());
        break;
      }
    }

    // The debug dylib serves the previews of Xcode. No default sets this, so
    // the project asks for it.
    if (table.isYes("ENABLE_DEBUG_DYLIB") &&
        table.get("MACH_O_TYPE") == "mh_execute")
      warn("warning: ENABLE_DEBUG_DYLIB has no effect, the executable is "
           "built as with NO" +
           getWhere());

    if (!table.get("TOOLCHAINS").empty())
      warn("warning: TOOLCHAINS has no effect, the build runs the tools that "
           "xcrun finds" +
           getWhere());
  }

  // What replaceToolPaths() did to 'script', once for each script.
  void noteToolPaths(const std::string &note, const std::string &script) {
    if (!note.empty())
      warn(note + " (" + script + " in target '" + target.name +
           "' from project '" + project.name + "')");
  }

  void warn(const std::string &warning) {
    if (std::find(warnings.begin(), warnings.end(), warning) ==
        warnings.end())
      warnings.push_back(warning);
  }

  void plan() {
    if (target.kind == project::LEGACY) {
      steps.push_back(planLegacyTarget(target, table, table.get("ACTION")));
      return;
    }

    if (table.get("ACTION") == "installhdrs") {
      planHeaders();
      return;
    }

    processXCFrameworks();
    findAssetSymbols();

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if ((phase->type == project::SOURCES ||
           phase->type == project::RESOURCES) &&
          runsInThisBuild(*phase))
        checkFileTypes(*phase);

      if (runsInThisBuild(*phase)) {
        checkPhase(*phase);
      }
    }

    checkTarget();
    checkPackages();

    if (target.kind == project::NATIVE)
      checkSettings();
    checkTestFramework();
    writeOverlay();
    writeHeaderMaps();
    writeModuleMaps();
    writeVersionSource();
    processEntitlements();

    const std::vector<const project::BuildPhase *> phases =
        graph::getPhases(project, target);
    bool hasFrameworks = false;
    bool linked = false;

    for (const project::BuildPhase *phase : phases)
      hasFrameworks |= phase->type == project::FRAMEWORKS;

    bool plannedSymbols = !assetSymbols.generate;

    for (const project::BuildPhase *phase : phases) {
      if (!runsInThisBuild(*phase))
        continue;

      // As Xcode does: after the phases before the sources, such as a script
      // that makes a catalog, and before the first source is compiled.
      if (!plannedSymbols && phase->type == project::SOURCES) {
        steps.push_back(
            planAssetSymbols(assetSymbols, table, getAssetCompiler()));
        plannedSymbols = true;
      }

      switch (phase->type) {
      case project::HEADERS:
        copyHeaders(*phase);
        break;
      case project::SOURCES:
        compileAndLink(/*linkNow=*/false, linked);

        if (!hasFrameworks)
          compileAndLink(/*linkNow=*/true, linked);
        break;
      case project::FRAMEWORKS:
        compileAndLink(/*linkNow=*/true, linked);
        break;
      case project::RESOURCES: {
        const size_t catalogs = assetCatalogs.size();
        copyResources(*phase);

        if (assetCatalogs.size() != catalogs)
          assetCatalogPosition = steps.size();

        break;
      }
      case project::COPY_FILES:
        copyFiles(*phase);
        break;
      case project::SHELL_SCRIPT:
        runScript(*phase);
        break;
      default:
        break;
      }
    }

    const build::ProductExtras *extras =
        build::getProductExtras(table.get("PRODUCT_TYPE"));
    bool stub = false;

    if (extras && extras->stubSetting && !linked) {
      stub = addStubProgram(*extras);
      linked = stub;

      if (stub && extras->stubCatalog)
        addStubCatalog(*extras);
    }

    linkStoryboards(phases);
    compileAssetCatalogs(!storyboards.empty());
    warnOfExternalProgram();
    copyModuleMaps();
    processInfoPlist();
    validateWatchContent();
    copySanitizerLibraries();

    if (linked) {
      linkProduct();
      linkFramework();
      if (!stub)
        strip();

      setPermissions();
      codeSign();
      touchWrapper();
    } else if (hasNoArchs()) {
      linkProduct();
      linkFramework(/*withExecutable=*/false);
      touchWrapper();
    }

    moveModuleMaps();
    checkExternalOutputs();
    addHeaderInputs();
    checkSwiftHeaderPath();
    checkSwiftHeaders();
  }
};

} // unnamed namespace

std::vector<std::string> getArchs(const settings::Table &table) {
  const std::vector<std::string> valid = getList(table, "VALID_ARCHS");
  std::vector<std::string> archs;

  for (const std::string &arch : getList(table, "ARCHS")) {
    bool known = valid.empty();

    for (const std::string &validArch : valid)
      known |= validArch == arch;

    if (known)
      archs.push_back(arch);
  }

  return archs;
}

settings::Table getArchSettings(const settings::Table &table,
                                const std::string &arch) {
  settings::Table archTable = table;
  archTable.push("CURRENT_ARCH", arch);
  settings::ConditionValues values = table.getConditionValues();
  values.set("arch", arch);
  values.set("variant", table.get("CURRENT_VARIANT"));
  archTable.setConditionValues(values);
  return archTable;
}

std::vector<Step>
planTarget(const project::Project &project, const project::Target &target,
           const settings::Table &table,
           const std::map<std::string, graph::TargetProduct> &products,
           std::vector<std::string> *warnings, const BuildContext &context) {
  Planner planner(project, target, table, products);
  planner.context = context;
  planner.plan();

  if (warnings)
    *warnings = planner.warnings;

  return planner.steps;
}

std::vector<std::pair<std::string, std::string>>
getProductHeaders(const project::Project &project,
                  const project::Target &target,
                  const settings::Table &table) {
  std::vector<std::pair<std::string, std::string>> headers;
  const std::map<std::string, graph::TargetProduct> none;
  Planner planner(project, target, table, none);
  planner.context.queryTools = false;
  planner.plan();
  // A library has its headers in a folder of the products named after the
  // last part of its header folder: "include" for /usr/local/include,
  // "mylib" for include/mylib (measured with dylib, static-lib and
  // multi-target). An app has them in <WRAPPER_NAME>/Headers (measured
  // with m3-hmapdeps).
  const std::string dir = util::getDirName(build::getProductPath(table));
  const std::string wrapper =
      table.get("WRAPPER_NAME").empty()
          ? dir
          : util::joinPath(dir, table.get("WRAPPER_NAME"));

  // The copies go to Versions/A/Headers of a framework with versions;
  // the overlay has the path through the link Headers.
  for (const Step &step : planner.steps) {
    // The Swift header has no source; the overlay gives both paths of it the
    // same identity (measured).
    if (step.kind == SwiftHeaderKind && installsSwiftHeader(table)) {
      headers.push_back(std::make_pair(
          step.outputs[0],
          wrapper + "/Headers/" + getSwiftHeaderName(table)));
      continue;
    }

    const bool moduleMap =
        step.kind == "Copy" && !step.inputs.empty() &&
        std::count(planner.moduleMaps.begin(), planner.moduleMaps.end(),
                   step.inputs[0]);

    if (step.kind != "CpHeader" && !moduleMap)
      continue;

    const std::string folder =
        util::getBaseName(util::getDirName(step.outputs[0]));
    headers.push_back(std::make_pair(
        wrapper + "/" + folder + "/" + util::getBaseName(step.outputs[0]),
        step.inputs[0]));
  }

  return headers;
}

std::string formatStep(const Step &step, const std::string &targetName,
                       const std::string &projectName) {
  std::string out = step.kind + " " + step.title;

  if (!step.global)
    out += " (in target '" + targetName + "' from project '" + projectName +
           "')";

  out += "\n";
  out += "    cd " + quotePlanArgument(step.dir) + "\n";

  if (!step.error.empty() && step.command.empty()) {
    out += "    error: " + step.error + "\n";
  } else if (step.command.empty()) {
    out += "    write-file " + quotePlanArgument(step.outputs[0]) + "\n";
  } else {
    out += "    ";

    for (size_t i = 0; i < step.command.size(); ++i)
      out += (i ? " " : "") + quotePlanArgument(step.command[i]);

    out += "\n";
  }

  return out + "\n";
}

std::string getTitlePath(const std::string &path) {
  std::string out;

  for (char c : path) {
    if (c == ' ' || c == '\t' || c == '\'' || c == '"' || c == '\\')
      out += '\\';

    out += c;
  }

  return out;
}

std::string quotePlanArgument(const std::string &arg) {
  std::string out;

  for (char c : arg) {
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') ||
                       std::string("_-./@:+,%^").find(c) !=
                           std::string::npos ||
                       static_cast<unsigned char>(c) >= 0x80;

    if (!plain)
      out += '\\';

    out += c;
  }

  return out;
}

} // namespace plan

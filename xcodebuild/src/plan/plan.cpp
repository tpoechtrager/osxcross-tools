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


#include "plan/plan.h"

#include <set>
#include <string>
#include <vector>

#include "graph/graph.h"
#include "plan/flags.h"
#include "util/file.h"

namespace plan {
namespace {

std::vector<std::string> getList(const settings::Table &table,
                                 const std::string &name) {
  return settings::splitList(table.get(name));
}

bool isYes(const settings::Table &table, const std::string &name) {
  return table.get(name) == "YES";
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

std::string getStem(const std::string &path) {
  const std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');
  return dot == std::string::npos ? name : name.substr(0, dot);
}

// The language of a source file for -x, or empty if it is not compiled.
std::string getLanguage(const project::FileReference &ref) {
  const std::string &type = ref.fileType();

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

  if (!type.empty())
    return std::string();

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

  return std::string();
}

// The absolute path of a file reference; empty if its base has no value.
std::string getPath(const project::Project &project,
                    const settings::Table &table, const std::string &id) {
  project::Location location;

  if (!project::locate(project, id, location))
    return std::string();

  if (location.base.empty())
    return location.path;

  const std::string base = location.base == "SOURCE_ROOT"
                               ? table.get("SRCROOT")
                               : table.get(location.base);

  if (base.empty())
    return std::string();

  return location.path.empty() ? base : util::joinPath(base, location.path);
}

struct Source {
  std::string path;
  std::string language;
  std::string compilerFlags;
};

struct Planner {
  const project::Project &project;
  const project::Target &target;
  const settings::Table &table;
  const std::map<std::string, graph::TargetProduct> &products;
  std::vector<Step> steps;
  std::set<std::string> madeDirs;

  Planner(const project::Project &p, const project::Target &t,
          const settings::Table &s,
          const std::map<std::string, graph::TargetProduct> &all)
      : project(p), target(t), table(s), products(all) {}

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
    if (dir == table.get("TARGET_BUILD_DIR")) {
      Step &step = addStep("CreateBuildDirectory", dir);
      step.global = true;
      step.dir = table.get("PROJECT_FILE_PATH");
      step.command = {"builtin-create-build-directory", dir};
      return;
    }

    addStep("MkDir", dir).command = {"/bin/mkdir", "-p", dir};
  }

  // Only native targets have header maps; aggregate targets compile
  // nothing.
  void writeHeaderMaps() {
    if (!isYes(table, "USE_HEADERMAP") || target.kind != project::NATIVE)
      return;

    const std::string dir = table.get("TARGET_TEMP_DIR");

    for (const graph::HeaderMap &map :
         graph::makeHeaderMaps(project, target, products)) {
      Step &step =
          addStep("WriteAuxiliaryFile", util::joinPath(dir, map.name));
      step.content = hmap::write(map.entries);
    }
  }

  std::vector<std::string> getHeaderMapFlags() {
    std::vector<std::string> flags;

    if (!isYes(table, "USE_HEADERMAP"))
      return flags;

    const std::string base =
        util::joinPath(table.get("TARGET_TEMP_DIR"), target.name);
    flags = {"-iquote", base + "-generated-files.hmap",
             "-I" + base + "-own-target-headers.hmap",
             "-I" + base + "-all-target-headers.hmap",
             "-iquote", base + "-project-headers.hmap"};
    return flags;
  }

  std::string getTriple(const settings::Table &archTable,
                        const std::string &arch) {
    return arch + "-apple-" + archTable.get("LLVM_TARGET_TRIPLE_OS_VERSION") +
           archTable.get("LLVM_TARGET_TRIPLE_SUFFIX");
  }

  std::vector<Source> getSources() {
    std::vector<Source> sources;

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if (phase->type != project::SOURCES)
        continue;

      for (const std::string &fileID : phase->files) {
        auto file = project.buildFiles.find(fileID);

        if (file == project.buildFiles.end())
          continue;

        auto ref = project.fileReferences.find(file->second.fileRef);

        if (ref == project.fileReferences.end())
          continue;

        Source source;
        source.language = getLanguage(ref->second);
        source.path = getPath(project, table, ref->first);
        source.compilerFlags = file->second.compilerFlags;

        if (!source.language.empty() && !source.path.empty())
          sources.push_back(source);
      }
    }

    return sources;
  }

  std::string getObjectPath(const settings::Table &archTable,
                            const Source &source) {
    return util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                          getStem(source.path) + ".o");
  }

  void compile(const Source &source, const std::string &arch) {
    const settings::Table archTable = getArchSettings(table, arch);
    const std::string object = getObjectPath(archTable, source);
    const std::string base = object.substr(0, object.size() - 2);
    Language language = LANGUAGE_C;
    parseLanguage(source.language, language);
    const bool cxx = language == LANGUAGE_CXX || language == LANGUAGE_OBJCXX;

    Step &step = addStep(
        "CompileC", object + " " + source.path + " normal " + arch + " " +
                        source.language +
                        " com.apple.compilers.llvm.clang.1_0.compiler");
    std::vector<std::string> &c = step.command;
    c = {"xcrun", "clang", "-x", source.language, "-target",
         getTriple(archTable, arch)};
    append(c, getWarningFlags(archTable, language, /*afterSysroot=*/false));
    append(c, getWarningFlags(archTable, language, /*afterSysroot=*/true));
    append(c, getLanguageFlags(archTable, language));
    append(c, getHeaderMapFlags());

    for (const std::string &dir : getList(archTable, "HEADER_SEARCH_PATHS"))
      c.push_back("-I" + dir);

    const std::string derived = archTable.get("DERIVED_FILE_DIR");
    c.push_back("-I" + derived + "-normal/" + arch);
    c.push_back("-I" + derived + "/" + arch);
    c.push_back("-I" + derived);

    for (const std::string &dir :
         getList(archTable, "FRAMEWORK_SEARCH_PATHS"))
      c.push_back("-F" + dir);

    append(c, getList(archTable, cxx && archTable.isDefined(
                                            "OTHER_CPLUSPLUSFLAGS")
                                     ? "OTHER_CPLUSPLUSFLAGS"
                                     : "OTHER_CFLAGS"));
    append(c, settings::splitList(archTable.expand(source.compilerFlags)));
    append(c, {"-MMD", "-MT", "dependencies", "-MF", base + ".d",
               "--serialize-diagnostics", base + ".dia", "-c", source.path,
               "-o", object});
  }

  // The flags of the files in the Frameworks phase.
  std::vector<std::string> getLinkedLibraries() {
    std::vector<std::string> flags;

    for (const project::BuildPhase *phase :
         graph::getPhases(project, target)) {
      if (phase->type != project::FRAMEWORKS)
        continue;

      for (const std::string &fileID : phase->files) {
        auto file = project.buildFiles.find(fileID);

        if (file == project.buildFiles.end())
          continue;

        auto ref = project.fileReferences.find(file->second.fileRef);

        if (ref == project.fileReferences.end())
          continue;

        const std::string name = util::getBaseName(ref->second.path);
        const std::string suffix = getSuffix(name);

        if (suffix == "framework") {
          flags.push_back("-framework");
          flags.push_back(getStem(name));
        } else if (name.compare(0, 3, "lib") == 0 &&
                   (suffix == "a" || suffix == "dylib" || suffix == "tbd")) {
          flags.push_back("-l" + getStem(name).substr(3));
        } else {
          const std::string path = getPath(project, table, ref->first);
          flags.push_back(path.empty() ? name : path);
        }
      }
    }

    return flags;
  }

  // Links the objects of one architecture into output.
  void link(const std::vector<Source> &sources, const std::string &arch,
            const std::string &output) {
    const settings::Table archTable = getArchSettings(table, arch);
    const std::string machOType = archTable.get("MACH_O_TYPE");
    const std::string fileList =
        util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                       archTable.get("PRODUCT_NAME") + ".LinkFileList");
    std::string objects;
    bool cxx = false;
    bool objc = false;

    for (const Source &source : sources) {
      objects += getObjectPath(archTable, source) + "\n";
      cxx |= source.language == "c++" || source.language == "objective-c++";
      objc |= source.language == "objective-c" ||
              source.language == "objective-c++";
    }

    addStep("WriteAuxiliaryFile", fileList).content = objects;

    if (machOType == "staticlib") {
      Step &step = addStep("Libtool", output + " normal " + arch);
      step.command = {"xcrun", "libtool", "-static", "-arch_only", arch,
                      "-D", "-syslibroot", archTable.get("SDKROOT")};

      for (const std::string &dir :
           getList(archTable, "LIBRARY_SEARCH_PATHS"))
        step.command.push_back("-L" + dir);

      append(step.command,
             {"-filelist", fileList, "-dependency_info",
              util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                             archTable.get("PRODUCT_NAME") +
                                 "_libtool_dependency_info.dat"),
              "-o", output});
      return;
    }

    Step &step = addStep("Ld", output + " normal " + arch);
    std::vector<std::string> &c = step.command;
    c = {"xcrun", cxx ? "clang++" : "clang", "-Xlinker", "-reproducible",
         "-target", getTriple(archTable, arch)};

    if (machOType == "mh_dylib")
      c.push_back("-dynamiclib");
    else if (machOType == "mh_bundle")
      c.push_back("-bundle");

    append(c, {"-isysroot", archTable.get("SDKROOT"),
               "-O" + archTable.get("GCC_OPTIMIZATION_LEVEL")});

    // The directory of the eager linking stubs is only in the log; see
    // SKIPPED_ARGUMENT_REGEXES in tests/scripts/oracle-compare.py.
    for (const std::string &dir : getList(archTable, "LIBRARY_SEARCH_PATHS"))
      c.push_back("-L" + dir);

    for (const std::string &dir :
         getList(archTable, "FRAMEWORK_SEARCH_PATHS"))
      c.push_back("-F" + dir);

    append(c, {"-filelist", fileList});

    if (machOType == "mh_dylib")
      append(c, {"-install_name", archTable.get("LD_DYLIB_INSTALL_NAME")});

    for (const std::string &path :
         getList(archTable, "LD_RUNPATH_SEARCH_PATHS"))
      append(c, {"-Xlinker", "-rpath", "-Xlinker", path});

    if (isYes(archTable, "DEAD_CODE_STRIPPING"))
      append(c, {"-Xlinker", "-dead_strip"});

    append(c, {"-Xlinker", "-object_path_lto", "-Xlinker",
               util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                              archTable.get("PRODUCT_NAME") + "_lto.o"),
               "-Xlinker", "-no_deduplicate", "-Xlinker", "-dependency_info",
               "-Xlinker", archTable.get("LD_DEPENDENCY_INFO_FILE")});

    const std::string library = archTable.get("CLANG_CXX_LIBRARY");

    if (cxx && !library.empty() && library != "compiler-default")
      c.push_back("-stdlib=" + library);

    if (objc && isYes(archTable, "CLANG_ENABLE_OBJC_ARC"))
      c.push_back("-fobjc-arc");

    if (objc)
      c.push_back("-fobjc-link-runtime");

    append(c, getList(archTable, "OTHER_LDFLAGS"));
    append(c, getLinkedLibraries());

    if (isYes(archTable, "AD_HOC_CODE_SIGNING_ALLOWED"))
      append(c, {"-Xlinker", "-no_adhoc_codesign"});

    // Without DYLIB_COMPATIBILITY_VERSION and DYLIB_CURRENT_VERSION in the
    // project, Apple's link line has neither option.
    if (machOType == "mh_dylib" &&
        archTable.isDefined("DYLIB_COMPATIBILITY_VERSION"))
      append(c, {"-compatibility_version",
                 archTable.get("DYLIB_COMPATIBILITY_VERSION")});

    if (machOType == "mh_dylib" && archTable.isDefined("DYLIB_CURRENT_VERSION"))
      append(c, {"-current_version", archTable.get("DYLIB_CURRENT_VERSION")});

    append(c, {"-o", output});
  }

  void compileAndLink(bool linkNow, bool &linked) {
    const std::vector<Source> sources = getSources();
    const std::vector<std::string> archs = getArchs(table);

    if (!linkNow) {
      for (const Source &source : sources) {
        for (const std::string &arch : archs)
          compile(source, arch);
      }

      return;
    }

    if (linked || sources.empty() || archs.empty() ||
        table.get("MACH_O_TYPE").empty())
      return;

    linked = true;
    const std::string product = util::joinPath(
        table.get("TARGET_BUILD_DIR"), table.get("EXECUTABLE_PATH"));
    makeDir(util::getDirName(product));

    if (archs.size() == 1) {
      link(sources, archs[0], product);
      return;
    }

    std::vector<std::string> binaries;

    for (const std::string &arch : archs) {
      const settings::Table archTable = getArchSettings(table, arch);
      const std::string binary =
          util::joinPath(archTable.get("PER_ARCH_OBJECT_FILE_DIR"),
                         "Binary/" + archTable.get("EXECUTABLE_NAME"));
      link(sources, arch, binary);
      binaries.push_back(binary);
    }

    std::string archList;

    for (const std::string &arch : archs)
      archList += (archList.empty() ? "" : "\\ ") + arch;

    Step &step =
        addStep("CreateUniversalBinary", product + " normal " + archList);
    step.command = {"xcrun", "lipo", "-create"};
    append(step.command, binaries);
    append(step.command, {"-output", product});
  }

  bool runsInThisBuild(const project::BuildPhase &phase) {
    return !phase.runOnlyForDeploymentPostprocessing ||
           isYes(table, "DEPLOYMENT_POSTPROCESSING");
  }

  void copyHeaders(const project::BuildPhase &phase) {
    for (const std::string &fileID : phase.files) {
      auto file = project.buildFiles.find(fileID);

      if (file == project.buildFiles.end())
        continue;

      bool isPublic = false;
      bool isPrivate = false;

      for (const std::string &attribute : file->second.attributes) {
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
          getPath(project, table, file->second.fileRef);
      const std::string dir =
          folder[0] == '/' ? table.get("TARGET_BUILD_DIR") + folder
                           : util::joinPath(table.get("TARGET_BUILD_DIR"),
                                            folder);
      const std::string destination =
          util::joinPath(dir, util::getBaseName(source));
      // Apple's log has no MkDir for the headers of an absolute folder.
      if (folder[0] != '/')
        makeDir(dir);

      addStep("CpHeader", destination + " " + source).command = {
          "/bin/cp", "-p", source, destination};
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

    for (const std::string &fileID : phase.files) {
      auto file = project.buildFiles.find(fileID);

      if (file == project.buildFiles.end())
        continue;

      const std::string source =
          getPath(project, table, file->second.fileRef);

      if (source.empty())
        continue;

      makeDir(dir);
      addStep("Copy", util::joinPath(dir, util::getBaseName(source)) + " " +
                          source)
          .command = {"/bin/cp", "-R", source, dir + "/"};
    }
  }

  void runScript(const project::BuildPhase &phase) {
    const std::string name = phase.name.empty() ? "Run Script" : phase.name;
    const std::string script = util::joinPath(
        table.get("TARGET_TEMP_DIR"), "Script-" + phase.id + ".sh");
    const std::string shell =
        phase.shellPath.empty() ? "/bin/sh" : phase.shellPath;
    addStep("WriteAuxiliaryFile", script).content =
        "#!" + shell + "\n" + phase.shellScript;
    addStep("PhaseScriptExecution", quoteArgument(name) + " " + script)
        .command = {"/bin/sh", "-c", script};
  }

  void codeSign() {
    const std::string identity = table.get("CODE_SIGN_IDENTITY");

    if (!isYes(table, "CODE_SIGNING_ALLOWED") || identity.empty() ||
        table.get("MACH_O_TYPE").empty())
      return;

    const std::string path = table.get("CODESIGNING_FOLDER_PATH");
    addStep("CodeSign", path).command = {"codesign", "--force", "--sign",
                                         identity, "--timestamp=none", path};
  }

  void plan() {
    writeHeaderMaps();

    const std::vector<const project::BuildPhase *> phases =
        graph::getPhases(project, target);
    bool hasFrameworks = false;
    bool linked = false;

    for (const project::BuildPhase *phase : phases)
      hasFrameworks |= phase->type == project::FRAMEWORKS;

    for (const project::BuildPhase *phase : phases) {
      if (!runsInThisBuild(*phase))
        continue;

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

    if (linked)
      codeSign();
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
  archTable.setConditionValues(values);
  return archTable;
}

std::vector<Step>
planTarget(const project::Project &project, const project::Target &target,
           const settings::Table &table,
           const std::map<std::string, graph::TargetProduct> &products) {
  Planner planner(project, target, table, products);
  planner.plan();
  return planner.steps;
}

std::string formatStep(const Step &step, const std::string &targetName,
                       const std::string &projectName) {
  std::string out = step.kind + " " + step.title;

  if (!step.global)
    out += " (in target '" + targetName + "' from project '" + projectName +
           "')";

  out += "\n";
  out += "    cd " + quoteArgument(step.dir) + "\n";

  if (step.command.empty()) {
    out += "    write-file " + quoteArgument(step.title) + "\n";
  } else {
    out += "    ";

    for (size_t i = 0; i < step.command.size(); ++i)
      out += (i ? " " : "") + quoteArgument(step.command[i]);

    out += "\n";
  }

  return out + "\n";
}

std::string quoteArgument(const std::string &arg) {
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

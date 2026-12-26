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


// Synchronized folders (src/project/sync-folders.h), read from the
// projects sync-folders and sync-types (harness::projectDir()). The expected
// build phases are those that Xcode 26.6 wrote into the PIF of the same
// projects (one line for each file: phase, path, header visibility, flags,
// platform filters). The Tool target of sync-folders names two folders;
// Xcode mixes the second one into the first, xc-project-build appends it
// (a known difference), so the expected lines are in the order of the
// folders.

#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "project/project.h"
#include "test-framework/files.h"
#include "harness/program.h"
#include "test-framework/test.h"

namespace {

struct ExpectedTree {
  const char *project;
  const char *folder;
  const char *tree;
};

struct Expected {
  const char *project;
  const char *target;
  const char *phases;
};

const Expected Targets[] = {
    {"sync-types", "FwTypes",
     R"(headers: Types/f11_h.h
headers: Types/f12_hpp.hpp
headers: Types/f13_hh.hh
headers: Types/f14_hxx.hxx
headers: Types/f16_pch.pch
sources: Types/sub/nested.c
sources: Types/f00_c.c
sources: Types/f01_m.m
sources: Types/f02_mm.mm
sources: Types/f03_cpp.cpp
sources: Types/f04_cc.cc
sources: Types/f05_cxx.cxx
sources: Types/f06_c++.c++
sources: Types/f07_C.C
sources: Types/f08_s.s
sources: Types/f09_S.S
sources: Types/f10_asm.asm
sources: Types/f19_defs.defs
sources: Types/f20_l.l
sources: Types/f21_lm.lm
sources: Types/f22_y.y
sources: Types/f23_ym.ym
sources: Types/f24_metal.metal
sources: Types/f25_swift.swift
sources: Types/Makefile
frameworks: Types/f43_a.a
frameworks: Types/f44_dylib.dylib
frameworks: Types/f45_tbd.tbd
resources: Types/entry
resources: Types/f15_inl.inl
resources: Types/f18_def.def
resources: Types/f26_plist.plist
resources: Types/f27_strings.strings
resources: Types/f28_stringsdict.stringsdict
resources: Types/f29_xcstrings.xcstrings
resources: Types/f30_json.json
resources: Types/f31_txt.txt
resources: Types/f32_md.md
resources: Types/f33_rtf.rtf
resources: Types/f34_html.html
resources: Types/f35_png.png
resources: Types/f36_jpg.jpg
resources: Types/f37_pdf.pdf
resources: Types/f38_icns.icns
resources: Types/f39_xib.xib
resources: Types/f40_storyboard.storyboard
resources: Types/f41_xcconfig.xcconfig
resources: Types/f46_o.o
resources: Types/f47_sh.sh
resources: Types/f48_py.py
)"},
    {"sync-types", "ToolTypes",
     R"(sources: Types/sub/nested.c
sources: Types/f00_c.c
sources: Types/f01_m.m
sources: Types/f02_mm.mm
sources: Types/f03_cpp.cpp
sources: Types/f04_cc.cc
sources: Types/f05_cxx.cxx
sources: Types/f06_c++.c++
sources: Types/f07_C.C
sources: Types/f08_s.s
sources: Types/f09_S.S
sources: Types/f10_asm.asm
sources: Types/f19_defs.defs
sources: Types/f20_l.l
sources: Types/f21_lm.lm
sources: Types/f22_y.y
sources: Types/f23_ym.ym
sources: Types/f24_metal.metal
sources: Types/f25_swift.swift
sources: Types/Makefile
frameworks: Types/f43_a.a
frameworks: Types/f44_dylib.dylib
frameworks: Types/f45_tbd.tbd
)"},
    {"sync-types", "AppTypes",
     R"(sources: Types/sub/nested.c
sources: Types/f00_c.c
sources: Types/f01_m.m
sources: Types/f02_mm.mm
sources: Types/f03_cpp.cpp
sources: Types/f04_cc.cc
sources: Types/f05_cxx.cxx
sources: Types/f06_c++.c++
sources: Types/f07_C.C
sources: Types/f08_s.s
sources: Types/f09_S.S
sources: Types/f10_asm.asm
sources: Types/f19_defs.defs
sources: Types/f20_l.l
sources: Types/f21_lm.lm
sources: Types/f22_y.y
sources: Types/f23_ym.ym
sources: Types/f24_metal.metal
sources: Types/f25_swift.swift
sources: Types/Makefile
frameworks: Types/f43_a.a
frameworks: Types/f44_dylib.dylib
frameworks: Types/f45_tbd.tbd
resources: Types/entry
resources: Types/f15_inl.inl
resources: Types/f18_def.def
resources: Types/f26_plist.plist
resources: Types/f27_strings.strings
resources: Types/f28_stringsdict.stringsdict
resources: Types/f29_xcstrings.xcstrings
resources: Types/f30_json.json
resources: Types/f31_txt.txt
resources: Types/f32_md.md
resources: Types/f33_rtf.rtf
resources: Types/f34_html.html
resources: Types/f35_png.png
resources: Types/f36_jpg.jpg
resources: Types/f37_pdf.pdf
resources: Types/f38_icns.icns
resources: Types/f39_xib.xib
resources: Types/f40_storyboard.storyboard
resources: Types/f41_xcconfig.xcconfig
resources: Types/f46_o.o
resources: Types/f47_sh.sh
resources: Types/f48_py.py
)"},
    {"sync-types", "FwPkgs",
     R"(sources: Pkgs/D.xcdatamodeld
sources: Pkgs/Doc.docc
sources: Pkgs/plain.c
frameworks: Pkgs/F.framework
frameworks: Pkgs/X.xcframework
resources: Pkgs/loc2/Only.strings
resources: Pkgs/sub/n.strings
resources: Pkgs/A.app
resources: Pkgs/B.bundle
resources: Pkgs/Main.storyboard
resources: Pkgs/P.xcassets
resources: Pkgs/R.rtfd
resources: Pkgs/S.scnassets
)"},
    {"sync-types", "ToolPkgs",
     R"(sources: Pkgs/D.xcdatamodeld
sources: Pkgs/Doc.docc
sources: Pkgs/plain.c
frameworks: Pkgs/F.framework
frameworks: Pkgs/X.xcframework
)"},
    {"sync-types", "AppPkgs",
     R"(sources: Pkgs/D.xcdatamodeld
sources: Pkgs/Doc.docc
sources: Pkgs/plain.c
frameworks: Pkgs/F.framework
frameworks: Pkgs/X.xcframework
resources: Pkgs/loc2/Only.strings
resources: Pkgs/sub/n.strings
resources: Pkgs/A.app
resources: Pkgs/B.bundle
resources: Pkgs/Main.storyboard
resources: Pkgs/P.xcassets
resources: Pkgs/R.rtfd
resources: Pkgs/S.scnassets
)"},
    {"sync-types", "FwLoc",
     R"(resources: Loc/lone/Lone.storyboard
resources: Loc/mixed/code.c
resources: Loc/mixed/InfoPlist.strings
resources: Loc/mixed/res.txt
resources: Loc/nolproj/Base.strings
resources: Loc/sb2/Sb2.storyboard
resources: Loc/top/Localizable.strings
resources: Loc/top/Localizable.stringsdict
resources: Loc/two/Two.storyboard
resources: Loc/xib/Xib.xib
resources: Loc/xib2/X2.xib
)"},
    {"sync-types", "AppEdge2",
     R"(sources: Edge2/.hdir/h.c
sources: Edge2/noext.dir/inner.c
sources: Edge2/realdir/r.c
sources: Edge2/emptyfile.c
sources: Edge2/main.c
sources: Edge2/up.SWIFT
resources: Edge2/a.tar.gz
resources: Edge2/lc.xcassets
resources: Edge2/ld.bundle
resources: Edge2/up.JSON
resources: Edge2/up.Plist
resources: Edge2/up.PNG
)"},
    {"sync-types", "FwEdge2",
     R"(headers: Edge2/up.H
sources: Edge2/.hdir/h.c
sources: Edge2/noext.dir/inner.c
sources: Edge2/realdir/r.c
sources: Edge2/emptyfile.c
sources: Edge2/main.c
sources: Edge2/up.SWIFT
resources: Edge2/a.tar.gz
resources: Edge2/lc.xcassets
resources: Edge2/ld.bundle
resources: Edge2/up.JSON
resources: Edge2/up.Plist
resources: Edge2/up.PNG
)"},
    {"sync-types", "FwExc",
     R"(headers: Exc/Priv.h [Private]
headers: Exc/Proj.h
headers: Exc/Pub.h [Public]
headers: Exc/PubPriv.h [Public]
sources: Exc/Plain.c
)"},
    {"sync-folders", "Tool",
     R"(sources: Extra/explicit.c
sources: ToolSrc/aa/zz.c
sources: ToolSrc/sub/deeper/d.c
sources: ToolSrc/sub/inner.c
sources: ToolSrc/_under.c
sources: ToolSrc/.hidden.c
sources: ToolSrc/Ä-umlaut.c
sources: ToolSrc/a9.c
sources: ToolSrc/a10.c
sources: ToolSrc/ab.c
sources: ToolSrc/alpha.c
sources: ToolSrc/flags.c flags=-DSYNC_FLAG=1
sources: ToolSrc/lib.s
sources: ToolSrc/main.c
sources: ToolSrc/mm.m
sources: ToolSrc/under score.c
sources: ToolSrc/x.cpp
sources: ToolSrc/Zeta.c
sources: Shared/Tool2Main/main2.c
sources: Shared/s1.c
sources: Shared/s2.c
)"},
    {"sync-folders", "Tool2",
     R"(sources: Shared/Tool2Main/main2.c
sources: Shared/s1.c
)"},
    {"sync-folders", "Fw",
     R"(headers: FwSrc/sub/SubPub.h [Public]
headers: FwSrc/Fw.h [Public]
headers: FwSrc/Priv.h [Private]
headers: FwSrc/Proj.h
sources: FwSrc/impl.m
sources: FwSrc/ios_only.m filters=ios
sources: FwSrc/typed.dat
resources: FwSrc/Plain/p.txt
resources: FwSrc/Localizable.strings
resources: FwSrc/Raw
resources: FwSrc/res.json
resources: FwSrc/zz-res.txt
copy-files: FwSrc/extra.txt
)"},
    {"sync-folders", "App",
     R"(sources: AppSrc/main.m
resources: AppSrc/app.json
resources: AppSrc/app.xcconfig
resources: AppSrc/Info.plist
)"},
};

// The group trees of the folders in the PIF of Xcode: name, type and, for
// the files of a variant group, the region. EmptyDir (an empty folder that
// git cannot keep) is not in the project.
const ExpectedTree Trees[] = {
    {"sync-types", "Types",
     R"(sub  group
  nested.c  file:sourcecode.c.c
entry  file:text
f00_c.c  file:sourcecode.c.c
f01_m.m  file:sourcecode.c.objc
f02_mm.mm  file:sourcecode.cpp.objcpp
f03_cpp.cpp  file:sourcecode.cpp.cpp
f04_cc.cc  file:sourcecode.cpp.cpp
f05_cxx.cxx  file:sourcecode.cpp.cpp
f06_c++.c++  file:sourcecode.cpp.cpp
f07_C.C  file:sourcecode.cpp.cpp
f08_s.s  file:sourcecode.asm
f09_S.S  file:sourcecode.asm
f10_asm.asm  file:sourcecode.asm.asm
f11_h.h  file:sourcecode.c.h
f12_hpp.hpp  file:sourcecode.cpp.h
f13_hh.hh  file:sourcecode.cpp.h
f14_hxx.hxx  file:sourcecode.cpp.h
f15_inl.inl  file:text
f16_pch.pch  file:sourcecode.c.h
f17_modulemap.modulemap  file:sourcecode.module-map
f18_def.def  file:text
f19_defs.defs  file:sourcecode.mig
f20_l.l  file:sourcecode.lex
f21_lm.lm  file:sourcecode.lex
f22_y.y  file:sourcecode.yacc
f23_ym.ym  file:sourcecode.yacc
f24_metal.metal  file:sourcecode.metal
f25_swift.swift  file:sourcecode.swift
f26_plist.plist  file:text.plist
f27_strings.strings  file:text.plist.strings
f28_stringsdict.stringsdict  file:text.plist.stringsdict
f29_xcstrings.xcstrings  file:text.json.xcstrings
f30_json.json  file:text.json
f31_txt.txt  file:text
f32_md.md  file:net.daringfireball.markdown
f33_rtf.rtf  file:text.rtf
f34_html.html  file:text.html
f35_png.png  file:image.png
f36_jpg.jpg  file:image.jpeg
f37_pdf.pdf  file:image.pdf
f38_icns.icns  file:image.icns
f39_xib.xib  file:file.xib
f40_storyboard.storyboard  file:file.storyboard
f41_xcconfig.xcconfig  file:text.xcconfig
f42_entitlements.entitlements  file:text.plist.entitlements
f43_a.a  file:archive.ar
f44_dylib.dylib  file:compiled.mach-o.dylib
f45_tbd.tbd  file:sourcecode.text-based-dylib-definition
f46_o.o  file:compiled.object-library
f47_sh.sh  file:text.script.sh
f48_py.py  file:text.script.python
Makefile  file:sourcecode.make
)"},
    {"sync-types", "Pkgs",
     R"(loc2  group
  Only.strings  variantGroup
    Base.lproj/Only.strings  file:text.plist.strings region=Base
sub  group
  n.strings  variantGroup
    N.lproj/n.strings  file:text.plist.strings region=N
A.app  file:wrapper.application
B.bundle  file:wrapper.plug-in
D.xcdatamodeld  versionGroup:wrapper.xcdatamodeld
  D.xcdatamodel  file:wrapper.xcdatamodel
Doc.docc  file:folder.documentationcatalog
F.framework  file:wrapper.framework
Main.storyboard  variantGroup
  Base.lproj/Main.strings  file:text.plist.strings region=Base
  en.lproj/Main.strings  file:text.plist.strings region=en
P.xcassets  file:folder.assetcatalog
plain.c  file:sourcecode.c.c
Play.playground  file:file.playground
R.rtfd  file:wrapper.rtfd
S.scnassets  file:wrapper.scnassets
X.xcframework  file:wrapper.xcframework
)"},
    {"sync-types", "Loc",
     R"(lone  group
  Lone.storyboard  variantGroup
    Base.lproj/Lone.storyboard  file:file.storyboard region=Base
mixed  group
  code.c  variantGroup
    en.lproj/code.c  file:sourcecode.c.c region=en
  InfoPlist.strings  variantGroup
    de.lproj/InfoPlist.strings  file:text.plist.strings region=de
  res.txt  variantGroup
    en.lproj/res.txt  file:text region=en
    de.lproj/res.txt  file:text region=de
nolproj  group
  Base.strings  file:text.plist.strings
sb2  group
  Sb2.storyboard  variantGroup
    Base.lproj/Sb2.strings  file:text.plist.strings region=Base
top  group
  Localizable.strings  variantGroup
    Base.lproj/Localizable.strings  file:text.plist.strings region=Base
    en.lproj/Localizable.strings  file:text.plist.strings region=en
  Localizable.stringsdict  variantGroup
    Base.lproj/Localizable.stringsdict  file:text.plist.stringsdict region=Base
two  group
  Two.storyboard  variantGroup
    Base.lproj/Two.storyboard  file:file.storyboard region=Base
    en.lproj/Two.strings  file:text.plist.strings region=en
xib  group
  Xib.xib  variantGroup
    Base.lproj/Xib.xib  file:file.xib region=Base
xib2  group
  X2.xib  variantGroup
    Base.lproj/X2.xib  file:file.xib region=Base
    en.lproj/X2.strings  file:text.plist.strings region=en
)"},
    {"sync-types", "Edge2",
     R"(.hdir  group
  h.c  file:sourcecode.c.c
noext.dir  group
  inner.c  file:sourcecode.c.c
realdir  group
  r.c  file:sourcecode.c.c
a.tar.gz  file:archive.gzip
emptyfile.c  file:sourcecode.c.c
lc.xcassets  file:folder.assetcatalog
ld.bundle  file:wrapper.plug-in
main.c  file:sourcecode.c.c
up.H  file:sourcecode.cpp.h
up.JSON  file:text.json
up.Plist  file:text.plist
up.PNG  file:image.png
up.SWIFT  file:sourcecode.swift
)"},
    {"sync-types", "Exc",
     R"(Both.h  file:sourcecode.c.h
Mem.c  file:sourcecode.c.c
MemFlags.c  file:sourcecode.c.c
Plain.c  file:sourcecode.c.c
Priv.h  file:sourcecode.c.h
Proj.h  file:sourcecode.c.h
Pub.h  file:sourcecode.c.h
PubPriv.h  file:sourcecode.c.h
)"},
    {"sync-folders", "ToolSrc",
     R"(aa  group
  zz.c  file:sourcecode.c.c
sub  group
  deeper  group
    d.c  file:sourcecode.c.c
  inner.c  file:sourcecode.c.c
_under.c  file:sourcecode.c.c
.hidden.c  file:sourcecode.c.c
Ä-umlaut.c  file:sourcecode.c.c
a9.c  file:sourcecode.c.c
a10.c  file:sourcecode.c.c
ab.c  file:sourcecode.c.c
alpha.c  file:sourcecode.c.c
Config.xcconfig  file:text.xcconfig
data.json  file:text.json
excluded.c  file:sourcecode.c.c
flags.c  file:sourcecode.c.c
helper.h  file:sourcecode.c.h
lib.s  file:sourcecode.asm
main.c  file:sourcecode.c.c
mm.m  file:sourcecode.c.objc
notes.md  file:net.daringfireball.markdown
raw.txt  file:text
under score.c  file:sourcecode.c.c
x.cpp  file:sourcecode.cpp.cpp
Zeta.c  file:sourcecode.c.c
)"},
    {"sync-folders", "FwSrc",
     R"(Plain  group
  p.txt  file:text
sub  group
  SubPub.h  file:sourcecode.c.h
extra.txt  file:text
Fw.h  file:sourcecode.c.h
impl.m  file:sourcecode.c.objc
Info.plist  file:text.plist.xml
ios_only.m  file:sourcecode.c.objc
Localizable.strings  variantGroup
  en.lproj/Localizable.strings  file:text.plist.strings region=en
  de.lproj/Localizable.strings  file:text.plist.strings region=de
Priv.h  file:sourcecode.c.h
Proj.h  file:sourcecode.c.h
Raw  file:folder
res.json  file:text.json
typed.dat  file:sourcecode.c.c
zz-res.txt  file:text
)"},
    {"sync-folders", "AppSrc",
     R"(app.h  file:sourcecode.c.h
app.json  file:text.json
app.xcconfig  file:text.xcconfig
Info.plist  file:text.plist.xml
main.m  file:sourcecode.c.objc
)"},
    {"sync-folders", "Shared",
     R"(Tool2Main  group
  main2.c  file:sourcecode.c.c
s1.c  file:sourcecode.c.c
s2.c  file:sourcecode.c.c
)"},
};

project::Project read(const std::string &name) {
  project::Project project;
  std::string error;
  REQUIRE(project::readProject(harness::projectDir(name) + "/" + name +
                                   ".xcodeproj",
                               project, error));
  return project;
}

// The path of a file for the dump: below its synchronized folder, or the
// location of a listed file.
std::string pathOf(const project::Project &project, const std::string &id) {
  for (const auto &entry : project.fileReferences) {
    const project::FileReference &root = entry.second;
    const std::string prefix = root.id + "/";

    if (root.isa == "PBXFileSystemSynchronizedRootGroup" &&
        id.compare(0, prefix.size(), prefix) == 0)
      return root.path + "/" + id.substr(prefix.size());
  }

  project::Location location;
  return project::locate(project, id, location) ? location.path : "?";
}

std::string join(const std::vector<std::string> &strings) {
  std::string text;

  for (const std::string &s : strings)
    text += (text.empty() ? "" : ",") + s;

  return text;
}

// The build files of a target as lines "phase: path [Attribute]
// flags=... filters=...", the phases in the order headers, sources,
// frameworks, resources, copy-files.
std::string dump(const project::Project &project,
                 const project::Target &target) {
  static const struct {
    project::PhaseType type;
    const char *name;
  } PhaseNames[] = {
      {project::HEADERS, "headers"},     {project::SOURCES, "sources"},
      {project::FRAMEWORKS, "frameworks"}, {project::RESOURCES, "resources"},
      {project::COPY_FILES, "copy-files"},
  };
  std::string text;

  for (const auto &kind : PhaseNames) {
    for (const std::string &phaseID : target.buildPhases) {
      const project::BuildPhase &phase = project.buildPhases.at(phaseID);

      if (phase.type != kind.type)
        continue;

      for (const std::string &fileID : phase.files) {
        const project::BuildFile &file = project.buildFiles.at(fileID);
        text += std::string(kind.name) + ": " + pathOf(project, file.fileRef);

        for (const std::string &attribute : file.attributes)
          text += " [" + attribute + "]";

        if (!file.compilerFlags.empty())
          text += " flags=" + file.compilerFlags;

        if (!file.platformFilters.empty())
          text += " filters=" + join(file.platformFilters);

        text += "\n";
      }
    }
  }

  return text;
}

} // unnamed namespace

TEST("the build phases of the targets match the PIF of Xcode") {
  for (const Expected &expected : Targets) {
    ut::Context context(std::string(expected.project) + " " + expected.target);
    const project::Project project = read(expected.project);
    const project::Target *target = project.findTarget(expected.target);
    REQUIRE(target);
    CHECK_EQ(dump(project, *target), expected.phases);
  }
}

namespace {

std::string treeOf(const project::Project &project, const std::string &id,
                   int depth) {
  std::string text;

  for (const std::string &childID : project.fileReferences.at(id).children) {
    const project::FileReference &child = project.fileReferences.at(childID);
    std::string type = child.isa == "PBXGroup" ? "group"
                       : child.isa == "PBXVariantGroup"
                           ? "variantGroup"
                           : child.isa == "XCVersionGroup"
                                 ? "versionGroup:" + child.lastKnownFileType
                                 : "file:" + child.lastKnownFileType;

    text += std::string(depth * 2, ' ') +
            (child.isa == "PBXVariantGroup" ? child.name : child.path) +
            "  " + type;

    if (child.isa == "PBXFileReference" && !child.name.empty())
      text += " region=" + child.name;

    text += "\n" + treeOf(project, childID, depth + 1);
  }

  return text;
}

std::string findRoot(const project::Project &project,
                     const std::string &folder) {
  for (const auto &entry : project.fileReferences) {
    if (entry.second.isa == "PBXFileSystemSynchronizedRootGroup" &&
        entry.second.path == folder)
      return entry.first;
  }

  return std::string();
}

} // unnamed namespace

TEST("the group trees of synchronized folders match the PIF of Xcode") {
  for (const ExpectedTree &expected : Trees) {
    ut::Context context(std::string(expected.project) + " " + expected.folder);
    const project::Project project = read(expected.project);
    const std::string root = findRoot(project, expected.folder);
    REQUIRE(!root.empty());
    CHECK_EQ(treeOf(project, root, 0), expected.tree);
  }
}

TEST("the objects of a synchronized folder") {
  const project::Project project = read("sync-folders");
  const std::string root = findRoot(project, "FwSrc");
  const project::FileReference &sub = project.fileReferences.at(root + "/sub");
  CHECK_EQ(sub.isa, "PBXGroup");
  CHECK_EQ(sub.path, "sub");
  CHECK_EQ(sub.sourceTree, "<group>");
  CHECK_EQ(sub.parent, root);
  CHECK_EQ(join(sub.children), root + "/sub/SubPub.h");

  const project::FileReference &header =
      project.fileReferences.at(root + "/sub/SubPub.h");
  CHECK_EQ(header.isa, "PBXFileReference");
  CHECK_EQ(header.parent, root + "/sub");
  CHECK_EQ(header.lastKnownFileType, "sourcecode.c.h");

  const project::FileReference &variant =
      project.fileReferences.at(root + "/Localizable.strings");
  CHECK_EQ(variant.isa, "PBXVariantGroup");
  CHECK_EQ(variant.name, "Localizable.strings");
  CHECK_EQ(variant.parent, root);
  CHECK_EQ(join(variant.children),
           root + "/en.lproj/Localizable.strings," + root +
               "/de.lproj/Localizable.strings");
  const project::FileReference &en =
      project.fileReferences.at(root + "/en.lproj/Localizable.strings");
  CHECK_EQ(en.name, "en");
  CHECK_EQ(en.path, "en.lproj/Localizable.strings");
  CHECK_EQ(en.parent, root + "/Localizable.strings");

  project::Location location;
  REQUIRE(project::locate(project, en.id, location));
  CHECK_EQ(location.base, "SOURCE_ROOT");
  CHECK_EQ(location.path, "FwSrc/en.lproj/Localizable.strings");

  const project::BuildFile &file =
      project.buildFiles.at(project.findTarget("Fw")->id + "/" + root +
                            "/Fw.h");
  CHECK_EQ(file.fileRef, root + "/Fw.h");
  CHECK_EQ(join(file.attributes), "Public");
}

namespace {

// A project in a temporary directory with the synchronized folder "S" in
// the target T, which has a Sources and a Resources phase. The folder is
// filled by the test before readProject() runs.
std::string makeProject(const std::string &extraFields = std::string()) {
  const std::string dir = ut::tmpDir() + "/p";
  const std::string text =
      "{ archiveVersion = 1; objectVersion = 77; rootObject = R;\n"
      "objects = {\n"
      "R = { isa = PBXProject; mainGroup = G; targets = (T, ); };\n"
      "G = { isa = PBXGroup; children = (S, ); sourceTree = \"<group>\"; };\n"
      "S = { isa = PBXFileSystemSynchronizedRootGroup; path = S;\n"
      "  sourceTree = \"<group>\"; " + extraFields + " };\n"
      "T = { isa = PBXNativeTarget; name = T; buildPhases = (PS, PR, );\n"
      "  fileSystemSynchronizedGroups = (S, ); };\n"
      "PS = { isa = PBXSourcesBuildPhase; files = (); };\n"
      "PR = { isa = PBXResourcesBuildPhase; files = (); };\n"
      "}; }";
  REQUIRE(ut::writeFile(dir + "/p.xcodeproj/project.pbxproj", text));
  return dir;
}

std::string readTree(const std::string &dir, project::Project &project) {
  std::string error;
  REQUIRE(project::readProject(dir + "/p.xcodeproj", project, error));
  return treeOf(project, "S", 0);
}

} // unnamed namespace

TEST("names that Xcode leaves out of the group tree") {
  const std::string dir = makeProject();
  const char *const files[] = {
      "S/keep.c", "S/bak~", "S/x.c~", "S/.#lock.c", "S/.DS_Store",
      "S/.gitignore", "S/#auto#", "S/~f.c", "S/g~.c", "S/.git/h.c",
      "S/.svn/h.c", "S/.hg/h.c", "S/CVS/h.c", "S/d~/h.c", "S/~/h.c",
      "S/~x/h.c", "S/~x.d/h.c", "S/build/h.c", "S/.build/h.c",
      "S/node_modules/h.c", "S/Pods/h.c", "S/_x/h.c", "S/.x/h.c",
      "S/#x/h.c"};

  for (const char *file : files)
    REQUIRE(ut::writeFile(dir + "/" + file, "x\n"));

  project::Project p;
  CHECK_EQ(readTree(dir, p),
           "_x  group\n  h.c  file:sourcecode.c.c\n"
           ".build  group\n  h.c  file:sourcecode.c.c\n"
           ".x  group\n  h.c  file:sourcecode.c.c\n"
           "#x  group\n  h.c  file:sourcecode.c.c\n"
           "~x  group\n"
           "~x.d  group\n"
           "build  group\n  h.c  file:sourcecode.c.c\n"
           "node_modules  group\n  h.c  file:sourcecode.c.c\n"
           "Pods  group\n  h.c  file:sourcecode.c.c\n"
           ".gitignore  file:text\n"
           "#auto#  file:text\n"
           "~f.c  file:sourcecode.c.c\n"
           "g~.c  file:sourcecode.c.c\n"
           "keep.c  file:sourcecode.c.c\n");
  CHECK(p.warnings.empty());
}

TEST("symbolic links are files and are not followed") {
  const std::string dir = makeProject();
  REQUIRE(ut::writeFile(dir + "/S/real.c", "int r;\n"));
  REQUIRE(ut::writeFile(dir + "/S/real.txt", "t\n"));
  REQUIRE(ut::writeFile(dir + "/S/realdir/r.c", "int r;\n"));
  REQUIRE(ut::makeSymlink("real.c", dir + "/S/link.c"));
  REQUIRE(ut::makeSymlink("real.txt", dir + "/S/linktxt.c"));
  REQUIRE(ut::makeSymlink("nonexistent.c", dir + "/S/broken.c"));
  REQUIRE(ut::makeSymlink("realdir", dir + "/S/linkdir"));
  REQUIRE(ut::makeSymlink("realdir", dir + "/S/ld.bundle"));

  project::Project p;
  CHECK_EQ(readTree(dir, p),
           "realdir  group\n  r.c  file:sourcecode.c.c\n"
           "broken.c  file:sourcecode.c.c\n"
           "ld.bundle  file:wrapper.plug-in\n"
           "link.c  file:sourcecode.c.c\n"
           "linkdir  file:text\n"
           "linktxt.c  file:sourcecode.c.c\n"
           "real.c  file:sourcecode.c.c\n"
           "real.txt  file:text\n");
}

TEST("the explicit file types and folders of a root group") {
  const std::string dir = makeProject(
      "explicitFileTypes = { \"typed.dat\" = sourcecode.c.c; "
      "\"sub/t.dat\" = text; }; explicitFolders = (Raw, \"sub/Raw2\", );");
  REQUIRE(ut::writeFile(dir + "/S/typed.dat", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/other.dat", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/Raw/a.txt", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/sub/t.dat", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/sub/Raw2/b.txt", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/sub/Raw/c.txt", "x\n"));

  project::Project p;
  CHECK_EQ(readTree(dir, p),
           "sub  group\n"
           "  Raw  group\n    c.txt  file:text\n"
           "  Raw2  file:folder\n"
           "  t.dat  file:text\n"
           "other.dat  file:text\n"
           "Raw  file:folder\n"
           "typed.dat  file:sourcecode.c.c\n");
  CHECK_EQ(p.buildPhases.at("PS").files.size(), 1u);
  CHECK_EQ(p.buildPhases.at("PR").files.size(), 5u);
}

TEST("a missing synchronized folder is reported") {
  const std::string dir = makeProject();
  project::Project p;
  std::string error;
  REQUIRE(project::readProject(dir + "/p.xcodeproj", p, error));
  REQUIRE(p.warnings.size() == 1u);
  CHECK_CONTAINS(p.warnings[0], "does not exist");
  CHECK(p.fileReferences.at("S").children.empty());
}

TEST("a target without the phase of a file leaves the file out") {
  const std::string dir = makeProject();
  REQUIRE(ut::writeFile(dir + "/S/a.c", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/a.h", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/a.a", "x\n"));
  REQUIRE(ut::writeFile(dir + "/S/a.txt", "x\n"));
  project::Project p;
  readTree(dir, p);
  CHECK_EQ(p.buildPhases.at("PS").files.size(), 1u); // a.c
  CHECK_EQ(p.buildPhases.at("PR").files.size(), 1u); // a.txt
  CHECK_EQ(p.buildFiles.size(), 2u);
}

TEST("the visibility of a header keeps its other attributes") {
  const std::string dir = ut::tmpDir() + "/p";
  const std::string text =
      "{ archiveVersion = 1; objectVersion = 77; rootObject = R;\n"
      "objects = {\n"
      "R = { isa = PBXProject; mainGroup = G; targets = (T, ); };\n"
      "G = { isa = PBXGroup; children = (S, ); sourceTree = \"<group>\"; };\n"
      "S = { isa = PBXFileSystemSynchronizedRootGroup; path = S;\n"
      "  exceptions = (E, ); sourceTree = \"<group>\"; };\n"
      "E = { isa = PBXFileSystemSynchronizedBuildFileExceptionSet;\n"
      "  target = T; publicHeaders = (a.h, c.h, );\n"
      "  privateHeaders = (b.h, c.h, );\n"
      "  attributesByRelativePath = { \"a.h\" = (Foo, Private, );\n"
      "    \"b.h\" = (Bar, ); \"d.h\" = (Baz, ); }; };\n"
      "T = { isa = PBXNativeTarget; name = T; buildPhases = (PH, );\n"
      "  fileSystemSynchronizedGroups = (S, ); };\n"
      "PH = { isa = PBXHeadersBuildPhase; files = (); };\n"
      "}; }";
  REQUIRE(ut::writeFile(dir + "/p.xcodeproj/project.pbxproj", text));

  for (const char *name : {"a.h", "b.h", "c.h", "d.h", "e.h"})
    REQUIRE(ut::writeFile(dir + "/S/" + name, "x\n"));

  project::Project p;
  readTree(dir, p);
  const std::string prefix = "T/S/";
  CHECK_EQ(join(p.buildFiles.at(prefix + "a.h").attributes), "Foo,Public");
  CHECK_EQ(join(p.buildFiles.at(prefix + "b.h").attributes), "Bar,Private");
  CHECK_EQ(join(p.buildFiles.at(prefix + "c.h").attributes), "Public");
  CHECK_EQ(join(p.buildFiles.at(prefix + "d.h").attributes), "Baz");
  CHECK(p.buildFiles.at(prefix + "e.h").attributes.empty());
}

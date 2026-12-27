# Shared by Makefile, tests/Makefile and fuzz/Makefile: the sources of
# xc-project-build without main.cpp, relative to src/.
LIB_SRCS = \
  project/project.cpp \
  project/sync-folders.cpp \
  project/workspace.cpp \
  project/xml.cpp \
  project/scheme.cpp \
  project/container.cpp \
  settings/assignment.cpp \
  settings/xcconfig.cpp \
  settings/table.cpp \
  settings/plist.cpp \
  sdk/sdk.cpp \
  build/defaults.cpp \
  build/settings.cpp \
  build/install.cpp \
  graph/graph.cpp \
  graph/header-maps.cpp \
  plan/flags.cpp \
  plan/analyze.cpp \
  plan/build-rules.cpp \
  plan/legacy.cpp \
  plan/lex-yacc.cpp \
  plan/plan.cpp \
  plan/program.cpp \
  plan/swift-compiler.cpp \
  plan/swift-flags.cpp \
  plan/resources.cpp \
  xcframework/xcframework.cpp \
  xcframework/create.cpp \
  exec/info-plist.cpp \
  exec/resources.cpp \
  exec/builtin.cpp \
  exec/build-directory.cpp \
  exec/install.cpp \
  exec/archive.cpp \
  exec/script-tools.cpp \
  exec/state.cpp \
  exec/executor.cpp \
  program/options.cpp \
  program/list.cpp \
  program/info.cpp \
  program/compile-commands.cpp \
  program/selection.cpp \
  program/scheme-actions.cpp \
  program/show-settings.cpp \
  program/xc-project-build.cpp

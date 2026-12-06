# Shared by Makefile and tests/Makefile, which set ROOT to the root of the
# repository before they include it.

# The sources of xcodebuild without main.cpp, relative to src/.
LIB_SRCS = \
  util/bytes.cpp \
  util/text.cpp \
  util/file.cpp \
  util/process.cpp \
  util/md5.cpp \
  plist/plist.cpp \
  plist/openstep.cpp \
  xml/xml.cpp \
  project/project.cpp \
  project/workspace.cpp \
  project/scheme.cpp \
  project/container.cpp \
  settings/assignment.cpp \
  settings/xcconfig.cpp \
  settings/table.cpp \
  hmap/hmap.cpp \
  json/json.cpp \
  sdk/sdk.cpp \
  build/defaults.cpp \
  build/settings.cpp \
  graph/graph.cpp \
  graph/header-maps.cpp \
  plan/flags.cpp \
  plan/plan.cpp \
  exec/info-plist.cpp \
  exec/builtin.cpp \
  exec/state.cpp \
  exec/executor.cpp \
  program/options.cpp \
  program/list.cpp \
  program/selection.cpp \
  program/show-settings.cpp \
  program/xcodebuild.cpp

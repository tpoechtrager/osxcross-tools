# Shared by Makefile and tests/Makefile: the sources of ditto without
# main.cpp, relative to src/.
LIB_SRCS = \
  program/options.cpp \
  program/program.cpp \
  program/console.cpp \
  copy/policy.cpp \
  copy/file-source.cpp \
  copy/walker.cpp \
  copy/directory-output.cpp \
  copy/copy.cpp \
  archive/create.cpp \
  archive/archive-output.cpp \
  archive/extract.cpp \
  archive/apple-doubles.cpp \
  filter/arch.cpp \
  filter/bom.cpp

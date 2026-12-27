# Shared by Makefile and tests/Makefile: the sources of hdiutil without
# main.cpp, relative to src/.
LIB_SRCS = \
  convert/convert.cpp \
  create/create.cpp \
  output/image-output.cpp \
  output/report.cpp \
  program/options.cpp \
  program/program.cpp \
  source/attribute-source.cpp \
  source/collector.cpp \
  source/file-source.cpp \
  verify/verify.cpp

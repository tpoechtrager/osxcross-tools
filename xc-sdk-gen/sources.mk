# Shared by Makefile, tests/Makefile and fuzz/Makefile: the sources of
# xc-sdk-gen without main.cpp, relative to src/.
LIB_SRCS = \
  extract/aea-index.cpp \
  extract/aea.cpp \
  extract/clt.cpp \
  extract/dmg-signature.cpp \
  extract/dmg.cpp \
  extract/entry-reader.cpp \
  extract/extractor.cpp \
  extract/find-installed.cpp \
  extract/index.cpp \
  extract/installed.cpp \
  extract/lion.cpp \
  extract/output.cpp \
  extract/pax-packages.cpp \
  extract/pending-files.cpp \
  extract/plan-run.cpp \
  extract/plan.cpp \
  extract/pump.cpp \
  extract/report.cpp \
  extract/router.cpp \
  extract/run.cpp \
  extract/signature.cpp \
  extract/tarballs.cpp \
  extract/threads.cpp \
  extract/verify.cpp \
  program/options.cpp \
  program/program.cpp \
  sdk/additions.cpp \
  sdk/choose.cpp \
  sdk/path.cpp \
  sdk/platforms.cpp

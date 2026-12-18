# Shared by Makefile, tests/Makefile and fuzz/Makefile: the sources of
# xc-sdk-gen without main.cpp, relative to src/.
LIB_SRCS = \
  extract/aea-index.cpp \
  extract/aea.cpp \
  extract/block-pool.cpp \
  extract/chunks.cpp \
  extract/clt.cpp \
  extract/dmg.cpp \
  extract/entry-reader.cpp \
  extract/extractor.cpp \
  extract/file-source.cpp \
  extract/index.cpp \
  extract/output.cpp \
  extract/plan-run.cpp \
  extract/plan.cpp \
  extract/report.cpp \
  extract/router.cpp \
  extract/run.cpp \
  extract/tarballs.cpp \
  extract/threads.cpp \
  extract/thread-budget.cpp \
  extract/verify.cpp \
  program/options.cpp \
  program/program.cpp \
  sdk/additions.cpp \
  sdk/choose.cpp \
  sdk/path.cpp \
  sdk/platforms.cpp

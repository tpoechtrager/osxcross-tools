# Shared by Makefile, tests/Makefile and fuzz/Makefile: the sources of
# xc-sdk-gen without main.cpp, relative to src/.
LIB_SRCS = \
  archive/aar.cpp \
  archive/aea.cpp \
  archive/cpio.cpp \
  archive/pbzx.cpp \
  archive/source.cpp \
  archive/tar.cpp \
  archive/xar.cpp \
  archive/xml.cpp \
  compress/adc.cpp \
  compress/bzip2.cpp \
  compress/gzip.cpp \
  compress/inflate.cpp \
  compress/xz.cpp \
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
  image/hfsplus.cpp \
  image/partitions.cpp \
  image/udif.cpp \
  program/options.cpp \
  program/program.cpp \
  sdk/additions.cpp \
  sdk/choose.cpp \
  sdk/path.cpp \
  sdk/platforms.cpp

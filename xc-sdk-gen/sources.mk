# Shared by Makefile, tests/Makefile and fuzz/Makefile: the sources of
# xc-sdk-gen without main.cpp, relative to src/.
LIB_SRCS = \
  archive/cpio.cpp \
  archive/pbzx.cpp \
  archive/source.cpp \
  archive/tar.cpp \
  archive/xar.cpp \
  archive/xml.cpp \
  compress/inflate.cpp \
  compress/xz.cpp \
  extract/async-sink.cpp \
  extract/chunks.cpp \
  extract/file-source.cpp \
  extract/verify.cpp \
  sdk/additions.cpp \
  sdk/choose.cpp \
  sdk/path.cpp \
  sdk/platforms.cpp

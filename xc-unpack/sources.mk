# Shared by Makefile and tests/Makefile: the sources of xc-unpack without
# main.cpp, relative to src/.
LIB_SRCS = \
  detect/detect.cpp \
  handler/aar-session.cpp \
  handler/aar.cpp \
  handler/aea.cpp \
  handler/apfs.cpp \
  handler/chunks.cpp \
  handler/compressed.cpp \
  handler/cpio.cpp \
  handler/extract-session.cpp \
  handler/handler.cpp \
  handler/macbinary.cpp \
  handler/pbzx.cpp \
  handler/pending-links.cpp \
  handler/registry.cpp \
  handler/sparse.cpp \
  handler/stream.cpp \
  handler/udif.cpp \
  handler/volume-visitors.cpp \
  handler/xar.cpp \
  handler/xip.cpp \
  io/output.cpp \
  listing/listing.cpp \
  program/options.cpp \
  program/program.cpp

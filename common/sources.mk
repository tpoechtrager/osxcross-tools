# The sources of common/, shared by the Makefiles of the tools and of the
# tests in common/. The paths are relative to common/; the tools include
# the headers as "common/<path>" with the root of the repository in the
# include path.

COMMON_SRCS = \
  plist/plist.cpp \
  util/bytes.cpp \
  util/file.cpp \
  util/glob.cpp \
  util/text.cpp

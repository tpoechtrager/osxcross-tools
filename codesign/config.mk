# Shared by Makefile and tests/Makefile, which set ROOT to the root of the
# repository before they include it: the sources of codesign.

# The sources of codesign without main.cpp, relative to src/.
LIB_SRCS = \
  util/bytes.cpp

ALL_LIB_SRCS = $(LIB_SRCS)
CRYPTO_FLAGS =
CRYPTO_LIBS =

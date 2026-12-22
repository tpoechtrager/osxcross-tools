# The external libraries of the formats module: liblzma, libdeflate and libbz2,
# and with LZFSE=1 the LZFSE library, from the system or built from the pinned
# release (see third_party/README.md).
# Included by library.mk, which needs the flags and libraries and the key of
# the library, and by library-build.mk, which compiles the objects. The
# including Makefile sets:
#
#   THIRD_PARTY_OBJ        where the objects go
#   THIRD_PARTY_SRC_ROOT   where the sources are unpacked
#   THIRD_PARTY_PROBE_DIR  where the result of the test of a system library is
#                          kept
#   CXX, CXXFLAGS (may be empty), LDFLAGS, THREAD_FLAGS, PLATFORM, show, Q
#
# It sets:
#
#   FORMATS_CPPFLAGS   the include paths and defines for the sources of the
#                      module
#   FORMATS_LIBS       the system libraries to link
#   FORMATS_OBJS       the objects of the libraries that are built
#   FORMATS_CONFIG     text that changes with the compiler, the flags and the
#                      choice of each library, for the key of the library

FORMATS_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

include $(FORMATS_DIR)/third_party/xz/xz.mk
include $(FORMATS_DIR)/third_party/libdeflate/libdeflate.mk
include $(FORMATS_DIR)/third_party/bzip2/bzip2.mk
include $(FORMATS_DIR)/third_party/lzfse/lzfse.mk
include $(FORMATS_DIR)/third_party/apple-roots/apple-roots.mk
include $(FORMATS_DIR)/known-archives/known-archives.mk

FORMATS_CPPFLAGS := $(XZ_CPPFLAGS) $(LIBDEFLATE_CPPFLAGS) $(BZIP2_CPPFLAGS) \
                    $(LZFSE_CPPFLAGS) $(APPLE_ROOTS_CPPFLAGS) \
                    $(KNOWN_ARCHIVES_CPPFLAGS)
FORMATS_LIBS := $(XZ_LIBS) $(LIBDEFLATE_LIBS) $(BZIP2_LIBS) $(LZFSE_LIBS)
FORMATS_OBJS = $(XZ_OBJS) $(LIBDEFLATE_OBJS) $(BZIP2_OBJS) $(LZFSE_OBJS)
FORMATS_CONFIG := $(CC)|$(XZ_CFLAGS)|$(LIBDEFLATE_CFLAGS)|$(BZIP2_CFLAGS)|$(LZFSE_CONFIG)|$(LZFSE_CFLAGS)|$(words $(FORMATS_OBJS))

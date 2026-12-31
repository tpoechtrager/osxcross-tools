# The sources of common/ and the platform settings, shared by the Makefiles of
# the tools and of the tests. The sources are built into libraries by
# library.mk; the paths are relative to common/. The tools include the headers
# as "common/<path>" with the root of the repository in the include path.
#
# Included more than once (library.mk and the Makefile of a tool); the guard
# keeps the += lists from growing.
ifndef COMMON_SOURCES_MK
COMMON_SOURCES_MK = 1

COMMON_SOURCES_DIR := $(dir $(lastword $(MAKEFILE_LIST)))
include $(COMMON_SOURCES_DIR)once.mk

# $(call shell_quote,<text>): the text as one word of a shell command, also if
# it has quotes (CXXFLAGS=-DNAME='a b').
shell_quote = '$(subst ','\'',$(1))'

# $(call shell_cksum,<text>): the POSIX cksum of the text, as a part of a file
# name.
shell_cksum = $(shell printf '%s' $(call shell_quote,$(1)) | cksum | tr ' ' -)

# Module "tls": libosxcross-tools-tls.a. TLS for https; tls/tls.mk sets
# MODULE_SRCS_tls, because it depends on the libraries that are used.

# Module "formats": libosxcross-tools-formats.a. The file formats and
# compression of the tools; formats/external.mk has the libraries they use.
MODULE_SRCS_formats = \
  formats/archive/aar.cpp \
  formats/archive/apple-roots.cpp \
  formats/archive/aea-signature.cpp \
  formats/archive/aea.cpp \
  formats/archive/apple-double.cpp \
  formats/archive/bom.cpp \
  formats/archive/bom-reader.cpp \
  formats/archive/bom-store.cpp \
  formats/archive/chunks.cpp \
  formats/archive/cpio.cpp \
  formats/archive/cpio-links.cpp \
  formats/archive/cpio-writer.cpp \
  formats/archive/file-source.cpp \
  formats/archive/gzip-cpio.cpp \
  formats/archive/hashing-source.cpp \
  formats/archive/known-archives.cpp \
  formats/archive/macbinary.cpp \
  formats/archive/pbzx.cpp \
  formats/archive/pkg.cpp \
  formats/archive/range.cpp \
  formats/archive/source.cpp \
  formats/archive/stream-cpio.cpp \
  formats/archive/tar.cpp \
  formats/archive/timestamp-roots.cpp \
  formats/archive/xar-member.cpp \
  formats/archive/xar-data.cpp \
  formats/archive/xar-sign.cpp \
  formats/archive/xar-writer.cpp \
  formats/archive/xar.cpp \
  formats/archive/xar-signature.cpp \
  formats/archive/xar-ticket.cpp \
  formats/archive/zip-reader.cpp \
  formats/archive/zip-writer.cpp \
  formats/compress/adc.cpp \
  formats/compress/bzip2.cpp \
  formats/compress/gzip.cpp \
  formats/compress/gzip-reference.cpp \
  formats/compress/lzbitmap.cpp \
  formats/compress/lzfse.cpp \
  formats/compress/lzvn.cpp \
  formats/compress/xz.cpp \
  formats/compress/zlib.cpp \
  formats/diskimage/attribute-source.cpp \
  formats/diskimage/collected-file.cpp \
  formats/diskimage/collector.cpp \
  formats/diskimage/convert.cpp \
  formats/diskimage/create.cpp \
  formats/diskimage/image-output.cpp \
  formats/extract/cpio-extraction.cpp \
  formats/extract/extractor.cpp \
  formats/extract/names.cpp \
  formats/extract/output.cpp \
  formats/extract/segments.cpp \
  formats/extract/tree-writer.cpp \
  formats/image/apfs/apfs-writer.cpp \
  formats/image/apfs/btree.cpp \
  formats/image/apfs/btree-writer.cpp \
  formats/image/apfs/checkpoint-writer.cpp \
  formats/image/apfs/container.cpp \
  formats/image/apfs/data-hashes.cpp \
  formats/image/apfs/file-system.cpp \
  formats/image/apfs/geometry.cpp \
  formats/image/apfs/name-tables.cpp \
  formats/image/apfs/names.cpp \
  formats/image/apfs/node-cache.cpp \
  formats/image/apfs/node.cpp \
  formats/image/apfs/object-map.cpp \
  formats/image/apfs/object.cpp \
  formats/image/apfs/records.cpp \
  formats/image/apfs/space-writer.cpp \
  formats/image/apfs/volume-info.cpp \
  formats/image/apfs/volume.cpp \
  formats/image/apfs/volume-writer.cpp \
  formats/image/car.cpp \
  formats/image/bitmap-ops.cpp \
  formats/image/car-format.cpp \
  formats/image/car-names.cpp \
  formats/image/car-reader.cpp \
  formats/image/color-profile.cpp \
  formats/image/decmpfs.cpp \
  formats/image/disk-copy.cpp \
  formats/image/exif.cpp \
  formats/image/gpt-writer.cpp \
  formats/image/hfs-btree-writer.cpp \
  formats/image/hfs-name-tables.cpp \
  formats/image/hfs-names.cpp \
  formats/image/hfsplus-writer.cpp \
  formats/image/hfs-disk.cpp \
  formats/image/hfsplus.cpp \
  formats/image/jpeg-info.cpp \
  formats/image/partitions.cpp \
  formats/image/png.cpp \
  formats/image/raw-writer.cpp \
  formats/image/sparse.cpp \
  formats/image/udif.cpp \
  formats/image/udif-checksum.cpp \
  formats/image/udif-writer.cpp \
  formats/package/bundles.cpp \
  formats/package/component-import.cpp \
  formats/package/component-package.cpp \
  formats/package/direct-component.cpp \
  formats/package/component-properties.cpp \
  formats/package/cpio-entries.cpp \
  formats/package/distribution.cpp \
  formats/package/distribution-edit.cpp \
  formats/package/output.cpp \
  formats/package/paths.cpp \
  formats/package/package-info.cpp \
  formats/package/payload.cpp \
  formats/package/package-search.cpp \
  formats/package/predicate.cpp \
  formats/package/product-archive.cpp \
  formats/package/requirements.cpp \
  formats/package/resources.cpp \
  formats/package/scripts.cpp \
  formats/package/signing.cpp \
  formats/package/tree.cpp

# Module "resources": libosxcross-tools-resources.a. Readers and writers for
# the resources of apps (string catalogs, asset catalogs, app icons).
MODULE_SRCS_resources = \
  formats/resources/app-icon.cpp \
  formats/resources/asset-catalog.cpp \
  formats/resources/icns.cpp \
  formats/resources/nib-archive.cpp \
  formats/resources/nib-encoder.cpp \
  formats/resources/object-graph.cpp \
  formats/resources/string-catalog.cpp

# Module "codesign": libosxcross-tools-codesign.a. Apple's code signature
# format: the indexed blobs, the signature (CodeDirectory, entitlements,
# constraints, embedded and detached signatures) and code requirements; and
# the verification of signatures and of bundles.
MODULE_SRCS_codesign = \
  codesign/blob/blob.cpp \
  codesign/bundle/bundle.cpp \
  codesign/bundle/detached.cpp \
  codesign/bundle/resources.cpp \
  codesign/bundle/structure.cpp \
  codesign/bundle/verify.cpp \
  codesign/distribution/check.cpp \
  codesign/distribution/code.cpp \
  codesign/distribution/entitlements.cpp \
  codesign/distribution/report.cpp \
  codesign/dmg/image.cpp \
  codesign/profile/check.cpp \
  codesign/profile/match.cpp \
  codesign/profile/profile.cpp \
  codesign/requirements/requirements.cpp \
  codesign/signature/code-directory.cpp \
  codesign/signature/constraints.cpp \
  codesign/signature/detached.cpp \
  codesign/signature/embedded.cpp \
  codesign/signature/info-plist.cpp \
  codesign/signature/resources.cpp \
  codesign/signature/separate.cpp \
  codesign/signature/stream-hash.cpp \
  codesign/signature/xcode.cpp \
  codesign/signature/entitlements.cpp \
  codesign/ticket/ticket.cpp \
  codesign/verify/arch.cpp \
  codesign/verify/cms.cpp \
  codesign/verify/directory.cpp \
  codesign/verify/disk-image.cpp \
  codesign/verify/macho.cpp \
  codesign/verify/notarization.cpp \
  codesign/verify/requirement.cpp \
  codesign/verify/signature.cpp

# Module "crypto": libosxcross-tools-crypto.a; its sources are chosen by
# crypto/crypto.mk.

# Module "base": libosxcross-tools-base.a. The system interface, utilities,
# and the readers of the base formats (base/ has one directory for each).
MODULE_SRCS_base = \
  base/http/date.cpp \
  base/http/http.cpp \
  base/http/response.cpp \
  base/http/stream.cpp \
  base/hmap/hmap.cpp \
  base/json/json.cpp \
  base/macho/archive.cpp \
  base/macho/edit.cpp \
  base/macho/file.cpp \
  base/macho/image.cpp \
  base/macho/macho.cpp \
  base/plist/convert.cpp \
  base/plist/load.cpp \
  base/plist/openstep.cpp \
  base/plist/plist.cpp \
  base/udif/trailer.cpp \
  base/util/build-info.cpp \
  base/util/bytes.cpp \
  base/util/civil-time.cpp \
  base/util/cksum.cpp \
  base/util/file.cpp \
  base/util/format.cpp \
  base/util/long-options.cpp \
  base/util/output-file.cpp \
  base/util/publisher.cpp \
  base/util/regex.cpp \
  base/util/signing-time.cpp \
  base/util/standard-output.cpp \
  base/util/text.cpp \
  base/xml/element.cpp \
  base/xml/scanner.cpp \
  base/xml/writer.cpp

# The system interface (base/platform/platform.h): base/platform/<system>/ has
# one implementation of it. PLATFORM is posix, or win32 if the compiler targets
# MinGW (GCC reports x86_64-w64-mingw32, Clang x86_64-w64-windows-gnu); set it
# to choose another one. base/platform/windows-path.cpp holds the string rules
# of Windows paths, which every system builds for the tests.
ifeq ($(origin PLATFORM),undefined)
include $(COMMON_SOURCES_DIR)compiler.mk
PLATFORM := $(if $(or $(findstring mingw,$(TARGET_MACHINE)),$(findstring windows,$(TARGET_MACHINE))),win32,posix)
endif
ifeq ($(filter $(PLATFORM),posix win32),)
$(error PLATFORM must be posix or win32, not "$(PLATFORM)")
endif
ifeq ($(PLATFORM),win32)
# The Windows tools are built static, so that they run without the DLLs of
# MinGW, and stripped (-s), which makes codesign.exe 2 MB instead of 14 MB.
# The libstdc++ of MinGW needs winpthreads; GCC links it always, Clang only
# with -pthread.
PLATFORM_LIBS = -static -s -pthread -lws2_32 -lbcrypt
THREAD_FLAGS =
EXE = .exe
else
PLATFORM_LIBS =
THREAD_FLAGS = -pthread
EXE =
endif

# A 64-bit off_t where it is 32 bits by default (32-bit Linux), so that files
# of more than 2 GiB can be read and offsets above 4 GiB reached. Every object
# is compiled with it.
LARGEFILE_FLAGS = -D_FILE_OFFSET_BITS=64

MODULE_SRCS_base += \
  base/platform/overwrite.cpp \
  base/platform/windows-error.cpp \
  base/platform/windows-path.cpp \
  base/util/glob.cpp \
  $(addprefix base/platform/$(PLATFORM)/, \
    attributes.cpp directory.cpp env.cpp file.cpp handle.cpp init.cpp \
    memory.cpp net.cpp \
    path.cpp replace.cpp server-chain.cpp terminal.cpp tree.cpp \
    lock.cpp process.cpp sandbox.cpp) \
  $(if $(filter win32,$(PLATFORM)),base/platform/win32/native.cpp)

# Threads (Thread, Mutex and Condition of base/platform/platform.h, and what
# is built on them). The POSIX systems need -pthread to link them, which
# library.mk adds to COMMON_LIB_LIBS; MinGW has it in PLATFORM_LIBS already.
# The library is always compiled with THREAD_FLAGS; a tool links these objects
# only if it calls them.
MODULE_SRCS_base += \
  base/platform/$(PLATFORM)/thread.cpp \
  base/util/ordered-pool.cpp \
  base/util/thread-budget.cpp \
  base/util/worker-pool.cpp

endif

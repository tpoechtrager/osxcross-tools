# Builds codesign and xcodebuild.
#
#   make                  builds both
#   make install          installs both into $(DESTDIR)$(PREFIX)/bin
#   make check            runs the tests of both, of common/ and of
#                         test-framework/
#   make clean
#
# Variables on the command line (CXX, CXXFLAGS, PREFIX, V=0,
# ENABLE_OPENSSL, ...) are passed on to the Makefiles of the tools.

TOOLS = codesign xcodebuild

.PHONY: all install check clean $(TOOLS)

all: $(TOOLS)

$(TOOLS):
	$(MAKE) -C $@

install:
	$(MAKE) -C codesign install
	$(MAKE) -C xcodebuild install

check:
	$(MAKE) -C codesign check
	$(MAKE) -C xcodebuild check
	$(MAKE) -C common check
	$(MAKE) -C test-framework check

clean:
	$(MAKE) -C codesign clean
	$(MAKE) -C xcodebuild clean
	$(MAKE) -C common clean
	$(MAKE) -C test-framework clean

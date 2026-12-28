# Shared by Makefile, tests/Makefile and fuzz/Makefile: the sources of
# codesign without main.cpp, relative to src/. The crypto backends are in
# ../common/crypto/ (see crypto.mk there).
LIB_SRCS = \
  dmg/dmg.cpp \
  dmg/encrypted.cpp \
  dmg/write.cpp \
  identity/identity.cpp \
  identity/team.cpp \
  policy/names.cpp \
  sign/exec-segment.cpp \
  sign/identifier.cpp \
  sign/common.cpp \
  sign/macho.cpp \
  sign/dmg.cpp \
  sign/detached.cpp \
  verify/dmg.cpp \
  verify/profiles.cpp \
  verify/trust.cpp \
  display/display.cpp \
  bundle/resources.cpp \
  bundle/detached.cpp \
  bundle/changes.cpp \
  bundle/code.cpp \
  program/options.cpp \
  program/codesign.cpp

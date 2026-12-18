# Shared by Makefile and tests/Makefile, which set ROOT to the root of the
# repository and OBJ to their object directory before they include it: the
# sources of codesign. The crypto backends are in ../common/crypto/ (see
# crypto.mk there).

# The sources of codesign without main.cpp, relative to src/.
LIB_SRCS = \
  dmg/dmg.cpp \
  signature/blob.cpp \
  signature/code-directory.cpp \
  signature/constraints.cpp \
  signature/entitlements.cpp \
  signature/detached.cpp \
  signature/embedded.cpp \
  requirements/requirements.cpp \
  identity/identity.cpp \
  identity/keychain.cpp \
  policy/directory.cpp \
  policy/names.cpp \
  sign/exec-segment.cpp \
  sign/identifier.cpp \
  sign/common.cpp \
  sign/macho.cpp \
  sign/dmg.cpp \
  sign/detached.cpp \
  verify/signature.cpp \
  verify/macho.cpp \
  verify/dmg.cpp \
  display/display.cpp \
  verify/requirement.cpp \
  bundle/bundle.cpp \
  bundle/resources.cpp \
  bundle/detached.cpp \
  bundle/changes.cpp \
  bundle/code.cpp \
  program/options.cpp \
  program/codesign.cpp

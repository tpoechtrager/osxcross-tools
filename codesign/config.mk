# Shared by Makefile and tests/Makefile, which set ROOT to the root of the
# repository and OBJ to their object directory before they include it: the
# sources of codesign. The crypto backends are in ../common/crypto/ (see
# crypto.mk there).

# The sources of codesign without main.cpp, relative to src/.
LIB_SRCS = \
  util/regex.cpp \
  http/http.cpp \
  der/der.cpp \
  dmg/dmg.cpp \
  signature/blob.cpp \
  signature/code-directory.cpp \
  signature/constraints.cpp \
  signature/entitlements.cpp \
  signature/detached.cpp \
  signature/embedded.cpp \
  requirements/requirements.cpp \
  x509/x509.cpp \
  x509/pkcs12.cpp \
  cms/cms.cpp \
  identity/identity.cpp \
  identity/keychain.cpp \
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
  program/codesign.cpp \
  macho/macho.cpp \
  macho/file.cpp \
  macho/image.cpp \
  macho/edit.cpp

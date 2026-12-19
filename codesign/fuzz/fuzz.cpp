/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

// libFuzzer targets for the parsers of codesign. Each target is built into
// a program of its own (see Makefile), with -DFUZZ_TARGET_<NAME>. Errors in
// the input are fine; crashes, hangs and sanitizer reports are not.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "bundle/bundle.h"
#include "bundle/resources.h"
#include "common/base/plist/plist.h"
#include "display/display.h"
#include "dmg/dmg.h"
#include "identity/identity.h"
#include "policy/names.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "sign/dmg.h"
#include "sign/exec-segment.h"
#include "sign/macho.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/entitlements.h"
#include "verify/dmg.h"
#include "verify/macho.h"
#include "verify/signature.h"

namespace {

// Each target uses only some of the helpers.
#define FUZZ_UNUSED __attribute__((unused))

// What codesign does with an embedded signature: display, certificates and
// verification. Reading the signature itself is a target of common/fuzz.
FUZZ_UNUSED void readSignature(const util::Bytes &data) {
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!signature::parseEmbeddedSignature(data.data(), data.size(), embedded,
                                         error))
    return;

  display::Description description;
  display::describe(description, macho::Image(), embedded, 4);
  identity::getCertificates(embedded);

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::Components components;
  verify::Result result;
  const util::Bytes code(4096, 0x5a);
  verify::checkSignature(code.data(), code.size(), embedded, components,
                         options, result);
}

// What codesign does with a thin or universal Mach-O file: verification,
// display and signing. Reading and editing the file itself is a target of
// common/fuzz.
FUZZ_UNUSED void readAndSignMachO(const util::Bytes &data) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return;

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::verifyMachO(data, options);

  for (const macho::Slice &entry : container.slices) {
    util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (!macho::parseImage(slice, image, error))
      continue;

    if (signature::readEmbeddedSignature(slice, image, embedded, error)) {
      display::Description description;
      display::describe(description, image, embedded, 4);
    }
  }

  util::Bytes copy = data;
  sign::Options signOptions;
  signOptions.force = true;
  sign::signMachO(copy, "fuzz", signOptions, error);
  copy = data;
  sign::removeMachOSignature(copy, error);
}

FUZZ_UNUSED void readDiskImage(const util::Bytes &data) {
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!dmg::parseImage(data, image, error))
    return;

  verify::Options options;
  options.verifyCMS = identity::verifyCMS;
  verify::verifyDiskImage(data, options);

  if (dmg::readDiskImageSignature(data, image, embedded, error))
    display::describe(display::Description(), macho::Image(), embedded, 4);

  util::Bytes copy = data;
  sign::Options signOptions;
  signOptions.force = true;
  sign::signDiskImage(copy, "fuzz.dmg", signOptions, error);
}

void fuzz(const util::Bytes &data) {
  std::string error;
  const std::string text(data.begin(), data.end());

#if defined(FUZZ_TARGET_ENTITLEMENTS)
  // The output of the entitlements and the executable segment flags that a
  // text gives. The coding of the DER is a target of common/fuzz.
  plist::Value value;

  if (signature::decodeEntitlements(data, value, error)) {
    display::formatEntitlements(value);
    display::formatEntitlementsXML(value);
  }

  sign::getExecSegFlags(text);
#elif defined(FUZZ_TARGET_SUPERBLOB)
  readSignature(data);
#elif defined(FUZZ_TARGET_CODEDIRECTORY)
  // The flag names of codesign: the spelling of an option and the display.
  // Reading the CodeDirectory is a target of common/fuzz.
  signature::CodeDirectory directory;
  uint32_t flags;
  policy::parseFlags(text, flags, error);

  if (signature::parseCodeDirectory(data, directory, error))
    policy::getFlagNames(directory.flags);
#elif defined(FUZZ_TARGET_MACHOSIGNING)
  readAndSignMachO(data);
#elif defined(FUZZ_TARGET_DMG)
  readDiskImage(data);
#elif defined(FUZZ_TARGET_RESOURCES)
  // A bundle that does not exist: the stored rules and files are parsed
  // and compiled, and the walk finds nothing.
  bundle::Bundle bundle;
  bundle.root = "/nonexistent-osxcross-fuzz/a.app";
  bundle.contentDir = bundle.root;
  std::vector<std::string> problems;
  const bundle::NestedCodeInfo nested = [](const std::string &, util::Bytes &,
                                           std::string &, std::string &) {
    return false;
  };
  bundle::checkCodeResources(bundle, data, nested, problems, error);
#else
#error "define FUZZ_TARGET_<NAME>"
#endif
}

} // unnamed namespace

// The name is the one that libFuzzer calls.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  fuzz(util::Bytes(data, data + size));
  return 0;
}

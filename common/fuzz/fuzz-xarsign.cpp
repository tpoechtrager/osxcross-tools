/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// libFuzzer target for archive/xar-sign (see fuzz.cpp for the others). The
// first byte selects:
//
//   1  the rest is not an archive but its parts: the size of the table of
//      contents (2 bytes, big endian), the table as XML and the heap. The
//      target compresses the table and writes the header, so that changes of
//      the table reach the signer. The checksum of the table replaces the
//      first 20 bytes of the heap (which is filled up to 20 bytes).
//   2  with a time-stamp (not a token that verifies)
//   4  zlib level 1 instead of 9
//
// Without bit 1 the rest is a XAR archive. The signer is the Developer ID
// Installer identity of a test PKI that the Makefile makes with mkpki.sh in
// the directory "pki" beside the program.
//
// What is checked: a failure writes nothing. Else the new archive opens, its
// table holds the elements of the old one with the same bytes behind every
// heap reference, its signatures are valid for the root of the identity, and
// signing it again gives the same bytes.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar-sign.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"
#include "common/formats/compress/zlib.h"

namespace {

x509::Identity identity;
int64_t now;

void append(std::vector<uint8_t> &out, uint64_t value, int bytes) {
  for (int shift = (bytes - 1) * 8; shift >= 0; shift -= 8)
    out.push_back(static_cast<uint8_t>(value >> shift));
}

// The archive of the parts, see above; false if the input is too short.
bool build(const uint8_t *data, size_t size, std::vector<uint8_t> &out) {
  if (size < 2)
    return false;

  const size_t tocSize =
      std::min<size_t>(static_cast<size_t>(data[0]) << 8 | data[1], size - 2);
  const uint8_t *toc = data + 2;
  std::vector<uint8_t> compressed;
  std::string error;

  if (!compress::encodeZlib(1, toc, tocSize, compressed, error))
    return false;

  std::vector<uint8_t> heap(toc + tocSize, data + size);
  heap.resize(std::max<size_t>(heap.size(), 20));
  const util::Bytes digest = crypto::hash(crypto::SHA1, compressed);
  std::copy(digest.begin(), digest.end(), heap.begin());

  out = {'x', 'a', 'r', '!'};
  append(out, 28, 2);
  append(out, 1, 2);
  append(out, compressed.size(), 8);
  append(out, tocSize, 8);
  append(out, 1, 4);
  out.insert(out.end(), compressed.begin(), compressed.end());
  out.insert(out.end(), heap.begin(), heap.end());
  return true;
}

uint64_t number(const xml::Element &parent, const char *name) {
  const xml::Element *child = parent.findChild(name);

  if (child == nullptr)
    __builtin_trap();

  return strtoull(util::trimSpace(child->text).c_str(), nullptr, 10);
}

struct Archive {
  const uint8_t *data;
  uint64_t size;
  uint64_t heap;
};

// 'b' is 'a' as signXar() writes it: the same tree, but for the offsets of
// <data> and <ea>, with the same bytes where they point.
void compare(const xml::Element &a, const xml::Element &b, const Archive &from,
             const Archive &to) {
  if (a.name != b.name || a.attributes != b.attributes ||
      a.children.size() != b.children.size())
    __builtin_trap();

  if (a.children.empty() ? a.text != b.text
                         : !util::trimSpace(b.text).empty())
    __builtin_trap();

  const xml::Element *moved = nullptr;

  if ((a.name == "data" || a.name == "ea") &&
      a.findChild("offset") != nullptr) {
    moved = a.findChild("offset");
    const uint64_t length = number(a, "length");
    const uint64_t oldAt = from.heap + number(a, "offset");
    const uint64_t newAt = to.heap + number(b, "offset");

    if (oldAt > from.size || length > from.size - oldAt || newAt > to.size ||
        length > to.size - newAt ||
        !std::equal(from.data + oldAt, from.data + oldAt + length,
                    to.data + newAt))
      __builtin_trap();
  }

  for (size_t i = 0; i < a.children.size(); ++i) {
    if (&a.children[i] != moved)
      compare(a.children[i], b.children[i], from, to);
  }
}

// The children of <toc> that signXar() keeps.
std::vector<const xml::Element *> keptElements(const xml::Element &root) {
  std::vector<const xml::Element *> kept;
  const xml::Element *toc = root.findChild("toc");

  if (toc == nullptr)
    __builtin_trap();

  for (const xml::Element &child : toc->children) {
    if (child.name != "creation-time" && child.name != "checksum" &&
        child.name != "signature" && child.name != "x-signature")
      kept.push_back(&child);
  }

  return kept;
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerInitialize(int *, char ***argv) {
  const std::string path = util::getDirName((*argv)[0]) +
                           "/pki/developer-id-installer-identity.pem";
  util::Bytes data;
  x509::KeyFile contents;
  std::string error;

  if (!util::readFile(path, data) ||
      x509::readKeyFile(data, "", contents, error) != x509::PKCS12_OK ||
      x509::buildIdentities(contents).size() != 1) {
    fprintf(stderr, "cannot read the identity of %s\n", path.c_str());
    exit(1);
  }

  identity = x509::buildIdentities(contents).front();
  now = static_cast<int64_t>(time(nullptr));
  return 0;
}

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1)
    return 0;

  const uint8_t mode = data[0];
  std::vector<uint8_t> input(data + 1, data + size);

  if ((mode & 1) && !build(data + 1, size - 1, input))
    return 0;

  archive::XarSignSettings settings;
  settings.identity = &identity;
  settings.signingTime = now;
  settings.zlibLevel = (mode & 4) ? 1 : 9;

  if (mode & 2) {
    settings.timestamper = [](const util::Bytes &, util::Bytes &token,
                              std::string &) {
      token = {0x30, 0x00};
      return true;
    };
  }

  const archive::MemorySource source(input.data(), input.size());
  compress::MemorySink sink;
  std::string error;

  if (!archive::signXar(source, settings, sink, error)) {
    if (error.empty() || !sink.bytes.empty())
      __builtin_trap();

    return 0;
  }

  const archive::MemorySource written(sink.bytes.data(), sink.bytes.size());
  archive::XarReader before, after;
  before.setKeepTable(true);
  after.setKeepTable(true);

  if (!before.open(source, error) || !after.open(written, error))
    __builtin_trap();

  const std::vector<const xml::Element *> old = keptElements(before.getTable());
  const std::vector<const xml::Element *> kept = keptElements(after.getTable());

  if (old.size() != kept.size() ||
      before.files().size() != after.files().size())
    __builtin_trap();

  const Archive from = {input.data(), input.size(), before.heapOffset()};
  const Archive to = {sink.bytes.data(), sink.bytes.size(),
                      after.heapOffset()};

  for (size_t i = 0; i < old.size(); ++i)
    compare(*old[i], *kept[i], from, to);

  if (!(mode & 2)) {
    archive::XarSignatureDetail detail;

    if (archive::inspectXarSignature(
            after,
            archive::getInstallerTrust(now, {identity.chain.back().der}),
            detail, error) != archive::XAR_SIGNATURE_VALID ||
        !detail.rsaValid)
      __builtin_trap();
  }

  compress::MemorySink again;

  if (!archive::signXar(written, settings, again, error) ||
      again.bytes != sink.bytes)
    __builtin_trap();

  return 0;
}

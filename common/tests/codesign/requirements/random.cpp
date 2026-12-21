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

// Random changes to requirement blobs and sources: the readers and the
// compiler give errors, never crashes. The random numbers have fixed seeds,
// so a failure can be repeated.

#include "common/codesign/requirements/requirements.h"

#include <random>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/tests/harness/mutate.h"
#include "test-framework/test.h"

TEST("random requirement blobs and text") {
  std::mt19937 random(3);
  util::Bytes blob;
  std::string error, text;
  REQUIRE(requirements::compile(
      "designated => identifier \"a\" and (anchor apple generic or "
      "certificate leaf[subject.OU] = X) and ! info[k] ~ v host => "
      "certificate 1[field.1.2.3] exists and cdhash "
      "H\"0123456789abcdef0123456789abcdef01234567\"",
      blob, error));
  requirements::Context context;

  for (int i = 0; i < 2000; ++i) {
    const util::Bytes changed = harness::mutateBytes(blob, random);
    requirements::decompile(changed, text, error);
    std::vector<blob::Entry> set;
    bool satisfied = false;

    if (requirements::parseSet(changed, set, error)) {
      for (const auto &entry : set)
        requirements::evaluate(entry.payload, context, satisfied, error);
    }
  }

  const std::string source = "identifier \"a\" and (info[x] = \"*y\" or "
                             "certificate 2[policy.1.2] absent)";

  for (int i = 0; i < 2000; ++i) {
    const util::Bytes changed =
        harness::mutateBytes(util::toBytes(source), random);
    requirements::compile(util::toString(changed), blob, error);
  }
}

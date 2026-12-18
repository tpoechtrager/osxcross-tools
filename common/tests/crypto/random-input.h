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

#ifndef OSXCROSS_CODESIGN_TESTS_CRYPTO_RANDOM_INPUT_H
#define OSXCROSS_CODESIGN_TESTS_CRYPTO_RANDOM_INPUT_H

// Random input for the crypto tests. Two variables change it, for longer
// runs outside of tests/run.sh:
//
//   CODESIGN_TEST_CRYPTO_SEED=<n>     the seed (default 1)
//   CODESIGN_TEST_CRYPTO_ROUNDS=<n>   multiplies the number of keys and
//                                     messages (default 1)
//
// For example, 100 runs with different seeds:
//
//   for seed in $(seq 100); do
//     CODESIGN_TEST_CRYPTO_SEED=$seed tests/obj/unit-tests crypto/ || break
//   done
//
// A test may run for 300 seconds; with a large CODESIGN_TEST_CRYPTO_ROUNDS,
// raise UT_TIMEOUT_FACTOR, too.

#include <random>

#include "common/util/bytes.h"

namespace randominput {

unsigned long rounds();

// A generator from the seed and 'salt'. Each test passes its own salt, so
// that the tests do not all see the same values.
std::mt19937 makeRandom(unsigned salt);

util::Bytes randomBytes(std::mt19937 &random, size_t size);

} // namespace randominput

#endif // OSXCROSS_CODESIGN_TESTS_CRYPTO_RANDOM_INPUT_H

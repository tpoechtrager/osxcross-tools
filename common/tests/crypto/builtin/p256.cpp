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

// The P-256 arithmetic of the builtin backend, in particular the special
// cases of point addition that ECDSA verification can reach. The expected
// coordinates were computed with affine formulas in Python.

#include "common/crypto/builtin/prime-curve.h"

#include <string>

#include "common/base/util/bytes.h"
#include "test-framework/test.h"

using crypto::builtin::BigNum;
using crypto::builtin::PrimeCurve;

namespace {

BigNum big(const std::string &hex) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(hex, bytes));
  return BigNum::fromBytes(bytes.data(), bytes.size());
}

std::string hex(const BigNum &value) {
  util::Bytes bytes(32);
  REQUIRE(value.toBytes(bytes.data(), bytes.size()));
  return util::toHex(bytes);
}

const char *const Gx =
    "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296";
const char *const Gy =
    "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5";

} // unnamed namespace

TEST("multiples of the base point") {
  struct Multiple {
    const char *k;
    const char *x;
    const char *y;
  };

  const Multiple multiples[] = {
      {"01", Gx, Gy},
      {"02", "7cf27b188d034f7e8a52380304b51ac3c08969e277f21b35a60b48fc47669978",
       "07775510db8ed040293d9ac69f7430dbba7dade63ce982299e04b79d227873d1"},
      {"03", "5ecbe4d1a6330a44c8f7ef951d4bf165e6c6b721efada985fb41661bc6e7fd6c",
       "8734640c4998ff7e374b06ce1a64a2ecd82ab036384fb83d9a79b127a27d5032"},
      {"1234",
       "ed5784a75391dc43adcd42dbc4c938e80690c75b3f4309049d5076692f8dafe9",
       "7ed5e8b3d94dd41f677d0e25f6ea5b332495bbdb74923eabbe9e7d2c1d09a08a"},
      // n - 1, that is -G.
      {"ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632550", Gx,
       "b01cbd1c01e58065711814b583f061e9d431cca994cea1313449bf97c840ae0a"},
  };

  const PrimeCurve &curve = PrimeCurve::p256();

  for (const Multiple &multiple : multiples) {
    ut::Context context(multiple.k);
    BigNum x, y;
    REQUIRE(curve.multiplyBase(big(multiple.k), x, y));
    CHECK_EQ(hex(x), multiple.x);
    CHECK_EQ(hex(y), multiple.y);
    CHECK(curve.isOnCurve(x, y));
  }
}

TEST("n times G and k G + (n - k) G are the point at infinity") {
  const PrimeCurve &curve = PrimeCurve::p256();
  const BigNum &n = curve.getOrder();
  BigNum x, y;
  CHECK(!curve.multiplyBase(n, x, y));
  CHECK(!curve.multiplyBase(BigNum(), x, y));

  // P + (-P) in the addition formulas: H = 0 and R != 0.
  const BigNum k = big("1234567890");
  CHECK(!curve.multiplyAdd(k, BigNum::subtract(n, k), big(Gx), big(Gy), x,
                           y));
}

// With both scalars and both points equal, the first window adds a point
// to itself, which the addition formulas hand over to doubling.
TEST("k G + k G is 2k G") {
  const PrimeCurve &curve = PrimeCurve::p256();
  const BigNum k = big("fedcba9876543210fedcba9876543210");
  BigNum x, y, expectedX, expectedY;
  REQUIRE(curve.multiplyAdd(k, k, big(Gx), big(Gy), x, y));
  REQUIRE(curve.multiplyBase(BigNum::add(k, k), expectedX, expectedY));
  CHECK_EQ(hex(x), hex(expectedX));
  CHECK_EQ(hex(y), hex(expectedY));
}

TEST("points that are not on the curve") {
  const PrimeCurve &curve = PrimeCurve::p256();
  const BigNum p =
      big("ffffffff00000001000000000000000000000000ffffffffffffffffffffffff");
  CHECK(curve.isOnCurve(big(Gx), big(Gy)));
  CHECK(!curve.isOnCurve(big(Gx), BigNum::add(big(Gy), BigNum(1))));
  CHECK(!curve.isOnCurve(BigNum(), BigNum()));
  // The same point with x + p: equal modulo p, but out of range.
  CHECK(!curve.isOnCurve(BigNum::add(big(Gx), p), big(Gy)));
}

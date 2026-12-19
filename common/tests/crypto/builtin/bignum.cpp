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

// The integer arithmetic of the builtin backend. The expected values were
// computed with Python's integers.

#include "common/crypto/builtin/bignum.h"

#include <random>
#include <string>

#include "common/base/util/bytes.h"
#include "test-framework/test.h"

using crypto::builtin::BigNum;
using crypto::builtin::Limb;
using crypto::builtin::Montgomery;

namespace {

BigNum big(const std::string &hex) {
  util::Bytes bytes;
  REQUIRE(util::fromHex(hex.size() % 2 ? "0" + hex : hex, bytes));
  return BigNum::fromBytes(bytes.data(), bytes.size());
}

// Lower case hexadecimal digits without leading zeros; "0" for zero.
std::string hex(const BigNum &value) {
  util::Bytes bytes(value.byteLength());
  REQUIRE(value.toBytes(bytes.data(), bytes.size()));
  const std::string text = util::toHex(bytes);
  const size_t start = text.find_first_not_of('0');
  return start == std::string::npos ? "0" : text.substr(start);
}

BigNum randomNumber(std::mt19937 &random, size_t maxBytes) {
  util::Bytes bytes(random() % (maxBytes + 1));

  // Runs of 0x00 and 0xff bytes make the corrections of algorithm D more
  // likely than uniform values would.
  for (uint8_t &byte : bytes) {
    switch (random() % 4) {
    case 0:
      byte = 0x00;
      break;
    case 1:
      byte = 0xff;
      break;
    default:
      byte = static_cast<uint8_t>(random());
      break;
    }
  }

  return BigNum::fromBytes(bytes.data(), bytes.size());
}

const char *const P256Prime =
    "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff";

} // unnamed namespace

TEST("bytes in and out, with leading zeros") {
  const uint8_t bytes[] = {0, 0, 0x01, 0x02, 0x03, 0x04, 0x05};
  const BigNum value = BigNum::fromBytes(bytes, sizeof(bytes));
  CHECK_EQ(hex(value), "102030405");
  CHECK_EQ(value.bitLength(), 33u);
  CHECK_EQ(value.byteLength(), 5u);
  CHECK(value.testBit(0) && value.testBit(32) && !value.testBit(33));

  uint8_t out[8];
  REQUIRE(value.toBytes(out, sizeof(out)));
  CHECK_EQ(util::toHex(out, sizeof(out)), "0000000102030405");
  CHECK(!value.toBytes(out, 4));

  const BigNum zero = BigNum::fromBytes(bytes, 2);
  CHECK(zero.isZero());
  CHECK_EQ(zero.bitLength(), 0u);
  CHECK(zero.toBytes(out, 0));
  CHECK(BigNum::fromBytes(nullptr, 0).isZero());
}

TEST("addition, subtraction and multiplication carry across limbs") {
  const BigNum x = big(std::string(40, 'f'));
  const BigNum y = big(std::string(24, 'e'));
  CHECK_EQ(hex(BigNum::add(x, BigNum(1))), "1" + std::string(40, '0'));
  CHECK_EQ(hex(BigNum::subtract(BigNum::add(x, BigNum(1)), BigNum(1))),
           std::string(40, 'f'));
  CHECK_EQ(hex(BigNum::subtract(x, x)), "0");
  CHECK_EQ(hex(BigNum::multiply(x, y)),
           "eeeeeeeeeeeeeeeeeeeeeeedffffffffffffffff111111111111111111111112");
  CHECK(BigNum::multiply(x, BigNum()).isZero());
  CHECK_EQ(BigNum::compare(x, y), 1);
  CHECK_EQ(BigNum::compare(y, x), -1);
  CHECK_EQ(BigNum::compare(x, x), 0);
}

// With these values, the estimate of algorithm D (step D3) is one too
// large and step D6 adds the divisor back.
TEST("division that needs the add-back step") {
  BigNum quotient, remainder;
  BigNum::divide(big("8080ff800000ff00a58080ff8000a0ffff15ff008000ff4c"),
                 big("8080ff800000ff00ff0cff80000080"), &quotient,
                 remainder);
  CHECK_EQ(hex(quotient), "ffffffffffffffff4d");
  CHECK_EQ(hex(remainder), "4db4260000d34db16c15a7000158cc");
}

// Here the estimate of step D3 is two too large, which its second test
// corrects twice.
TEST("division that corrects the estimate twice") {
  BigNum quotient, remainder;
  BigNum::divide(big("800000b78000ffffffffff00ff80ffffff00b900ff800600"),
                 big("8000ff00ff00ff00ff2e0000"), &quotient, remainder);
  CHECK_EQ(hex(quotient), "fffe0370f728eac366b81d26");
  CHECK_EQ(hex(remainder), "10cff272ed8a04e2e8ac0600");
}

TEST("division by one limb and by a larger number") {
  BigNum quotient, remainder;
  BigNum::divide(big("123456789abcdef0123456789"), BigNum(7), &quotient,
                 remainder);
  CHECK_EQ(hex(quotient), "299c335ccf668fdb97530eca");
  CHECK_EQ(hex(remainder), "3");

  BigNum::divide(BigNum(5), big("100000000"), &quotient, remainder);
  CHECK(quotient.isZero());
  CHECK_EQ(hex(remainder), "5");
  CHECK_EQ(hex(BigNum::mod(big("100000000"), BigNum(0x10000))), "0");
}

TEST("quotient times divisor plus remainder gives the dividend") {
  std::mt19937 random(1);

  for (int i = 0; i < 20000; ++i) {
    const BigNum a = randomNumber(random, 80);
    BigNum b = randomNumber(random, 40);

    if (b.isZero())
      b = BigNum(1);

    BigNum quotient, remainder;
    BigNum::divide(a, b, &quotient, remainder);
    ut::Context context(hex(a) + " / " + hex(b));
    CHECK(remainder < b);
    CHECK(BigNum::add(BigNum::multiply(quotient, b), remainder) == a);
  }
}

TEST("shifting right") {
  const BigNum value = big("123456789abcdef0123456789");
  CHECK_EQ(hex(value.shiftRight(0)), "123456789abcdef0123456789");
  CHECK_EQ(hex(value.shiftRight(4)), "123456789abcdef012345678");
  CHECK_EQ(hex(value.shiftRight(36)), "123456789abcdef0");
  CHECK_EQ(hex(value.shiftRight(97)), "0");
}

TEST("modular powers and inverses") {
  const Montgomery p256(big(P256Prime));
  const BigNum exponent = BigNum::add(big("1" + std::string(50, '0')),
                                      BigNum(12345));
  CHECK_EQ(hex(p256.power(BigNum(3), exponent)),
           "ef5ba73ccb87fa5255e9b7b202e8cca28b9adc54ca05047b6dd9ac8e3957f168");
  CHECK_EQ(hex(p256.inversePrime(big("123456789"))),
           "450117c5ddb28d4000c56916ba7470fc67faaea52655f4c9639cb362c9c16dcf");
  CHECK_EQ(hex(p256.power(big("abc"), BigNum())), "1");
  CHECK(p256.inversePrime(BigNum()).isZero());

  // 2^521 - 1 is prime; the exponent 2^600 + 1 takes the largest window.
  const Montgomery m521(big("1" + std::string(130, 'f')));
  const BigNum largeExponent =
      BigNum::add(big("1" + std::string(150, '0')), BigNum(1));
  CHECK_EQ(hex(m521.power(BigNum(5), largeExponent)),
           "5b3c96303bbad098c0f06c562d3057a48e89e327f62580ec5a2b9335bc634b8"
           "1fd168d5d0ff41a25a273f43d3fdbe4b18e6de3fef323e05530769a75e32c03"
           "21ac");
}

TEST("powers agree with repeated multiplication") {
  std::mt19937 random(2);

  for (int i = 0; i < 300; ++i) {
    BigNum modulus = randomNumber(random, 64);

    if (!modulus.isOdd() || modulus.bitLength() < 2)
      continue;

    const Montgomery arithmetic(modulus);
    const BigNum base = randomNumber(random, 80);
    const Limb exponent = random() % 200;
    BigNum expected = BigNum::mod(BigNum(1), modulus);

    for (Limb e = 0; e < exponent; ++e)
      expected = BigNum::mod(BigNum::multiply(expected, base), modulus);

    ut::Context context(hex(base) + " ^ " + std::to_string(exponent) +
                        " mod " + hex(modulus));
    CHECK(arithmetic.power(base, BigNum(exponent)) == expected);
  }
}

TEST("Montgomery form, addition and subtraction modulo m") {
  const Montgomery arithmetic(big(P256Prime));
  const BigNum a =
      big("fffffffe00000001000000000000000000000000ffffffffffffffffffffff00");
  const BigNum b = big("1234");
  std::vector<Limb> ma(8), mb(8), r(8);
  arithmetic.toMontgomery(ma.data(), a);
  arithmetic.toMontgomery(mb.data(), b);
  CHECK(arithmetic.fromMontgomery(ma.data()) == a);

  arithmetic.add(r.data(), ma.data(), mb.data());
  CHECK_EQ(hex(arithmetic.fromMontgomery(r.data())),
           hex(BigNum::mod(BigNum::add(a, b), big(P256Prime))));

  arithmetic.subtract(r.data(), mb.data(), ma.data());
  CHECK_EQ(hex(arithmetic.fromMontgomery(r.data())),
           hex(BigNum::subtract(BigNum::add(b, big(P256Prime)), a)));

  arithmetic.multiply(r.data(), ma.data(), mb.data());
  CHECK(arithmetic.fromMontgomery(r.data()) == arithmetic.multiply(a, b));
}

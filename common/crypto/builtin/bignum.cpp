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

#include "common/crypto/builtin/bignum.h"

#include <algorithm>
#include <cassert>
#include <cstring>

namespace crypto {
namespace builtin {

namespace {

// Moduli up to 16384 bits; enough for RSA verification up to 8192 bits.
const size_t MaxLimbs = 512;

// The number of leading zero bits of a nonzero limb.
unsigned countLeadingZeros(Limb x) {
  unsigned n = 0;

  for (Limb mask = Limb(1) << (LimbBits - 1); !(x & mask); mask >>= 1)
    ++n;

  return n;
}

// a and b have 'size' limbs. Returns -1, 0 or 1.
int compareLimbs(const Limb *a, const Limb *b, size_t size) {
  for (size_t i = size; i-- > 0;) {
    if (a[i] != b[i])
      return a[i] < b[i] ? -1 : 1;
  }

  return 0;
}

// r = a - b over 'size' limbs; returns the borrow.
Limb subtractLimbs(Limb *r, const Limb *a, const Limb *b, size_t size) {
  Limb borrow = 0;

  for (size_t i = 0; i < size; ++i) {
    DoubleLimb d = DoubleLimb(a[i]) - b[i] - borrow;
    r[i] = Limb(d);
    borrow = Limb(d >> LimbBits) & 1;
  }

  return borrow;
}

// r = a + b over 'size' limbs; returns the carry.
Limb addLimbs(Limb *r, const Limb *a, const Limb *b, size_t size) {
  Limb carry = 0;

  for (size_t i = 0; i < size; ++i) {
    DoubleLimb s = DoubleLimb(a[i]) + b[i] + carry;
    r[i] = Limb(s);
    carry = Limb(s >> LimbBits);
  }

  return carry;
}

} // unnamed namespace

//
// BigNum
//

BigNum::BigNum(Limb value) {
  if (value)
    limbs.push_back(value);
}

BigNum BigNum::fromBytes(const uint8_t *data, size_t size) {
  BigNum result;
  result.limbs.assign((size + 3) / 4, 0);

  for (size_t i = 0; i < size; ++i) {
    size_t position = size - 1 - i;
    result.limbs[position / 4] |= Limb(data[i]) << (8 * (position % 4));
  }

  result.normalize();
  return result;
}

bool BigNum::toBytes(uint8_t *data, size_t size) const {
  if (byteLength() > size)
    return false;

  for (size_t i = 0; i < size; ++i) {
    size_t position = size - 1 - i;
    size_t limb = position / 4;
    data[i] = limb < limbs.size()
                  ? uint8_t(limbs[limb] >> (8 * (position % 4)))
                  : 0;
  }

  return true;
}

size_t BigNum::bitLength() const {
  if (limbs.empty())
    return 0;

  return limbs.size() * LimbBits - countLeadingZeros(limbs.back());
}

bool BigNum::testBit(size_t bit) const {
  size_t limb = bit / LimbBits;
  return limb < limbs.size() && ((limbs[limb] >> (bit % LimbBits)) & 1);
}

BigNum BigNum::fromLimbs(const Limb *data, size_t size) {
  BigNum result;
  result.limbs.assign(data, data + size);
  result.normalize();
  return result;
}

int BigNum::compare(const BigNum &a, const BigNum &b) {
  if (a.limbs.size() != b.limbs.size())
    return a.limbs.size() < b.limbs.size() ? -1 : 1;

  return compareLimbs(a.limbs.data(), b.limbs.data(), a.limbs.size());
}

BigNum BigNum::add(const BigNum &a, const BigNum &b) {
  const BigNum &longer = a.limbs.size() >= b.limbs.size() ? a : b;
  const BigNum &shorter = a.limbs.size() >= b.limbs.size() ? b : a;

  BigNum result;
  result.limbs.resize(longer.limbs.size() + 1);
  Limb carry = addLimbs(result.limbs.data(), longer.limbs.data(),
                        shorter.limbs.data(), shorter.limbs.size());

  for (size_t i = shorter.limbs.size(); i < longer.limbs.size(); ++i) {
    DoubleLimb s = DoubleLimb(longer.limbs[i]) + carry;
    result.limbs[i] = Limb(s);
    carry = Limb(s >> LimbBits);
  }

  result.limbs.back() = carry;
  result.normalize();
  return result;
}

BigNum BigNum::subtract(const BigNum &a, const BigNum &b) {
  assert(compare(a, b) >= 0);

  BigNum result;
  result.limbs.resize(a.limbs.size());
  Limb borrow = subtractLimbs(result.limbs.data(), a.limbs.data(),
                              b.limbs.data(), b.limbs.size());

  for (size_t i = b.limbs.size(); i < a.limbs.size(); ++i) {
    DoubleLimb d = DoubleLimb(a.limbs[i]) - borrow;
    result.limbs[i] = Limb(d);
    borrow = Limb(d >> LimbBits) & 1;
  }

  result.normalize();
  return result;
}

BigNum BigNum::multiply(const BigNum &a, const BigNum &b) {
  BigNum result;

  if (a.isZero() || b.isZero())
    return result;

  result.limbs.assign(a.limbs.size() + b.limbs.size(), 0);

  // Knuth's algorithm M (4.3.1).
  for (size_t i = 0; i < a.limbs.size(); ++i) {
    DoubleLimb carry = 0;

    for (size_t j = 0; j < b.limbs.size(); ++j) {
      DoubleLimb t = DoubleLimb(a.limbs[i]) * b.limbs[j] +
                     result.limbs[i + j] + carry;
      result.limbs[i + j] = Limb(t);
      carry = t >> LimbBits;
    }

    result.limbs[i + b.limbs.size()] = Limb(carry);
  }

  result.normalize();
  return result;
}

void BigNum::divide(const BigNum &dividend, const BigNum &divisor,
                    BigNum *quotient, BigNum &remainder) {
  assert(!divisor.isZero());

  if (compare(dividend, divisor) < 0) {
    if (quotient)
      *quotient = BigNum();

    remainder = dividend;
    return;
  }

  const size_t n = divisor.limbs.size();
  const size_t m = dividend.limbs.size() - n;

  if (n == 1) {
    // Short division (Knuth 4.3.1, exercise 16).
    const Limb v = divisor.limbs[0];
    std::vector<Limb> q(dividend.limbs.size());
    DoubleLimb r = 0;

    for (size_t i = dividend.limbs.size(); i-- > 0;) {
      DoubleLimb t = (r << LimbBits) | dividend.limbs[i];
      q[i] = Limb(t / v);
      r = t % v;
    }

    if (quotient)
      *quotient = fromLimbs(q.data(), q.size());

    remainder = BigNum(Limb(r));
    return;
  }

  // D1: normalize so that the top bit of the divisor is set; u gets one
  // more limb than the dividend.
  const unsigned shift = countLeadingZeros(divisor.limbs.back());
  std::vector<Limb> v(n), u(m + n + 1);

  for (size_t i = n; i-- > 0;) {
    v[i] = divisor.limbs[i] << shift;

    if (shift && i > 0)
      v[i] |= divisor.limbs[i - 1] >> (LimbBits - shift);
  }

  u[m + n] = shift ? dividend.limbs[m + n - 1] >> (LimbBits - shift) : 0;

  for (size_t i = m + n; i-- > 0;) {
    u[i] = dividend.limbs[i] << shift;

    if (shift && i > 0)
      u[i] |= dividend.limbs[i - 1] >> (LimbBits - shift);
  }

  std::vector<Limb> q(m + 1);
  const DoubleLimb base = DoubleLimb(1) << LimbBits;

  for (size_t j = m + 1; j-- > 0;) {
    // D3: estimate the quotient digit from the top two limbs of the
    // current remainder and the top limb of the divisor, then correct the
    // estimate with the second limb of the divisor. The estimate is then
    // at most one too large.
    DoubleLimb numerator = (DoubleLimb(u[j + n]) << LimbBits) | u[j + n - 1];
    DoubleLimb qHat = numerator / v[n - 1];
    DoubleLimb rHat = numerator % v[n - 1];

    while (qHat >= base ||
           qHat * v[n - 2] > ((rHat << LimbBits) | u[j + n - 2])) {
      --qHat;
      rHat += v[n - 1];

      if (rHat >= base)
        break;
    }

    // D4: u[j .. j + n] -= qHat * v.
    DoubleLimb carry = 0;
    Limb borrow = 0;

    for (size_t i = 0; i < n; ++i) {
      DoubleLimb product = qHat * v[i] + carry;
      carry = product >> LimbBits;
      DoubleLimb d = DoubleLimb(u[i + j]) - Limb(product) - borrow;
      u[i + j] = Limb(d);
      borrow = Limb(d >> LimbBits) & 1;
    }

    DoubleLimb d = DoubleLimb(u[j + n]) - carry - borrow;
    u[j + n] = Limb(d);

    // D5, D6: if the result went negative, the estimate was one too
    // large; add the divisor back.
    if (d >> LimbBits) {
      --qHat;
      Limb addCarry = addLimbs(&u[j], &u[j], v.data(), n);
      u[j + n] += addCarry;
    }

    q[j] = Limb(qHat);
  }

  // D8: the remainder is u[0 .. n - 1], shifted back.
  std::vector<Limb> r(n);

  for (size_t i = 0; i < n; ++i) {
    r[i] = u[i] >> shift;

    if (shift)
      r[i] |= u[i + 1] << (LimbBits - shift);
  }

  if (quotient)
    *quotient = fromLimbs(q.data(), q.size());

  remainder = fromLimbs(r.data(), r.size());
}

BigNum BigNum::mod(const BigNum &a, const BigNum &modulus) {
  BigNum remainder;
  divide(a, modulus, nullptr, remainder);
  return remainder;
}

BigNum BigNum::shiftRight(size_t bits) const {
  size_t limbShift = bits / LimbBits;
  unsigned bitShift = bits % LimbBits;

  if (limbShift >= limbs.size())
    return BigNum();

  BigNum result;
  result.limbs.resize(limbs.size() - limbShift);

  for (size_t i = 0; i < result.limbs.size(); ++i) {
    result.limbs[i] = limbs[i + limbShift] >> bitShift;

    if (bitShift && i + limbShift + 1 < limbs.size())
      result.limbs[i] |= limbs[i + limbShift + 1] << (LimbBits - bitShift);
  }

  result.normalize();
  return result;
}

void BigNum::normalize() {
  while (!limbs.empty() && !limbs.back())
    limbs.pop_back();
}

//
// Montgomery
//

Montgomery::Montgomery(const BigNum &m)
    : modulus(m), limbCount(m.getLimbs().size()) {
  assert(modulus.isOdd() && modulus.bitLength() > 1);
  assert(limbCount <= MaxLimbs);

  // Newton's iteration for the inverse modulo 2^32: if x * m0 = 1 mod 2^k,
  // then x * (2 - m0 * x) * m0 = 1 mod 2^2k. Every odd m0 is its own
  // inverse modulo 2^3.
  const Limb m0 = modulus.getLimbs()[0];
  Limb x = m0;

  for (int i = 0; i < 4; ++i)
    x *= 2 - m0 * x;

  mInverse = Limb(0) - x;

  std::vector<Limb> power(2 * limbCount + 1, 0);
  power.back() = 1;
  BigNum r2 = BigNum::mod(BigNum::fromLimbs(power.data(), power.size()),
                          modulus);
  rSquared.assign(limbCount, 0);
  std::copy(r2.getLimbs().begin(), r2.getLimbs().end(), rSquared.begin());

  power.assign(limbCount + 1, 0);
  power.back() = 1;
  BigNum r1 = BigNum::mod(BigNum::fromLimbs(power.data(), power.size()),
                          modulus);
  one.assign(limbCount, 0);
  std::copy(r1.getLimbs().begin(), r1.getLimbs().end(), one.begin());
}

void Montgomery::multiply(Limb *r, const Limb *a, const Limb *b) const {
  // HAC algorithm 14.36, one limb of 'a' at a time. t stays below 2m.
  const size_t n = limbCount;
  const Limb *m = modulus.getLimbs().data();
  Limb t[MaxLimbs + 2];
  std::memset(t, 0, (n + 2) * sizeof(Limb));

  for (size_t i = 0; i < n; ++i) {
    DoubleLimb carry = 0;

    for (size_t j = 0; j < n; ++j) {
      DoubleLimb s = DoubleLimb(a[i]) * b[j] + t[j] + carry;
      t[j] = Limb(s);
      carry = s >> LimbBits;
    }

    DoubleLimb s = DoubleLimb(t[n]) + carry;
    t[n] = Limb(s);
    t[n + 1] = Limb(s >> LimbBits);

    // Add u * m so that the lowest limb becomes zero, and drop that limb.
    const Limb u = t[0] * mInverse;
    s = DoubleLimb(u) * m[0] + t[0];
    carry = s >> LimbBits;

    for (size_t j = 1; j < n; ++j) {
      s = DoubleLimb(u) * m[j] + t[j] + carry;
      t[j - 1] = Limb(s);
      carry = s >> LimbBits;
    }

    s = DoubleLimb(t[n]) + carry;
    t[n - 1] = Limb(s);
    t[n] = t[n + 1] + Limb(s >> LimbBits);
  }

  if (t[n] || compareLimbs(t, m, n) >= 0)
    subtractLimbs(t, t, m, n);

  std::memcpy(r, t, n * sizeof(Limb));
}

void Montgomery::toMontgomery(Limb *r, const BigNum &a) const {
  BigNum reduced = BigNum::mod(a, modulus);
  std::vector<Limb> x(limbCount, 0);
  std::copy(reduced.getLimbs().begin(), reduced.getLimbs().end(), x.begin());
  multiply(r, x.data(), rSquared.data());
}

BigNum Montgomery::fromMontgomery(const Limb *a) const {
  std::vector<Limb> unit(limbCount, 0), r(limbCount);
  unit[0] = 1;
  multiply(r.data(), a, unit.data());
  return BigNum::fromLimbs(r.data(), r.size());
}

void Montgomery::add(Limb *r, const Limb *a, const Limb *b) const {
  const Limb *m = modulus.getLimbs().data();
  Limb carry = addLimbs(r, a, b, limbCount);

  if (carry || compareLimbs(r, m, limbCount) >= 0)
    subtractLimbs(r, r, m, limbCount);
}

void Montgomery::subtract(Limb *r, const Limb *a, const Limb *b) const {
  if (subtractLimbs(r, a, b, limbCount))
    addLimbs(r, r, modulus.getLimbs().data(), limbCount);
}

BigNum Montgomery::power(const BigNum &base, const BigNum &exponent) const {
  const size_t n = limbCount;
  const size_t bits = exponent.bitLength();

  if (!bits)
    return fromMontgomery(one.data());

  const unsigned window = bits > 512 ? 5 : bits > 64 ? 4 : 1;
  const size_t tableSize = size_t(1) << window;

  // table[i] = base^i in Montgomery form.
  std::vector<Limb> table(tableSize * n);
  std::copy(one.begin(), one.end(), table.begin());
  toMontgomery(&table[n], base);

  for (size_t i = 2; i < tableSize; ++i)
    multiply(&table[i * n], &table[(i - 1) * n], &table[n]);

  const size_t windows = (bits + window - 1) / window;
  std::vector<Limb> acc(n);

  for (size_t w = windows; w-- > 0;) {
    size_t digit = 0;

    for (unsigned b = window; b-- > 0;)
      digit = (digit << 1) | exponent.testBit(w * window + b);

    if (w == windows - 1) {
      std::copy(&table[digit * n], &table[digit * n] + n, acc.begin());
      continue;
    }

    for (unsigned b = 0; b < window; ++b)
      multiply(acc.data(), acc.data(), acc.data());

    if (digit)
      multiply(acc.data(), acc.data(), &table[digit * n]);
  }

  return fromMontgomery(acc.data());
}

BigNum Montgomery::multiply(const BigNum &a, const BigNum &b) const {
  return BigNum::mod(BigNum::multiply(a, b), modulus);
}

BigNum Montgomery::inversePrime(const BigNum &a) const {
  return power(a, BigNum::subtract(modulus, BigNum(2)));
}

} // namespace builtin
} // namespace crypto

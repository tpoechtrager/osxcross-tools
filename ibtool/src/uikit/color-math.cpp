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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Ported from paron, crates/paron/src/ib/colour.rs:
// Copyright (c) 2026 Matin Zadeh Dolatabad, MIT license, see
// ../../COPYING.third-party.

#include "uikit/color-math.h"

#include <cmath>
#include <cstdint>
#include <cstring>

// A product and a sum must not be fused into one operation, which rounds only
// once. Each is a statement of its own for Clang; GCC fuses across statements.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("fp-contract=off")
#endif

namespace uikit {

namespace {

// The logarithm of a positive number, by a polynomial in its distance from the
// nearest power of two.
float log2Of(float value) {
  static const float Below[7] = {1.44269504f,   -0.7213432f, 0.48112187f,
                                 -0.35632285f,  0.32821524f, -0.06115606f,
                                 0.5719912f};
  static const float Above[7] = {1.44269504f,  -0.72134435f, 0.48076934f,
                                 -0.35868642f, 0.27361158f,  -0.17991029f,
                                 0.068463914f};
  uint32_t bits;
  std::memcpy(&bits, &value, sizeof(bits));
  float exponent = static_cast<float>(static_cast<int>(bits >> 23) - 127);
  const uint32_t mantissaBits = (bits & 0x007fffffu) | 0x3f800000u;
  float mantissa;
  std::memcpy(&mantissa, &mantissaBits, sizeof(mantissa));
  if (mantissa > 1.41421356f) {
    mantissa *= 0.5f;
    exponent += 1.0f;
  }
  const float x = mantissa - 1.0f;
  const float *c = x < 0.0f ? Below : Above;
  const float square = x * x;
  const float even =
      std::fma(std::fma(std::fma(c[6], square, c[4]), square, c[2]), square,
               c[0]);
  const float odd = std::fma(std::fma(c[5], square, c[3]), square, c[1]);
  const float rest = std::fma(odd, x, even);
  const float product = rest * x;
  return exponent + product;
}

// Two to the given power, by a polynomial in the part after the point.
float exp2Of(float value) {
  static const float Terms[6] = {0.69314718f,  0.24022722f, 0.055495847f,
                                 0.009652687f, 0.001268653f, 0.0002084048f};
  const float whole = std::floor(value);
  const float x = value - whole;
  float sum = 0.0f;
  for (int i = 5; i >= 0; --i)
    sum = std::fma(sum, x, Terms[i]);
  const float product = sum * x;
  const float fraction = 1.0f + product;
  return fraction * std::ldexp(1.0f, static_cast<int>(whole));
}

float power(float base, float exponent) {
  if (base == 0.0f)
    return 0.0f;
  const float logarithm = log2Of(base);
  return exp2Of(exponent * logarithm);
}

// The light a component of sRGB or Display P3 stands for.
float decode(float component) {
  const float size = std::fabs(component);
  float light;
  if (size < 0.04045f)
    light = size * static_cast<float>(1.0 / 12.92);
  else
    light = power(std::fma(size, static_cast<float>(1.0 / 1.055),
                           static_cast<float>(0.055 / 1.055)),
                  2.4f);
  return std::copysign(light, component);
}

float encode(float light) {
  // 1.055 to the power 2.4, which puts the factor of the curve under its root.
  const float scale = 1.137119f;
  const float size = std::fabs(light);
  float component;
  if (size < 0.003130805f) {
    component = size * 12.92f;
  } else {
    const float raised =
        power(size * scale, static_cast<float>(1.0 / 2.4));
    component = raised - 0.055f;
  }
  return std::copysign(component, light);
}

// The light a calibrated component stands for: a gamma of 1.8 that is a
// straight line near black.
float decodeCalibrated(float component) {
  const float curve = power(component, 1.8f);
  const float line = component * 0.0625f;
  return curve < line ? line : curve;
}

// The order of the operations matters: another one rounds differently.
void multiply(const float (&matrix)[3][3], const float (&in)[3],
              float (&out)[3]) {
  for (int i = 0; i < 3; ++i) {
    const float middle = matrix[i][1] * in[1];
    out[i] = std::fma(in[2], matrix[i][2],
                      std::fma(in[0], matrix[i][0], middle));
  }
}

// To sRGB by way of Display P3, which cannot have a component outside 0 to 1.
void convertByP3(const float (&toP3)[3][3], const float (&light)[3],
                 float (&srgb)[3]) {
  float p3[3];
  multiply(toP3, light, p3);
  for (int i = 0; i < 3; ++i) {
    const float component = encode(p3[i]);
    p3[i] = component < 0 ? 0 : component > 1 ? 1 : component;
  }
  convertP3(p3, srgb);
}

} // unnamed namespace

float convertCalibratedWhite(float white) {
  return encode(decodeCalibrated(white));
}

void convertCalibratedRgb(const float (&rgb)[3], float (&srgb)[3]) {
  static const float ToP3[3][3] = {
      {0.8466301f, 0.14649412f, 0.0068756933f},
      {0.05281499f, 0.91565156f, 0.031533465f},
      {0.01730477f, 0.06685252f, 0.9158427f}};
  float light[3];
  for (int i = 0; i < 3; ++i)
    light[i] = decodeCalibrated(rgb[i]);
  convertByP3(ToP3, light, srgb);
}

void convertDeviceRgb(const float (&rgb)[3], float (&srgb)[3]) {
  static const float ToP3[3][3] = {
      {0.8224261f, 0.177557f, 1.6891721e-5f},
      {0.03321983f, 0.96679825f, -1.8069626e-5f},
      {0.017074177f, 0.07237478f, 0.9105511f}};
  const float light[3] = {decode(rgb[0]), decode(rgb[1]), decode(rgb[2])};
  convertByP3(ToP3, light, srgb);
}

void convertP3(const float (&p3)[3], float (&srgb)[3]) {
  static const float Matrix[3][3] = {
      {1.2250028f, -0.22497553f, -2.7233185e-5f},
      {-0.042092215f, 1.0420707f, 2.146464e-5f},
      {-0.019624917f, -0.07860995f, 1.0982349f}};
  const float light[3] = {decode(p3[0]), decode(p3[1]), decode(p3[2])};
  float mixed[3];
  multiply(Matrix, light, mixed);
  for (int i = 0; i < 3; ++i)
    srgb[i] = encode(mixed[i]);
}

} // namespace uikit

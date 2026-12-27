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

#include "common/formats/image/color-profile.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "common/base/util/bytes.h"

namespace image {
namespace {

// The columns are the XYZ values of red, green and blue, adapted to D50, as in
// the sRGB and Display P3 profiles.
const double SrgbMatrix[3][3] = {{0.4360747, 0.3850649, 0.1430804},
                                 {0.2225045, 0.7168786, 0.0606169},
                                 {0.0139322, 0.0971045, 0.7141733}};
const double DisplayP3Matrix[3][3] = {{0.51512, 0.29198, 0.15710},
                                      {0.24120, 0.69225, 0.06657},
                                      {-0.00105, 0.04189, 0.78407}};

// Chromaticities as in cHRM: white, red, green, blue.
const uint32_t SrgbChroma[8] = {31270, 32900, 64000, 33000,
                                30000, 60000, 15000, 6000};

const double Gray22 = 2.2;
const double D50[3] = {0.96422, 1.0, 0.82521};

// How far recognized profiles may be from the reference values.
const double MatrixTolerance = 0.003;
const double CurveTolerance = 0.002; // in linear light
const uint32_t ChromaTolerance = 100;
const uint32_t GammaTolerance = 50;

double srgbToLinear(double value) {
  return value <= 0.04045 ? value / 12.92
                          : std::pow((value + 0.055) / 1.055, 2.4);
}

double linearToSrgb(double value) {
  return value <= 0.0031308 ? value * 12.92
                            : 1.055 * std::pow(value, 1 / 2.4) - 0.055;
}

double clamp(double value) {
  // Also turns NaN into 0.
  return value >= 1 ? 1 : value > 0 ? value : 0;
}

// Compares at many positions and where 'curve' can leave the reference between
// them: at the entries of a table and between these, and on both sides of the
// limits of the branches of a parametric curve.
bool isSameCurve(const ToneCurve &curve, const ToneCurve &reference) {
  const auto isSame = [&](double value) {
    return std::fabs(curve.toLinear(value) - reference.toLinear(value)) <=
           CurveTolerance;
  };

  for (unsigned i = 0; i <= 1024; ++i)
    if (!isSame(i / 1024.0))
      return false;

  if (curve.type == ToneCurve::TABLE) {
    const size_t steps = (curve.table.size() - 1) * 2;

    for (size_t i = 0; i <= steps; ++i)
      if (!isSame(double(i) / steps))
        return false;
  }

  if (curve.type == ToneCurve::PARAMETRIC && curve.function) {
    const double limit = curve.function < 3
                             ? -curve.parameters[2] / curve.parameters[1]
                             : curve.parameters[4];

    if (!isSame(limit - 1e-9) || !isSame(limit) || !isSame(limit + 1e-9))
      return false;
  }

  return true;
}

bool isSameMatrix(const double (&matrix)[3][3],
                  const double (&reference)[3][3]) {
  for (unsigned row = 0; row < 3; ++row)
    for (unsigned column = 0; column < 3; ++column)
      if (std::fabs(matrix[row][column] - reference[row][column]) >
          MatrixTolerance)
        return false;

  return true;
}

ColorKind classify(const ColorProfile &profile) {
  if (profile.gray) {
    ToneCurve gray;
    gray.type = ToneCurve::GAMMA;
    gray.gamma = Gray22;
    return isSameCurve(profile.curves[0], gray) ? COLOR_GRAY_22 : COLOR_OTHER;
  }

  const ToneCurve srgb;

  for (const ToneCurve &curve : profile.curves)
    if (!isSameCurve(curve, srgb))
      return COLOR_OTHER;

  if (isSameMatrix(profile.toXyz, SrgbMatrix))
    return COLOR_SRGB;
  if (isSameMatrix(profile.toXyz, DisplayP3Matrix))
    return COLOR_DISPLAY_P3;
  return COLOR_OTHER;
}

void multiply(const double (&a)[3][3], const double (&b)[3][3],
              double (&out)[3][3]) {
  for (unsigned row = 0; row < 3; ++row)
    for (unsigned column = 0; column < 3; ++column)
      out[row][column] = a[row][0] * b[0][column] +
                         a[row][1] * b[1][column] + a[row][2] * b[2][column];
}

bool invert(const double (&in)[3][3], double (&out)[3][3]) {
  double cofactors[3][3];

  for (unsigned row = 0; row < 3; ++row)
    for (unsigned column = 0; column < 3; ++column) {
      const unsigned r1 = (row + 1) % 3, r2 = (row + 2) % 3;
      const unsigned c1 = (column + 1) % 3, c2 = (column + 2) % 3;
      cofactors[row][column] =
          in[r1][c1] * in[r2][c2] - in[r1][c2] * in[r2][c1];
    }

  const double determinant = in[0][0] * cofactors[0][0] +
                             in[0][1] * cofactors[0][1] +
                             in[0][2] * cofactors[0][2];

  if (!(std::fabs(determinant) > 1e-6))
    return false;

  for (unsigned row = 0; row < 3; ++row)
    for (unsigned column = 0; column < 3; ++column)
      out[row][column] = cofactors[column][row] / determinant;

  return true;
}

// The matrix of the primaries in 'chroma', adapted to D50 with the Bradford
// transform.
bool getChromaMatrix(const uint32_t (&chroma)[8], double (&matrix)[3][3]) {
  double xyz[4][3];

  for (unsigned i = 0; i < 4; ++i) {
    const double x = chroma[i * 2] / 1e5, y = chroma[i * 2 + 1] / 1e5;

    if (!(y > 0.001 && x >= 0 && x <= 1 && y <= 1 && x + y <= 1.001))
      return false;

    xyz[i][0] = x / y;
    xyz[i][1] = 1;
    xyz[i][2] = (1 - x - y) / y;
  }

  // The columns of red, green and blue, scaled so that they add up to white.
  double primaries[3][3], inverse[3][3];

  for (unsigned row = 0; row < 3; ++row)
    for (unsigned column = 0; column < 3; ++column)
      primaries[row][column] = xyz[column + 1][row];

  if (!invert(primaries, inverse))
    return false;

  double scaled[3][3];

  for (unsigned column = 0; column < 3; ++column) {
    const double factor = inverse[column][0] * xyz[0][0] +
                          inverse[column][1] * xyz[0][1] +
                          inverse[column][2] * xyz[0][2];

    for (unsigned row = 0; row < 3; ++row)
      scaled[row][column] = primaries[row][column] * factor;
  }

  const double bradford[3][3] = {{0.8951, 0.2664, -0.1614},
                                 {-0.7502, 1.7135, 0.0367},
                                 {0.0389, -0.0685, 1.0296}};
  double bradfordInverse[3][3], gain[3][3] = {}, half[3][3], adapt[3][3];

  if (!invert(bradford, bradfordInverse))
    return false;

  for (unsigned i = 0; i < 3; ++i) {
    const double source = bradford[i][0] * xyz[0][0] +
                          bradford[i][1] * xyz[0][1] +
                          bradford[i][2] * xyz[0][2];
    const double destination = bradford[i][0] * D50[0] +
                               bradford[i][1] * D50[1] +
                               bradford[i][2] * D50[2];

    if (!(std::fabs(source) > 1e-6))
      return false;

    gain[i][i] = destination / source;
  }

  multiply(gain, bradford, half);
  multiply(bradfordInverse, half, adapt);
  multiply(adapt, scaled, matrix);
  return true;
}

double readFixed(const uint8_t *p) {
  return static_cast<int32_t>(util::readBE32(p)) / 65536.0;
}

struct Tag {
  const uint8_t *data = nullptr;
  size_t size = 0;
};

// Whether two tags of the directory overlap without being the same data.
bool overlapsPartly(std::vector<std::pair<size_t, size_t>> &ranges) {
  std::sort(ranges.begin(), ranges.end());
  size_t start = 0, end = 0;

  for (const std::pair<size_t, size_t> &range : ranges) {
    if (range.first == start && range.first + range.second == end)
      continue;
    if (range.first < end)
      return true;

    start = range.first;
    end = range.first + range.second;
  }

  return false;
}

bool readCurve(const Tag &tag, ToneCurve &curve, std::string &error) {
  if (tag.size < 12) {
    error = "tone curve is cut off";
    return false;
  }

  if (std::memcmp(tag.data, "curv", 4) == 0) {
    const size_t count = util::readBE32(tag.data + 8);

    if (count > 65536 || count > (tag.size - 12) / 2) {
      error = "invalid tone curve of " + std::to_string(count) + " entries";
      return false;
    }

    if (count <= 1) {
      curve.type = ToneCurve::GAMMA;
      curve.gamma = count ? util::readBE16(tag.data + 12) / 256.0 : 1;

      if (!(curve.gamma > 0)) {
        error = "tone curve with a gamma of 0";
        return false;
      }

      return true;
    }

    curve.type = ToneCurve::TABLE;
    curve.table.resize(count);

    for (size_t i = 0; i < count; ++i)
      curve.table[i] = util::readBE16(tag.data + 12 + i * 2) / 65535.0;

    return true;
  }

  if (std::memcmp(tag.data, "para", 4) == 0) {
    static const size_t Counts[5] = {1, 3, 4, 5, 7};
    const unsigned function = util::readBE16(tag.data + 8);

    if (function > 4 || Counts[function] > (tag.size - 12) / 4) {
      error = "unsupported parametric tone curve " + std::to_string(function);
      return false;
    }

    curve.type = ToneCurve::PARAMETRIC;
    curve.function = function;

    for (size_t i = 0; i < Counts[function]; ++i)
      curve.parameters[i] = readFixed(tag.data + 12 + i * 4);

    // g and a; a of 0 would divide by 0 for the functions 1 and 2.
    if (!(curve.parameters[0] > 0) ||
        (function && !(curve.parameters[1] > 0))) {
      error = "invalid parametric tone curve";
      return false;
    }

    return true;
  }

  error = "unsupported tone curve type '" +
          std::string(tag.data, tag.data + 4) + "'";
  return false;
}

} // unnamed namespace

double ToneCurve::toLinear(double value) const {
  value = clamp(value);

  switch (type) {
  case SRGB:
    return srgbToLinear(value);
  case GAMMA:
    return std::pow(value, gamma);
  case TABLE: {
    const double at = value * (table.size() - 1);
    const size_t index =
        std::min(static_cast<size_t>(at), table.size() - 2);
    return clamp(table[index] + (table[index + 1] - table[index]) *
                                    (at - index));
  }
  case PARAMETRIC: {
    const double g = parameters[0], a = parameters[1], b = parameters[2];
    const double c = parameters[3], d = parameters[4], e = parameters[5];
    const double f = parameters[6];
    const auto power = [&](double base) {
      return std::pow(std::max(base, 0.0), g);
    };

    switch (function) {
    case 0:
      return clamp(power(value));
    case 1:
      return clamp(value >= -b / a ? power(a * value + b) : 0);
    case 2:
      return clamp(value >= -b / a ? power(a * value + b) + c : c);
    case 3:
      return clamp(value >= d ? power(a * value + b) : c * value);
    default:
      return clamp(value >= d ? power(a * value + b) + e : c * value + f);
    }
  }
  }

  return value;
}

bool parseIccProfile(const uint8_t *data, size_t size, ColorProfile &profile,
                     std::string &error) {
  profile = ColorProfile();
  profile.source = "ICC profile";

  const auto fail = [&](const std::string &text) {
    error = "ICC profile: " + text;
    return false;
  };

  if (size < 132)
    return fail("cut off");

  const size_t total = util::readBE32(data);

  if (total < 132 || total > size)
    return fail("size does not match the data");
  if (std::memcmp(data + 36, "acsp", 4) != 0)
    return fail("not an ICC profile");

  if (data[8] != 2 && data[8] != 4)
    return fail("unsupported version " + std::to_string(data[8]));

  const std::string deviceClass(data + 12, data + 16);

  if (deviceClass != "mntr" && deviceClass != "scnr" &&
      deviceClass != "spac" && deviceClass != "prtr")
    return fail("unsupported profile class '" + deviceClass + "'");

  // The white point ('wtpt') and the illuminant of the header are not
  // required: real files lack them, and the result does not depend on them.
  const std::string space(data + 16, data + 20);

  if (space != "RGB " && space != "GRAY")
    return fail("unsupported color space '" + space + "'");

  profile.gray = space == "GRAY";

  if (std::memcmp(data + 20, "XYZ ", 4) != 0)
    return fail("unsupported connection space '" +
                std::string(data + 20, data + 24) + "' (a LUT profile)");

  const size_t count = util::readBE32(data + 128);

  if (count > (total - 132) / 12)
    return fail("tag table is cut off");

  Tag matrix[3], curves[3];
  const size_t directoryEnd = 132 + count * 12;
  std::vector<std::string> signatures;
  std::vector<std::pair<size_t, size_t>> ranges;

  for (size_t i = 0; i < count; ++i) {
    const uint8_t *entry = data + 132 + i * 12;
    const std::string signature(entry, entry + 4);
    const size_t offset = util::readBE32(entry + 4);
    Tag tag;
    tag.size = util::readBE32(entry + 8);

    if (offset > total || tag.size > total - offset)
      return fail("tag '" + signature + "' is outside of the profile");

    if (offset < directoryEnd || offset % 4)
      return fail("tag '" + signature + "' is misaligned or in the header");

    tag.data = data + offset;
    signatures.push_back(signature);
    ranges.push_back({offset, tag.size});

    // Color management prefers these tables to the matrix and the curves.
    if (signature.compare(0, 3, "A2B") == 0 ||
        signature.compare(0, 3, "D2B") == 0)
      return fail("LUT profiles are not supported (tag '" + signature + "')");

    static const char *const MatrixNames[3] = {"rXYZ", "gXYZ", "bXYZ"};
    static const char *const CurveNames[3] = {"rTRC", "gTRC", "bTRC"};

    for (unsigned c = 0; c < 3; ++c) {
      if (!profile.gray && signature == MatrixNames[c])
        matrix[c] = tag;
      if (!profile.gray && signature == CurveNames[c])
        curves[c] = tag;
    }

    if (profile.gray && signature == "kTRC")
      curves[0] = tag;
  }

  std::sort(signatures.begin(), signatures.end());

  if (std::adjacent_find(signatures.begin(), signatures.end()) !=
      signatures.end())
    return fail("two tags with the same name");
  if (overlapsPartly(ranges))
    return fail("tags overlap");

  const unsigned channels = profile.gray ? 1 : 3;

  for (unsigned c = 0; c < channels; ++c) {
    std::string reason;

    if (!curves[c].data || (!profile.gray && !matrix[c].data))
      return fail("no matrix and tone curves");
    if (!readCurve(curves[c], profile.curves[c], reason))
      return fail(reason);

    if (profile.gray)
      continue;

    if (matrix[c].size < 20 || std::memcmp(matrix[c].data, "XYZ ", 4) != 0)
      return fail("invalid colorant");

    for (unsigned row = 0; row < 3; ++row)
      profile.toXyz[row][c] = readFixed(matrix[c].data + 8 + row * 4);
  }

  if (!profile.gray) {
    double inverse[3][3];

    if (!invert(profile.toXyz, inverse))
      return fail("colorants do not span a color space");
  }

  profile.kind = classify(profile);
  return true;
}

bool getPngColorProfile(const PngColor &color, bool gray,
                        ColorProfile &profile, std::string &error) {
  profile = ColorProfile();
  profile.gray = gray;
  profile.kind = gray ? COLOR_GRAY_22 : COLOR_SRGB;
  std::memcpy(profile.toXyz, SrgbMatrix, sizeof(SrgbMatrix));

  if (color.hasCicp) {
    const uint8_t *cicp = color.cicp;
    profile.source = "cICP chunk";

    // Primaries 1 (BT.709) or 12 (P3 with D65), the sRGB curve, RGB and the
    // full range.
    // A gray image keeps its values with the sRGB tuple, as with sRGB chunks.
    if ((cicp[0] == 1 || (cicp[0] == 12 && !gray)) && cicp[1] == 13 &&
        cicp[2] == 0 && cicp[3] == 1) {
      if (cicp[0] == 12) {
        profile.kind = COLOR_DISPLAY_P3;
        std::memcpy(profile.toXyz, DisplayP3Matrix, sizeof(DisplayP3Matrix));
      }
      return true;
    }

    error = "unsupported cICP chunk " + std::to_string(cicp[0]) + "," +
            std::to_string(cicp[1]) + "," + std::to_string(cicp[2]) + "," +
            std::to_string(cicp[3]);
    return false;
  }

  if (!color.icc.empty()) {
    if (!parseIccProfile(color.icc.data(), color.icc.size(), profile, error))
      return false;

    if (profile.gray != gray) {
      error = gray ? "ICC profile: an RGB profile in a gray image"
                   : "ICC profile: a gray profile in a color image";
      return false;
    }

    return true;
  }

  if (color.hasSrgb) {
    profile.source = "sRGB chunk";
    return true;
  }

  bool defaultPrimaries = true;

  if (color.hasChroma && !gray)
    for (unsigned i = 0; i < 8; ++i)
      if (std::llabs(static_cast<long long>(color.chroma[i]) -
                     SrgbChroma[i]) > ChromaTolerance)
        defaultPrimaries = false;

  const bool defaultGamma =
      !color.hasGamma ||
      std::llabs(static_cast<long long>(color.gamma) - 45455) <=
          GammaTolerance;

  if (!color.hasGamma && !color.hasChroma)
    return true;

  profile.source = color.hasGamma ? "gAMA chunk" : "cHRM chunk";

  if (!defaultPrimaries && !getChromaMatrix(color.chroma, profile.toXyz)) {
    error = "invalid cHRM chunk";
    return false;
  }

  // Without gAMA, other primaries keep the sRGB curve.
  if (color.hasGamma && !(defaultGamma && defaultPrimaries)) {
    for (ToneCurve &curve : profile.curves) {
      curve.type = ToneCurve::GAMMA;
      curve.gamma = defaultGamma ? Gray22 : 1e5 / color.gamma;
    }
  }

  if (!defaultGamma || !defaultPrimaries)
    profile.kind = classify(profile);

  return true;
}

bool convertColors(Bitmap &bitmap, const ColorProfile &profile,
                   ColorTarget target, ColorOutput &output, bool &converted,
                   std::string &error) {
  converted = false;

  if ((bitmap.channels == 2) != profile.gray) {
    error = profile.gray ? "a gray profile needs a gray image"
                         : "an RGB profile needs a color image";
    return false;
  }

  output = profile.gray ? OUTPUT_GRAY_22 : OUTPUT_SRGB;

  if (profile.kind == COLOR_DISPLAY_P3 && target == TARGET_KEEP_P3)
    output = OUTPUT_DISPLAY_P3;

  if (profile.kind == COLOR_SRGB || profile.kind == COLOR_GRAY_22 ||
      output == OUTPUT_DISPLAY_P3)
    return true;

  double matrix[3][3] = {};

  if (!profile.gray) {
    double inverse[3][3];

    if (!invert(SrgbMatrix, inverse)) {
      error = "invalid color matrix";
      return false;
    }

    multiply(inverse, profile.toXyz, matrix);
  }

  Bitmap result;
  result.width = bitmap.width;
  result.height = bitmap.height;
  result.channels = bitmap.channels;
  result.deep = true;

  if (!isImageSizeAllowed(bitmap.width, bitmap.height, bitmap.channels, true)) {
    error = "image is too large for a color conversion";
    return false;
  }

  result.samples16.resize(result.getSampleCount());

  // The curves of all sample values of the input.
  const unsigned channels = bitmap.channels - 1;
  const unsigned levels = bitmap.deep ? 65536 : 256;
  std::vector<double> linear[3];

  for (unsigned c = 0; c < channels; ++c) {
    linear[c].resize(levels);

    for (unsigned i = 0; i < levels; ++i)
      linear[c][i] = profile.curves[c].toLinear(i / double(levels - 1));
  }

  const auto toSample = [](double value) {
    return static_cast<uint16_t>(clamp(value) * 65535 + 0.5);
  };
  const size_t count = result.getSampleCount();

  for (size_t at = 0; at < count; at += bitmap.channels) {
    double values[3] = {};

    for (unsigned c = 0; c < channels; ++c)
      values[c] = linear[c][bitmap.deep ? bitmap.samples16[at + c]
                                    : bitmap.samples8[at + c]];

    if (profile.gray) {
      result.samples16[at] = toSample(std::pow(values[0], 1 / Gray22));
    } else {
      for (unsigned c = 0; c < 3; ++c)
        result.samples16[at + c] = toSample(linearToSrgb(clamp(
            matrix[c][0] * values[0] + matrix[c][1] * values[1] +
            matrix[c][2] * values[2])));
    }

    result.samples16[at + channels] = bitmap.get(at + channels);
  }

  converted = true;
  bitmap = std::move(result);
  return true;
}

} // namespace image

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

#include "common/formats/image/bitmap-ops.h"

#include <algorithm>
#include <cmath>

namespace image {
namespace {

double catmullRom(double x) {
  x = std::fabs(x);

  if (x < 1)
    return (1.5 * x - 2.5) * x * x + 1;
  if (x < 2)
    return ((-0.5 * x + 2.5) * x - 4) * x + 2;
  return 0;
}

// The input pixels of one output pixel, from 'first', and their weights, which
// add up to 1.
struct Weights {
  uint32_t first;
  std::vector<float> values;
};

std::vector<Weights> getWeights(uint32_t from, uint32_t to) {
  std::vector<Weights> result(to);
  const double ratio = double(from) / to;

  for (uint32_t i = 0; i < to; ++i) {
    const double center = (i + 0.5) * ratio - 0.5;
    const double width = std::max(ratio, 1.0); // half of the support
    const int64_t low = static_cast<int64_t>(std::floor(center - 2 * width));
    const int64_t high = static_cast<int64_t>(std::ceil(center + 2 * width));
    const int64_t first = std::max<int64_t>(low, 0);
    const int64_t last = std::min<int64_t>(high, int64_t(from) - 1);
    std::vector<double> sums(static_cast<size_t>(last - first + 1), 0);
    double total = 0;

    for (int64_t j = low; j <= high; ++j) {
      const double weight = catmullRom((j - center) / width);
      sums[static_cast<size_t>(
          std::min(std::max(j, first), last) - first)] += weight;
      total += weight;
    }

    result[i].first = static_cast<uint32_t>(first);

    for (const double sum : sums)
      result[i].values.push_back(static_cast<float>(sum / total));
  }

  return result;
}

} // unnamed namespace

bool isOpaque(const Bitmap &bitmap) {
  const size_t count = bitmap.getSampleCount();

  for (size_t i = bitmap.channels - 1u; i < count; i += bitmap.channels)
    if (toSample8(bitmap.get(i)) != 255)
      return false;

  return true;
}

bool toColor(Bitmap &bitmap, std::string &error) {
  if (bitmap.channels != 2)
    return true;

  if (!isImageSizeAllowed(bitmap.width, bitmap.height, 4, bitmap.deep)) {
    error = "gray image is too large to be turned into colors";
    return false;
  }

  Bitmap result;
  result.width = bitmap.width;
  result.height = bitmap.height;
  result.channels = 4;
  result.deep = bitmap.deep;
  const size_t pixels = size_t(bitmap.width) * bitmap.height;

  if (bitmap.deep)
    result.samples16.resize(result.getSampleCount());
  else
    result.samples8.resize(result.getSampleCount());

  for (size_t i = 0; i < pixels; ++i)
    for (unsigned c = 0; c < 4; ++c) {
      const size_t from = i * 2 + (c == 3);

      if (bitmap.deep)
        result.samples16[i * 4 + c] = bitmap.samples16[from];
      else
        result.samples8[i * 4 + c] = bitmap.samples8[from];
    }

  bitmap = std::move(result);
  return true;
}

bool scaleDown(const Bitmap &in, uint32_t width, uint32_t height, Bitmap &out,
               std::string &error) {
  if (width > in.width || height > in.height) {
    error = "cannot scale " + std::to_string(in.width) + "x" +
            std::to_string(in.height) + " to " + std::to_string(width) + "x" +
            std::to_string(height);
    return false;
  }
  return scaleImage(in, width, height, out, error);
}

bool scaleImage(const Bitmap &in, uint32_t width, uint32_t height, Bitmap &out,
                std::string &error) {
  if (!width || !height) {
    error = "cannot scale to " + std::to_string(width) + "x" +
            std::to_string(height);
    return false;
  }

  Bitmap result;
  result.width = width;
  result.height = height;
  result.channels = in.channels;
  result.deep = true;

  if (!isImageSizeAllowed(width, height, in.channels, true)) {
    error = "image is too large";
    return false;
  }

  result.samples16.resize(result.getSampleCount());
  const std::vector<Weights> columns = getWeights(in.width, width);
  const std::vector<Weights> rows = getWeights(in.height, height);
  const unsigned channels = in.channels;
  const unsigned colors = channels - 1;
  // One row of the input size, filtered vertically, premultiplied.
  std::vector<float> line(size_t(in.width) * channels);

  for (uint32_t y = 0; y < height; ++y) {
    std::fill(line.begin(), line.end(), 0.0f);

    for (size_t k = 0; k < rows[y].values.size(); ++k) {
      const float weight = rows[y].values[k];
      size_t at = (rows[y].first + k) * in.width * channels;

      for (uint32_t x = 0; x < in.width; ++x, at += channels) {
        const float alpha = in.get(at + colors) / 65535.0f;
        const float scaled = weight * alpha;

        for (unsigned c = 0; c < colors; ++c)
          line[size_t(x) * channels + c] +=
              scaled * (in.get(at + c) / 65535.0f);

        line[size_t(x) * channels + colors] += scaled;
      }
    }

    for (uint32_t x = 0; x < width; ++x) {
      float sums[4] = {};

      for (size_t k = 0; k < columns[x].values.size(); ++k)
        for (unsigned c = 0; c < channels; ++c)
          sums[c] += columns[x].values[k] *
                     line[(columns[x].first + k) * channels + c];

      const float alpha = std::min(std::max(sums[colors], 0.0f), 1.0f);
      const uint16_t storedAlpha = static_cast<uint16_t>(alpha * 65535 + 0.5f);
      const size_t at = (size_t(y) * width + x) * channels;

      for (unsigned c = 0; c < colors; ++c) {
        const float color =
            storedAlpha ? std::min(std::max(sums[c] / alpha, 0.0f), 1.0f) : 0;
        result.samples16[at + c] =
            static_cast<uint16_t>(color * 65535 + 0.5f);
      }

      result.samples16[at + colors] = storedAlpha;
    }
  }

  out = std::move(result);
  return true;
}

util::Bytes toPremultipliedBgra(const Bitmap &bitmap) {
  const size_t pixels = size_t(bitmap.width) * bitmap.height;
  const unsigned channels = bitmap.channels;
  util::Bytes out(pixels * 4);

  for (size_t i = 0; i < pixels; ++i) {
    const uint8_t alpha = toSample8(bitmap.get(i * channels + channels - 1));

    for (unsigned c = 0; c < 3; ++c) {
      const size_t from = i * channels + (channels == 4 ? 2 - c : 0);
      out[i * 4 + c] = premultiply(toSample8(bitmap.get(from)), alpha);
    }

    out[i * 4 + 3] = alpha;
  }

  return out;
}

Bitmap toPremultipliedRoundTrip(const Bitmap &bitmap) {
  const util::Bytes pixels = toPremultipliedBgra(bitmap);
  Bitmap result;
  result.width = bitmap.width;
  result.height = bitmap.height;
  result.channels = 4;
  result.samples8.resize(pixels.size());

  for (size_t i = 0; i < pixels.size(); i += 4) {
    const unsigned alpha = pixels[i + 3];

    for (unsigned c = 0; c < 3; ++c)
      result.samples8[i + c] = static_cast<uint8_t>(
          alpha ? std::min((pixels[i + 2 - c] * 255u + alpha / 2) / alpha, 255u)
                : 0);

    result.samples8[i + 3] = static_cast<uint8_t>(alpha);
  }

  return result;
}

util::Bytes toPremultipliedGray(const Bitmap &bitmap) {
  const size_t pixels = size_t(bitmap.width) * bitmap.height;
  util::Bytes out(pixels * 2);

  for (size_t i = 0; i < pixels; ++i) {
    const uint8_t alpha = toSample8(bitmap.get(i * 2 + 1));
    out[i * 2] = premultiply(toSample8(bitmap.get(i * 2)), alpha);
    out[i * 2 + 1] = alpha;
  }

  return out;
}

} // namespace image

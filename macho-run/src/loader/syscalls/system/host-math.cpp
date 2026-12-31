/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// The math functions and gmtime that FILE_INFO takes from the host.
#include "cpu/memory.h"
#include "guest/darwin-errors.h"
#include "syscalls/system/host-math.h"
#include <cmath>
#include <ctime>

namespace {

enum class MathOp : uint64_t {
  ACOS = 0,
  ASIN = 1,
  ATAN = 2,
  COS = 3,
  COSH = 4,
  ERF = 5,
  LOG1P = 6,
  SINH = 7,
  TAN = 8,
  TANH = 9,
};

} // namespace

int64_t hostMath(Memory &m, uint64_t op, uint64_t buf) {
  double xy[2];
  m.mustRead(buf, xy, 16);

  if (op >= 11)
    return darwin::INVALID_ARGUMENT;

  double x = xy[0], y = xy[1], res = 0;

  switch (static_cast<MathOp>(op)) {
  case MathOp::ACOS:
    res = acos(x);
    break;

  case MathOp::ASIN:
    res = asin(x);
    break;

  case MathOp::ATAN:
    res = atan(x);
    break;

  case MathOp::COS:
    res = cos(x);
    break;

  case MathOp::COSH:
    res = cosh(x);
    break;

  case MathOp::ERF:
    res = erf(x);
    break;

  case MathOp::LOG1P:
    res = log1p(x);
    break;

  case MathOp::SINH:
    res = sinh(x);
    break;

  case MathOp::TAN:
    res = tan(x);
    break;

  case MathOp::TANH:
    res = tanh(x);
    break;

  default:
    res = atan2(x, y);
    break;
  }

  m.mustStore(buf, &res, 8);
  return 0;
}

int64_t hostGmtime(Memory &m, uint64_t stampAt, uint64_t out) {
  int64_t stamp = (int64_t)m.readWord(stampAt, 8);
  time_t t = (time_t)stamp;
  struct tm tmv;

  if (!gmtime_r(&t, &tmv))
    return darwin::VALUE_TOO_LARGE;

  int32_t v[8] = {tmv.tm_sec, tmv.tm_min,  tmv.tm_hour, tmv.tm_mday,
                  tmv.tm_mon, tmv.tm_year, tmv.tm_wday, tmv.tm_yday};
  m.mustStore(out, v, sizeof v);
  return 0;
}

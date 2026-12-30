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

// The values are those of Apple's ibtool 27.3 for these colors of a
// storyboard.

#include "test-framework/test.h"
#include "uikit/color-math.h"

TEST("Display P3 gives Apple's extended sRGB, to the last bit") {
  const struct {
    float p3[3];
    double srgb[3];
  } rows[] = {
      {{1, 0, 0},
       {1.0930908918380737, -0.22684034705162048, -0.15007957816123962}},
      {{0, 0, 1},
       {-0.00035185276647098362, 0.00027732315356843174, 1.0420056581497192}},
      {{0.02f, 0.03f, 0.04f},
       {0.01774970069527626, 0.030421137809753418, 0.04116261750459671}},
      {{0.9452706956f, 0.9014274576f, 0.03058998303f},
       {0.95478147268295288, 0.89951115846633911, -0.30707323551177979}},
  };
  for (const auto &row : rows) {
    float srgb[3];
    uikit::convertP3(row.p3, srgb);
    for (int i = 0; i < 3; ++i)
      CHECK_EQ(static_cast<double>(srgb[i]), row.srgb[i]);
  }
}

TEST("a calibrated gray gives Apple's gray, to the last bit") {
  const struct {
    float calibrated;
    double gray;
  } rows[] = {
      {0.5f, 0.57230675220489502},
      {0.3f, 0.37265488505363464},
      {0.6666666667f, 0.72336632013320923},
      {0.1472812494f, 0.19582054018974304},
  };
  for (const auto &row : rows)
    CHECK_EQ(static_cast<double>(
                 uikit::convertCalibratedWhite(row.calibrated)),
             row.gray);
}

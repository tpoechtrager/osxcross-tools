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

// Prints a NIB as text. usage: nib-text <file.nib>

#include <iostream>
#include <string>

#include "harness/compare.h"

int main(int argc, char **argv) {
  std::string text;
  if (argc != 2 || !harness::writeProductsText(argv[1], text,
                                              /*reference=*/true)) {
    std::cerr << "usage: nib-text <file or folder>\n";
    return 2;
  }
  std::cout << text;
  return 0;
}

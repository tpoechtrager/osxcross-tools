/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_OUTLET_ORDER_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_OUTLET_ORDER_H

// The tolerance of the order of the "storyboard" outlets.
//
// The NIB of a navigation or tab bar controller has one such outlet for itself
// and one for each controller in it. Apple's ibtool writes them in an order
// that varies between runs for nested containers (measured with Xcode 27).

#include "harness/nib-model.h"

namespace harness {

// For the NIB of a controller in a compiled storyboard: if both have these
// outlets in one block at the start of the connections, with the same pairs of
// source and destination, each once, but in another order, both blocks get one
// order. Every source must be a controller of the NIB, every destination the
// proxy for the storyboard, and only the list of the connections may refer to
// an outlet of the block. The ends are compared as the numbers of their
// objects. True if the orders differed.
bool tolerateOutletOrder(Tree &reference, Tree &ours);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_OUTLET_ORDER_H

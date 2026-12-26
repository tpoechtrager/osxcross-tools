/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_LEGACY_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_LEGACY_H

// The step of a legacy target (PBXLegacyTarget), which runs an external
// build tool instead of compiling.

#include <string>

#include "plan/plan.h"

namespace plan {

// action is the one of the settings or "clean"; the tool sees it in ACTION,
// which is empty for "build" (measured with Xcode 27.3).
Step planLegacyTarget(const project::Target &target,
                      const settings::Table &table, const std::string &action);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_LEGACY_H

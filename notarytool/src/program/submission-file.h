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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_SUBMISSION_FILE_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_SUBMISSION_FILE_H

#include <string>

#include "common/base/platform/platform.h"

namespace program {

// Whether the file has one of the formats that Apple's service takes: a ZIP
// archive, a disk image (UDIF) or an installer package. It looks only at the
// marks of the formats, not at the contents.
bool checkSubmissionFormat(const platform::FileReader &file,
                           std::string &error);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_SUBMISSION_FILE_H

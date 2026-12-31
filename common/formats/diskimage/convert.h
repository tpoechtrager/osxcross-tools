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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_FORMATS_DISKIMAGE_CONVERT_H
#define OSXCROSS_COMMON_FORMATS_DISKIMAGE_CONVERT_H

// Writes the disk of a UDIF image or of a raw disk image again. The sectors
// are copied as they are.

#include <string>
#include <vector>

#include "common/formats/diskimage/image-output.h"

namespace diskimage {

// AUTOMATIC: a UDIF image or a disk that is recognized. FORCED_RAW: every
// file but a UDIF image, which is refused.
enum SourceMode { AUTOMATIC, FORCED_RAW };

struct ConvertRequest {
  ConvertRequest()
      : overwrite(false), replaceSource(false), mode(AUTOMATIC) {}

  std::string source;
  std::string image; // the final name
  bool overwrite;
  // The image may be the source itself: the same path after resolving the
  // folders, of a file with one name. A link or another name of the source is
  // still refused.
  bool replaceSource;
  SourceMode mode;
  OutputFormat format;
  Progress progress;
  // Called in place right before the last check of the source, for tests. May
  // be empty.
  std::function<void()> beforeLastCheck;
};

// What is lost or could not be checked.
struct ConvertNotes {
  ConvertNotes() : signature(false) {}

  bool signature;                     // of the source, which is not kept
  std::vector<std::string> resources; // that are not kept
  std::string checksum; // why the source could not be checked
};

enum ConvertResult {
  CONVERTED,
  // The source is not recognized; FORCED_RAW would take it.
  UNRECOGNIZED_RAW,
  CONVERT_FAILED
};

// The image is written to a temporary file and renamed when it was checked.
// 'notes' are also filled if the conversion fails.
ConvertResult convert(const ConvertRequest &request, ConvertNotes &notes,
                      std::string &error);

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_CONVERT_H

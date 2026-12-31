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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "convert/convert.h"

#include "common/base/util/text.h"
#include "common/formats/diskimage/convert.h"
#include "output/report.h"

namespace convert {

namespace {

#ifndef _WIN32

// Appends the warnings of 'notes', of the image 'source'.
void addWarnings(const std::string &source,
                 const diskimage::ConvertNotes &notes,
                 std::vector<std::string> &warnings) {
  if (!notes.checksum.empty())
    warnings.push_back(source + ": " + notes.checksum);

  if (notes.signature)
    warnings.push_back(source +
                       ": the signature is not kept; sign the new image");

  if (!notes.resources.empty()) {
    std::string names;

    for (const std::string &name : notes.resources)
      names += (names.empty() ? "" : ", ") + util::escapeControls(name);

    warnings.push_back(source + ": the resources of the image are not kept (" +
                       names + "), such as a licence to accept");
  }
}

#endif

} // unnamed namespace

bool run(const Options &options, std::ostream &out,
         std::vector<std::string> &warnings, std::string &error) {
#ifdef _WIN32
  static_cast<void>(options);
  static_cast<void>(out);
  static_cast<void>(warnings);
  error = "converting disk images is not supported on Windows";
  return false;
#else
  diskimage::ConvertRequest request;
  request.source = options.source;
  request.image = options.image;
  request.overwrite = options.overwrite;
  request.mode =
      options.rawSource ? diskimage::FORCED_RAW : diskimage::AUTOMATIC;
  request.format.raw = options.raw;
  request.format.compression = options.compression;
  request.format.level = options.level;
  request.format.threads = options.tasks;
  output::Progress progress(out);

  if (options.puppetStrings)
    request.progress = progress.callback();

  diskimage::ConvertNotes notes;
  const diskimage::ConvertResult result =
      diskimage::convert(request, notes, error);
  addWarnings(options.source, notes, warnings);

  if (result == diskimage::UNRECOGNIZED_RAW)
    error += "; -srcimagekey diskimage-class=CRawDiskImage takes it as a "
             "raw disk";

  if (result != diskimage::CONVERTED)
    return false;

  if (!options.quiet)
    output::printCreated(out, options.image, options.plist);

  return true;
#endif
}

} // namespace convert

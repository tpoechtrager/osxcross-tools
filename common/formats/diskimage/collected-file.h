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

#ifndef OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTED_FILE_H
#define OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTED_FILE_H

#include <cstdint>
#include <memory>
#include <string>

#include "common/formats/archive/source.h"

namespace diskimage {

// What tells whether a file is still the one that was collected.
struct FileState {
  FileState()
      : device(0), file(0), size(0), seconds(0), nanoseconds(0) {}

  uint64_t device;
  uint64_t file;
  uint64_t size;
  int64_t seconds; // of the modification
  uint32_t nanoseconds;
};

// The data of a file of a source. The file is opened for each read and no
// link below 'root' is followed, so that no descriptor is kept and several
// threads may read. A read fails if the file is not as it was collected,
// before or after it was read.
class CollectedFile : public archive::Source {
public:
  // The file 'path' below the folder 'root', or the file 'root' itself if
  // 'path' is empty.
  CollectedFile(const std::shared_ptr<const std::string> &root,
             const std::string &path, const FileState &state)
      : root(root), path(path), state(state) {}

  uint64_t size() const override { return state.size; }

  bool read(uint64_t offset, uint8_t *buffer, size_t count,
            std::string &error) const override;

private:
  std::string getName() const;

  std::shared_ptr<const std::string> root;
  std::string path;
  FileState state;
};

} // namespace diskimage

#endif // OSXCROSS_COMMON_FORMATS_DISKIMAGE_COLLECTED_FILE_H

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

#ifndef OSXCROSS_COMMON_BASE_UTIL_OUTPUT_FILE_H
#define OSXCROSS_COMMON_BASE_UTIL_OUTPUT_FILE_H

// A file that appears at its destination only when it is complete. The data
// goes to a new temporary file in the directory of the destination (created
// exclusively, so that nothing existing is touched), and commit() renames it
// to the destination after the write was checked and the file closed. If the
// object is destroyed without a successful commit(), the temporary file is
// deleted: only that one, never one of another process. The destination is
// untouched until the rename.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"

namespace util {

class OutputFile {
public:
  OutputFile()
      : overwrite(false), committed(false), hasReplaced(false),
        keepMode(false), synced(false) {}
  ~OutputFile(); // removes the temporary file of a file that was not committed

  OutputFile(const OutputFile &) = delete;
  OutputFile &operator=(const OutputFile &) = delete;

  // Creates the temporary file next to 'destination'. Fails, with a reason,
  // if the destination is a directory or another kind of file than a
  // regular one or a symbolic link, if it exists and 'overwrite' is false,
  // if it is (also through symbolic links) one of the 'inputs' (device and
  // file number, as platform::FileInfo gives them) or if the directory is
  // not writable. With 'overwrite' a symbolic link at the destination is
  // replaced, not followed. The mode of the new file is 0666 with the
  // umask applied.
  //
  // With 'replaced' the destination itself (a link is not followed) must
  // have these device and file numbers, now and at commit(). With 'keepMode'
  // it must be a regular file, and the new file gets its permissions,
  // without those of a group that it cannot keep; until then it has the mode
  // 0600.
  bool open(const std::string &destination, bool overwrite,
            const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
            std::string &error,
            const std::pair<uint64_t, uint64_t> *replaced = nullptr,
            bool keepMode = false);

  // Appends data. Fails if the system reports an error.
  bool write(const uint8_t *data, size_t size);

  // Returns when what was written is on the disk. commit() does this itself
  // with 'keepMode'; a caller that checks something right before commit()
  // calls it first, as it can take long. On failure the file is removed.
  bool sync(std::string &error);

  // Checks the close of the file and renames it to the destination. Without
  // 'overwrite' nothing that another process made there is replaced
  // (platform::renameFileNew()). The destination must still not be one of the
  // inputs, and if 'block' holds a signal back, nothing is renamed. The
  // temporary file is gone afterwards in every case.
  bool commit(std::string &error,
              const platform::SignalBlock *block = nullptr);

  // Deletes the temporary file; the destination is as it was.
  void abandon();

  // The path of the temporary file, for tests; empty when there is none.
  const std::string &getTemporaryPath() const { return temporary; }

private:
  bool copyMode(const platform::FileInfo &old, std::string &error);

  platform::FileWriter writer;
  std::string destination;
  std::string temporary;
  std::vector<std::pair<uint64_t, uint64_t> > inputs;
  bool overwrite;
  bool committed;
  bool hasReplaced;
  bool keepMode;
  bool synced;
  std::pair<uint64_t, uint64_t> replacedFile;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_OUTPUT_FILE_H

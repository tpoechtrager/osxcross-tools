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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_HANDLER_APFS_H
#define XC_UNPACK_HANDLER_APFS_H

// The APFS containers of a disk: "info", "ls", "cat", "x" and "rsrc" on the
// volumes of the partitions that hold one. A raw container, as the cryptexes
// are, is a disk whose one partition is the whole of it.

#include <cstdint>
#include <vector>

#include "common/formats/archive/source.h"
#include "common/formats/image/partitions.h"
#include "handler/handler.h"

namespace handler {

enum ApfsCommand { APFS_LIST, APFS_CAT, APFS_EXTRACT, APFS_RSRC };

// Whether a partition has the magic number of a container superblock. The
// superblock can still be damaged.
bool hasApfs(const archive::Source &disk,
             const std::vector<image::Partition> &partitions);

// The lines of "info" for the containers and their volumes, and nothing if
// there is none. 'labels' names the partition in each line of a container.
Status describeApfs(Context &context, const archive::Source &disk,
                    const std::vector<image::Partition> &partitions,
                    bool labels);

// Runs a command on the volume that --volume names, or on the only one that
// can be read. 'disk' must have a container (hasApfs()).
Status runApfs(Context &context, const archive::Source &disk,
               const std::vector<image::Partition> &partitions,
               ApfsCommand command);

} // namespace handler

#endif // XC_UNPACK_HANDLER_APFS_H

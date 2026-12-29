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

#include "common/formats/image/apfs/container.h"
#include "common/formats/image/sparse.h"
#include "handler/handler.h"

namespace handler {

namespace {

// Runs each command on the disk of the image: an APFS container without a
// partition table, or else what the handler of raw disks finds.
class SparseHandler : public Handler {
public:
  explicit SparseHandler(const image::SparseImage &image) : image(image) {}

  detect::Format format() const override { return detect::SPARSE; }

  Status info(Context &context) override;
  Status list(Context &context) override {
    return disk(context)->list(context);
  }
  Status cat(Context &context) override { return disk(context)->cat(context); }
  Status dump(Context &context) override {
    return disk(context)->dump(context);
  }
  Status bench(Context &context) override {
    return disk(context)->bench(context);
  }
  Status rsrc(Context &context) override {
    return disk(context)->rsrc(context);
  }
  Status extract(Context &context) override {
    return disk(context)->extract(context);
  }

private:
  static std::unique_ptr<Handler> disk(const Context &context) {
    return createHandler(image::apfs::Container::detect(*context.source)
                             ? detect::APFS
                             : detect::DISK);
  }

  const image::SparseImage &image;
};

Status SparseHandler::info(Context &context) {
  context.output.print(
      "format: %s\nbands: %llu of %llu stored, %llu bytes each\n",
      image.isBundle() ? "sparse bundle" : "sparse image",
      static_cast<unsigned long long>(image.getStoredBandCount()),
      static_cast<unsigned long long>(image.getBandCount()),
      static_cast<unsigned long long>(image.getBandSize()));
  return disk(context)->info(context);
}

} // unnamed namespace

std::unique_ptr<Handler> createSparseHandler(const image::SparseImage &image) {
  return std::unique_ptr<Handler>(new SparseHandler(image));
}

} // namespace handler

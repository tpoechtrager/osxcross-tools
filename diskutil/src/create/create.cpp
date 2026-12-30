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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include "create/create.h"

#include <algorithm>
#include <cerrno>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/compress/lzfse.h"
#include "common/formats/diskimage/convert.h"
#include "common/formats/diskimage/create.h"
#include "common/formats/image/apfs/names.h"
#include "common/formats/image/disk-copy.h"
#include "info/image-format.h"

namespace create {

namespace {

// The longest name that diskutil of macOS 27 keeps, in bytes of UTF-8.
const size_t MaxNameBytes = 127;

// The smallest image without a file system that it makes.
const uint64_t MinEmptySectors = 80;

// It refuses 10^18 bytes and more as too large.
const uint64_t MaxBytes = 1000000000000000000u;

std::string toLower(std::string text) {
  for (char &c : text) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return text;
}

// The extension as macOS sees it: none for ".name" and "name.".
std::string getExtension(const std::string &path) {
  const std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');

  if (dot == std::string::npos || dot == 0)
    return std::string();

  return name.substr(dot + 1);
}

#ifndef _WIN32
// The message of macOS for a system error.
std::string systemMessage(int number) {
  return "The operation couldn\xe2\x80\x99t be completed. " +
         platform::getErrorMessage(number);
}
#endif

bool fail(Failure &failure, const std::string &message) {
  failure.message = message;
  return false;
}

bool refuse(Failure &failure, const std::string &message) {
  failure.unsupported = true;
  return fail(failure, message);
}

// Refuses the formats that an extension selects without --format.
bool checkExtension(const std::string &image, Failure &failure) {
  const std::string extension = toLower(getExtension(image));

  if (extension == "asif" || extension == "sparsebundle")
    return refuse(failure, "images of the format ." + extension +
                               " are not supported");

  return true;
}

#ifndef _WIN32
std::string addExtension(const std::string &image) {
  return getExtension(image).empty() ? image + ".dmg" : image;
}

// Whether an image can be made at 'path'. Apple's tool replaces a regular
// file, and also a link to one, which ours keeps.
bool checkImage(const std::string &path, bool &exists,
                platform::FileInfo &info, Failure &failure) {
  exists = platform::getFileInfo(path, false, info);

  if (!exists) {
    platform::FileInfo folder;

    if (!platform::getFileInfo(util::getDirName(path), true, folder))
      return fail(failure, systemMessage(errno));

    return true;
  }

  if (info.type == platform::FILE_SYMLINK) {
    platform::FileInfo target;

    if (platform::getFileInfo(path, true, target) &&
        target.type == platform::FILE_DIRECTORY)
      return fail(failure, systemMessage(EISDIR));

    return fail(failure, path + " is a symbolic link, which is not replaced");
  }

  if (info.type == platform::FILE_DIRECTORY)
    return fail(failure, systemMessage(EISDIR));

  if (info.type != platform::FILE_REGULAR)
    return fail(failure, path + " is not a file");

  return true;
}

// Whether 'path' is the folder 'folder' or lies in it. The identities are
// compared, as a file system can ignore case.
bool isInside(const std::string &path, const platform::FileInfo &folder) {
  std::string at = platform::getRealPath(path);

  for (;;) {
    platform::FileInfo info;

    if (platform::getFileInfo(at, true, info) && info.device == folder.device &&
        info.file == folder.file)
      return true;

    const std::string parent = util::getDirName(at);

    if (parent == at)
      return false;

    at = parent;
  }
}

// Spaces around the name are dropped and it is cut at a character.
std::string volumeName(const std::string &given) {
  const size_t first = given.find_first_not_of(' ');

  if (first == std::string::npos)
    return "untitled";

  std::string name =
      given.substr(first, given.find_last_not_of(' ') - first + 1);

  if (name.size() > MaxNameBytes) {
    size_t end = MaxNameBytes;

    while (end > 0 && (name[end] & 0xc0) == 0x80)
      --end;

    name.resize(end);
  }

  return name;
}

// The progress line of Apple's tool, with its no-break space.
diskimage::Progress showProgress(std::ostream &err, int &last) {
  return [&err, &last](uint64_t done, uint64_t total) {
    if (total == 0)
      return;

    const int percent = static_cast<int>(100.0 * done / total);

    if (percent == 0 || percent == last)
      return;

    last = percent;
    err << '\r' << '[' << percent << "\xc2\xa0% completed] " << std::flush;
  };
}

void printCreated(std::ostream &out, const std::string &image, bool plist) {
  if (!plist) {
    out << '\n' << image << " created" << std::endl;
    return;
  }

  plist::Value list = plist::makeDict();
  list.set("image-path", plist::makeString(image));
  out << plist::writeXML(list) << std::endl;
}

bool fromFolder(const FromRequest &request, const std::string &image,
                const diskimage::Progress &progress, std::ostream &err,
                Failure &failure) {
  diskimage::CreateRequest create;
  create.sources.push_back({request.source, true, std::string()});
  create.rules.hardLinks = false;
  create.rules.rootAttributes = true;
  create.rules.skipSpecialFiles = true;
  // There is no option to say that a file of the source may be lost.
  create.rules.refuseImage = true;
  create.rules.excluded = {".DS_Store", ".Spotlight-V100", ".Trashes",
                           ".fseventsd"};
  create.image = image;
  create.overwrite = true;
  create.volumeName = volumeName(
      request.hasVolumeName
          ? request.volumeName
          : util::getBaseName(platform::getRealPath(request.source)));

  if (create.volumeName == "/")
    create.volumeName = "untitled";

  create.fileSystem = diskimage::APFS;
  create.format = request.format;
  create.progress = progress;

  if (request.verbose)
    err << "Creating disk image: " << image << "\nSource folder: "
        << request.source << std::endl;

  std::string error;

  if (!diskimage::create(create, error))
    return fail(failure, error == platform::getErrorMessage(ENOSPC)
                             ? systemMessage(ENOSPC)
                             : error);

  return true;
}

bool fromImage(const FromRequest &request, const std::string &image,
               const platform::FileInfo &source, bool exists,
               const diskimage::Progress &progress, std::ostream &err,
               Failure &failure) {
  diskimage::ConvertRequest convert;
  convert.source = request.source;
  convert.image = image;
  convert.overwrite = true;
  convert.format = request.format;
  convert.progress = progress;
  image::DiskFile type;
  std::string error;

  {
    archive::FileSource file;

    if (!file.open(request.source, error) ||
        !image::classifyDiskFile(file, type, error))
      return fail(failure, error);
  }

  // Apple's tool takes every file of whole sectors as a raw disk.
  if (type != image::DISK_UDIF) {
    if (source.size == 0 || source.size % image::SectorSize != 0)
      return fail(failure, "The disk image is corrupted");

    convert.mode = diskimage::FORCED_RAW;
  }

  platform::FileInfo old;

  if (exists && platform::getFileInfo(image, true, old) &&
      old.device == source.device && old.file == source.file) {
    // What Apple's tool converts in place.
    if (request.format.raw)
      return fail(failure, "in-place conversion into this image format is "
                           "not supported");

    info::ImageFormat format;

    if (!info::getImageFormat(request.source, format, error))
      return fail(failure, error);

    if (format != info::RAW && format != info::UDRO)
      return fail(failure, "in-place conversion from this image format is "
                           "not supported");

    convert.replaceSource = true;
  }

  if (request.verbose)
    err << "Creating disk image: " << image << "\nSource disk image: "
        << request.source << std::endl;

  diskimage::ConvertNotes notes;
  const diskimage::ConvertResult result =
      diskimage::convert(convert, notes, error);

  if (!notes.checksum.empty())
    err << "Warning: " << request.source << ": " << notes.checksum
        << std::endl;

  if (notes.signature)
    err << "Warning: " << request.source
        << ": the signature is not kept; sign the new image" << std::endl;

  // Images of Apple's diskutil have a "uuid", which says nothing of the disk.
  if (std::any_of(notes.resources.begin(), notes.resources.end(),
                  [](const std::string &name) { return name != "uuid"; }))
    err << "Warning: " << request.source
        << ": the resources of the image, such as a licence, are not kept"
        << std::endl;

  if (result != diskimage::CONVERTED)
    return fail(failure, error);

  return true;
}

#endif

} // unnamed namespace

bool parseFormat(const std::string &name, diskimage::OutputFormat &format) {
  format = diskimage::OutputFormat();

  if (name == "raw") {
    format.raw = true;
  } else if (name == "udro") {
    format.compression = image::UDIF_RAW;
  } else if (name == "udzo") {
    format.compression = image::UDIF_ZLIB;
  } else if (name == "ulfo") {
    format.compression = image::UDIF_LZFSE;
  } else if (name == "ulmo") {
    format.compression = image::UDIF_LZMA;
    format.level = 6; // of xz, as hdiutil uses
  } else {
    return false;
  }

  return true;
}

bool parseSize(const std::string &text, uint64_t &bytes) {
  size_t at = 0;
  uint64_t whole = 0;
  std::string fraction; // the digits behind the point
  bool large = false;

  for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at) {
    const unsigned digit = static_cast<unsigned>(text[at] - '0');

    if (whole > (UINT64_MAX - digit) / 10)
      large = true;
    else
      whole = whole * 10 + digit;
  }

  if (at == 0)
    return false;

  if (at < text.size() && text[at] == '.') {
    for (++at; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at)
      fraction += text[at];

    if (fraction.empty())
      return false;
  }

  std::string unit = toLower(text.substr(at));
  uint64_t factor = 1;

  if (unit == "s") {
    factor = image::SectorSize;
  } else if (!unit.empty() && unit != "b") {
    const size_t power = std::string("kmgtpe").find(unit[0]);
    unit.erase(0, 1);

    if (power == std::string::npos ||
        (!unit.empty() && unit != "b" && unit != "i" && unit != "ib"))
      return false;

    const uint64_t base = unit.compare(0, 1, "i") == 0 ? 1024 : 1000;

    for (size_t i = 0; i <= power; ++i)
      factor *= base;
  }

  // The fraction of the unit rounded down, from its last digit on. No step
  // passes 10 times the largest factor, which fits.
  uint64_t part = 0;

  for (size_t i = fraction.size(); i-- > 0;)
    part = (static_cast<uint64_t>(fraction[i] - '0') * factor + part) / 10;

  if (large || whole > (UINT64_MAX - factor) / factor)
    bytes = UINT64_MAX;
  else
    bytes = whole * factor + part;

  return true;
}

bool from(const FromRequest &request, std::ostream &out, std::ostream &err,
          Failure &failure) {
  platform::FileInfo source;

  if (!platform::getFileInfo(request.source, true, source)) {
    if (request.source.compare(0, 4, "disk") == 0)
      return refuse(failure, "devices are not supported as the source");

    return fail(failure, "Source path not found: " + request.source);
  }

  if (source.type == platform::FILE_OTHER)
    return refuse(failure, "only folders and images are supported as the "
                           "source, not devices and other files");

  const bool folder = source.type == platform::FILE_DIRECTORY;

  // Apple's tool converts these.
  if (const char *what = info::getUnsupportedContainer(request.source))
    return refuse(failure, std::string(what) + " are not supported");

  if (request.hasShadow) {
    if (folder)
      return fail(failure, "Create with shadow is not an option when "
                           "creating from folder");

    return refuse(failure, "--shadow is not supported");
  }

  FromRequest resolved = request;

  if (!request.hasFormat) {
    if (!checkExtension(request.image, failure))
      return false;

    // Apple's default, ULFO, needs the LZFSE library.
    parseFormat(compress::lzfseAvailable() ? "ulfo" : "udzo",
                resolved.format);
  }

#ifdef _WIN32
  static_cast<void>(out);
  static_cast<void>(err);
  return fail(failure, "creating disk images is not supported on Windows");
#else
  const std::string image = addExtension(request.image);
  failure.creating = true;
  bool exists = false;
  platform::FileInfo info;

  if (!checkImage(image, exists, info, failure))
    return false;

  // Also in a folder that is left out: the file would be gone, and no
  // option says that it may.
  if (folder && exists && isInside(util::getDirName(image), source))
    return fail(failure, image + ": the image is a file of the source folder");

  int last = -1;
  const diskimage::Progress progress = showProgress(err, last);

  if (folder ? !fromFolder(resolved, image, progress, err, failure)
             : !fromImage(resolved, image, source, exists, progress, err,
                          failure))
    return false;

  printCreated(out, image, request.plist);
  return true;
#endif
}

bool blank(const BlankRequest &request, std::ostream &out, std::ostream &err,
           Failure &failure) {
  if (!request.hasFormat && !checkExtension(request.image, failure))
    return false;

#ifdef _WIN32
  static_cast<void>(out);
  static_cast<void>(err);
  return fail(failure, "creating disk images is not supported on Windows");
#else
  const std::string image = addExtension(request.image);
  failure.creating = true;
  const uint64_t sectors = request.size / image::SectorSize;

  if (request.size >= MaxBytes)
    return fail(failure, systemMessage(EFBIG));

  // Never "as large as needed", as 0 sectors are for diskimage::create().
  if (sectors < (request.noFileSystem ? MinEmptySectors : 1))
    return fail(failure, systemMessage(ENOSPC));

  bool exists = false;
  platform::FileInfo info;

  if (!checkImage(image, exists, info, failure))
    return false;

  std::string error;

  if (request.verbose)
    err << "Creating disk image: " << image << std::endl;

  if (request.noFileSystem) {
    // A raw disk of zeros.
    diskimage::ImageOutput target;

    if (!target.open(image, /*overwrite=*/true, {}, error))
      return fail(failure, error);

    const std::vector<uint8_t> zeros(1u << 20);

    for (uint64_t left = sectors * image::SectorSize; left > 0;) {
      const size_t count = static_cast<size_t>(
          std::min<uint64_t>(left, zeros.size()));

      if (!target.write(zeros.data(), count))
        return fail(failure, target.isInterrupted()
                                 ? "interrupted"
                                 : "cannot write the disk image");

      left -= count;
    }

    if (!target.commit(error))
      return fail(failure, error);
  } else {
    diskimage::CreateRequest create;
    create.image = image;
    create.overwrite = true;
    create.volumeName = volumeName(request.volumeName);
    create.fileSystem = diskimage::APFS;
    create.sectors = sectors;
    // As on an image that Apple's tool formats.
    create.hasUid = create.hasGid = true;
    create.format.raw = true;

    if (!diskimage::create(create, error))
      return fail(failure, error == platform::getErrorMessage(ENOSPC)
                               ? systemMessage(ENOSPC)
                               : error);
  }

  printCreated(out, image, request.plist);
  return true;
#endif
}

} // namespace create

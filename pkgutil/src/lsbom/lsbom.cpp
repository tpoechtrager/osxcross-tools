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


#include "lsbom/lsbom.h"

#include <cstdio>

#include "common/base/macho/macho.h"
#include "common/base/platform/platform.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/cksum.h"
#include "common/formats/archive/bom-reader.h"
#include "common/formats/archive/file-source.h"

namespace lsbom {
namespace {

const char *const Usage =
    "Usage: lsbom [-h] [-s] [-f] [-d] [-l] [-b] [-c] [-m] [-x]\n"
    "    [--arch archVal] [-p parameters] bom ...\n"
    "\n"
    "    -h              print full usage\n"
    "    -s              print pathnames only\n"
    "    -f              list files\n"
    "    -d              list directories\n"
    "    -l              list symbolic links\n"
    "    -b              list block devices\n"
    "    -c              list character devices\n"
    "    -m              print modified times\n"
    "    -x              suppress modes for directories and symlinks\n"
    "    --arch archVal  print info for architecture archVal\n"
    "    -p parameters   print only some of the results, each at most once:\n"
    "        f  file name              F  file name with quotes\n"
    "        m  file mode              M  symbolic file mode\n"
    "        g  group id               G  group name\n"
    "        u  user id                U  user name\n"
    "        t  mod time               T  formatted mod time\n"
    "        s  file size              S  formatted size\n"
    "        c  32-bit checksum\n"
    "        /  user id/group id       ?  user name/group name\n";

enum Filter {
  FILES = 1,
  DIRECTORIES = 2,
  LINKS = 4,
  BLOCK_DEVICES = 8,
  CHARACTER_DEVICES = 16
};

const uint32_t ModeType = 0170000, BlockDevice = 060000,
               CharacterDevice = 020000;

struct Options {
  Options()
      : pathsOnly(false), times(false), noModes(false), hasFields(false),
        filter(0), hasArch(false), cpuType(0) {}

  bool pathsOnly; // -s
  bool times;     // -m
  bool noModes;   // -x
  bool hasFields; // -p
  std::string fields;
  unsigned filter; // of Filter; 0 for all
  bool hasArch;
  uint32_t cpuType;
};

bool parseArch(const std::string &name, uint32_t &cpuType) {
  uint32_t subtype;

  if (macho::parseArchName(name, cpuType, subtype))
    return true;

  // Other names that Apple's tool knows.
  cpuType = name == "m68k"    ? 6
            : name == "arm"   ? 12
            : name == "hppa"  ? 11
            : name == "m88k"  ? 13
            : name == "sparc" ? 14
            : name == "i860"  ? 15
                              : 0;
  return cpuType != 0;
}

// The names of the accounts of macOS; those of the host would be wrong.
const char *getUserName(uint32_t id) {
  return id == 0                                   ? "root"
         : id == 1                                 ? "daemon"
         : id == static_cast<uint32_t>(-2)         ? "nobody"
                                                   : "<unknown>";
}

const char *getGroupName(uint32_t id) {
  return id == 0                           ? "wheel"
         : id == 1                         ? "daemon"
         : id == 5                         ? "operator"
         : id == 20                        ? "staff"
         : id == 80                        ? "admin"
         : id == static_cast<uint32_t>(-2) ? "nobody"
                                           : "<unknown>";
}

// Apple's tool prints the numbers as signed ones.
std::string formatId(uint32_t id) {
  return std::to_string(static_cast<int32_t>(id));
}

std::string formatOctal(uint32_t value) {
  char text[16];
  std::snprintf(text, sizeof(text), "%o", value);
  return text;
}

std::string formatSymbolicMode(uint32_t mode) {
  static const char Types[] = "?pc?d?b?-?l?s???";
  std::string text(1, Types[(mode & ModeType) >> 12]);

  for (int shift = 6; shift >= 0; shift -= 3) {
    text += mode >> shift & 4 ? 'r' : '-';
    text += mode >> shift & 2 ? 'w' : '-';
    const bool execute = mode >> shift & 1;
    const bool special = mode & (shift == 6   ? 04000
                                 : shift == 3 ? 02000
                                              : 01000);
    const char letter = shift ? 's' : 't';
    text += special ? (execute ? letter : static_cast<char>(letter - 32))
                    : (execute ? 'x' : '-');
  }

  return text + ' ';
}

// As ctime(), without the line feed.
std::string formatTime(uint32_t seconds) {
  platform::LocalTime time;

  if (!platform::getLocalTime(seconds, time))
    return std::string();

  const util::CivilTime day = {time.year, time.month, time.day, 0, 0, 0};
  const int weekday =
      static_cast<int>((util::toSeconds(day) / 86400 + 4) % 7);
  char text[64];
  std::snprintf(text, sizeof(text), "%.3s %.3s %2d %02d:%02d:%02d %d",
                &"SunMonTueWedThuFriSat"[3 * weekday],
                &"JanFebMarAprMayJunJulAugSepOctNovDec"[3 * time.month - 3],
                time.day, time.hour, time.minute, time.second, time.year);
  return text;
}

std::string groupDigits(uint64_t value) {
  std::string text = std::to_string(value);

  for (size_t at = text.size(); at > 3; at -= 3)
    text.insert(at - 3, 1, ',');

  return text;
}

bool isListed(const Options &options, const archive::BomRecord &record) {
  if (!options.filter)
    return true;

  unsigned kind = 0;

  if (record.type == archive::BOM_FILE)
    kind = FILES;
  else if (record.type == archive::BOM_DIRECTORY)
    kind = DIRECTORIES;
  else if (record.type == archive::BOM_SYMLINK)
    kind = LINKS;
  else if ((record.mode & ModeType) == BlockDevice)
    kind = BLOCK_DEVICES;
  else if ((record.mode & ModeType) == CharacterDevice)
    kind = CHARACTER_DEVICES;

  return options.filter & kind;
}

void printEntry(const Options &options, const std::string &path,
                const archive::BomRecord &record, std::ostream &out) {
  if (!isListed(options, record))
    return;

  uint64_t size = record.size;
  uint32_t checksum = record.checksum;

  if (options.hasArch && !record.archs.empty()) {
    const archive::BomArch *found = nullptr;

    for (const archive::BomArch &arch : record.archs)
      if (arch.cputype == options.cpuType) {
        found = &arch;
        break;
      }

    if (!found)
      return;

    size = found->size;
    checksum = found->checksum;
  }

  // The checksum of a link is that of its target, not the stored one.
  if (record.type == archive::BOM_SYMLINK && !record.target.empty()) {
    util::PosixCksum sum;
    sum.update(reinterpret_cast<const uint8_t *>(record.target.data()),
               record.target.size());
    checksum = sum.finish();
  }

  const bool isFile = record.type == archive::BOM_FILE;
  const bool isLink = record.type == archive::BOM_SYMLINK;
  // Only files and links have a time and a checksum; -p s also prints the
  // size of a device.
  const bool sized = isFile || isLink;

  if (options.pathsOnly) {
    out << path << '\n';
    return;
  }

  if (options.hasFields) {
    bool first = true;

    for (const char field : options.fields) {
      std::string text;

      switch (field) {
      case 'f': text = path; break;
      case 'F': text = '"' + path + '"'; break;
      case 'm': text = formatOctal(record.mode); break;
      case 'M': text = formatSymbolicMode(record.mode); break;
      case 'g': text = formatId(record.gid); break;
      case 'G': text = getGroupName(record.gid); break;
      case 'u': text = formatId(record.uid); break;
      case 'U': text = getUserName(record.uid); break;
      case 't':
        if (sized)
          text = std::to_string(record.mtime);
        break;
      case 'T':
        if (sized)
          text = formatTime(record.mtime);
        break;
      case 's':
        if (record.type != archive::BOM_DIRECTORY)
          text = std::to_string(size);
        break;
      case 'S':
        // Apple's tool leaves out the separator of an empty one.
        if (!sized)
          continue;
        text = groupDigits(size);
        break;
      case 'c':
        if (sized)
          text = std::to_string(checksum);
        break;
      case '/':
        text = formatId(record.uid) + '/' + formatId(record.gid);
        break;
      default:
        text = std::string(getUserName(record.uid)) + '/' +
               getGroupName(record.gid);
        break;
      }

      if (!first)
        out << '\t';

      out << text;
      first = false;
    }

    out << '\n';
    return;
  }

  out << path;

  // A Bom with only paths has no mode.
  if (record.mode) {
    if (!options.noModes ||
        (record.type != archive::BOM_DIRECTORY && !isLink))
      out << '\t' << formatOctal(record.mode);

    out << '\t' << formatId(record.uid) << '/' << formatId(record.gid);

    if (sized)
      out << '\t' << size << '\t' << checksum;

    if (isLink)
      out << '\t' << record.target;
    else if (record.type == archive::BomDeviceType)
      out << '\t' << checksum;

    if (options.times && isFile)
      out << '\t' << formatTime(record.mtime);
  }

  out << '\n';
}

bool list(const Options &options, const std::string &file, std::ostream &out,
          std::ostream &err) {
  archive::FileSource source;
  std::string error;

  if (!source.open(platform::normalizePath(file), error)) {
    err << "lsbom: can't open " << error << "\n";
    return false;
  }

  archive::BomReader reader(source);

  if (!reader.open(error) ||
      !reader.walk(
          [&](const std::string &path, const archive::BomRecord &record) {
            printEntry(options, path, record, out);
          },
          error)) {
    err << "lsbom: " << file << ": " << error << "\n";
    return false;
  }

  return true;
}

// The letters of -p: each at most once, "f" and "F" count as one.
bool checkFields(const std::string &fields, std::ostream &err) {
  std::string seen;

  for (const char field : fields) {
    if (std::string("fFmMgGuUtTsSc/?").find(field) == std::string::npos) {
      err << "Unknown print option '" << field << "'\n";
      return false;
    }

    const char slot = field == 'F' ? 'f' : field;

    if (seen.find(slot) != std::string::npos) {
      err << "EACH OPTION CAN ONLY BE USED ONCE.\n";
      return false;
    }

    seen += slot;
  }

  return true;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err) {
  Options options;
  std::vector<std::string> files;
  bool onlyFiles = false;
  const auto usage = [&] {
    err << Usage;
    return 1;
  };

  // Options may follow the files.
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (onlyFiles || arg.size() < 2 || arg[0] != '-') {
      files.push_back(arg);
      continue;
    }

    if (arg == "--") {
      onlyFiles = true;
      continue;
    }

    if (arg == "--help")
      return usage();

    const size_t equals = arg.find('=');
    const std::string name = arg.substr(0, equals);

    if (name == "--arch" || name == "-arch") {
      std::string value;

      if (equals != std::string::npos)
        value = arg.substr(equals + 1);
      else if (i + 1 < args.size())
        value = args[++i];

      if (!parseArch(value, options.cpuType)) {
        err << "Unrecognized architecture " << value << "\n";
        return usage();
      }

      options.hasArch = true;
      continue;
    }

    // -p takes the rest of the argument or the next one.
    bool done = false;

    for (size_t at = 1; at < arg.size() && !done; ++at) {
      switch (arg[at]) {
      case 's': options.pathsOnly = true; break;
      case 'm': options.times = true; break;
      case 'x': options.noModes = true; break;
      case 'f': options.filter |= FILES; break;
      case 'd': options.filter |= DIRECTORIES; break;
      case 'l': options.filter |= LINKS; break;
      case 'b': options.filter |= BLOCK_DEVICES; break;
      case 'c': options.filter |= CHARACTER_DEVICES; break;
      case 'h': return usage();
      case 'p':
        if (at + 1 < arg.size())
          options.fields = arg.substr(at + 1);
        else if (i + 1 < args.size())
          options.fields = args[++i];
        else {
          err << "lsbom: option requires an argument -- p\n";
          return usage();
        }

        if (!checkFields(options.fields, err))
          return usage();

        options.hasFields = true;
        done = true;
        break;
      default:
        err << "lsbom: invalid option -- " << arg[at] << "\n";
        return usage();
      }
    }
  }

  if (files.empty())
    return usage();

  int status = 0;

  for (const std::string &file : files)
    if (!list(options, file, out, err))
      status = 1;

  return status;
}

} // namespace lsbom

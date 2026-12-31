/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#include "core/machine.h"
#include "debugger/gdb-stub.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>

namespace {

std::string xmlEscape(const std::string &s) {
  std::string r;

  for (char c : s) {
    r += c == '&'   ? "&amp;"
         : c == '<' ? "&lt;"
         : c == '>' ? "&gt;"
         : c == '"' ? "&quot;"
                    : std::string(1, c);
  }

  return r;
}

std::string absolute(const std::string &p) {
  char buf[PATH_MAX];

  return realpath(p.c_str(), buf) ? std::string(buf) : p;
}

} // namespace

// The dylibs, for GDB (LLDB takes jGetLoadedDynamicLibrariesInfos). GDB 18
// relocates a Mach-O file by <segment address>, which it takes as the address
// of the lowest allocated section (__TEXT,__text); <section> would need one
// address per allocated section. LLDB, if it asks, reads <section address> as
// that of the mach header.
std::string GdbStub::librariesXml() {
  std::string x = "<library-list>\n";
  std::string prog = absolute(m.options().program);

  for (auto &l : imageList()) {
    if (absolute(l.first) == prog) // GDB has the program already
      continue;

    x += "<library name=\"" + xmlEscape(absolute(l.first)) + "\">" +
         (lldb ? fmt("<section address=\"0x%llx\"/>",
                     (unsigned long long)l.second)
               : fmt("<segment address=\"0x%llx\"/>",
                     (unsigned long long)firstSection(l.second))) +
         "</library>\n";
  }

  return x + "</library-list>\n";
}

// The image list of LLDB's macOS dynamic loader
// (jGetLoadedDynamicLibrariesInfos, as debugserver answers it): the mach header
// and the segments, read from guest memory as the image was mapped. ONLY: the
// mach headers to report (empty: all).
std::string GdbStub::imagesJson(const std::vector<uint64_t> &only) {
  std::string j = "{\"images\":[";
  bool first = true;

  for (auto &l : imageList()) {
    uint64_t at = l.second;

    if (!only.empty() && std::find(only.begin(), only.end(), at) == only.end())
      continue;

    uint32_t h[8] = {0};

    if (!m.mem().read(at, h, sizeof h) ||
        (h[0] != 0xfeedfacf && h[0] != 0xfeedface)) {
      continue;
    }

    bool wide = h[0] == 0xfeedfacf;
    std::vector<uint8_t> cmds(h[5]);

    if (!m.mem().read(at + (wide ? 32 : 28), cmds.data(), cmds.size()))
      continue;

    std::string segs, uuid = "00000000-0000-0000-0000-000000000000";

    for (size_t off = 0, k = 0; k < h[4] && off + 8 <= cmds.size(); k++) {
      uint32_t cmd, size;
      memcpy(&cmd, &cmds[off], 4);
      memcpy(&size, &cmds[off + 4], 4);

      if (size < 8 || off + size > cmds.size())
        break;

      const uint8_t *c = &cmds[off];

      if (cmd == 0x1b && size >= 24) { // LC_UUID
        const uint8_t *u = c + 8;
        uuid = fmt("%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%"
                   "02X%02X%02X",
                   u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9],
                   u[10], u[11], u[12], u[13], u[14], u[15]);
      } else if ((cmd == 0x19 && size >= 72) || (cmd == 0x1 && size >= 56)) {
        // LC_SEGMENT_64, LC_SEGMENT
        uint64_t v[4];
        uint32_t maxprot;
        char name[17] = {0};
        memcpy(name, c + 8, 16);

        if (cmd == 0x19) {
          memcpy(v, c + 24, 32);
          memcpy(&maxprot, c + 56, 4);
        } else {
          for (int i = 0; i < 4; i++) {
            uint32_t x;
            memcpy(&x, c + 24 + 4 * i, 4);
            v[i] = x;
          }

          memcpy(&maxprot, c + 40, 4);
        }

        // LLDB never reads inside __PAGEZERO, but macho-run keeps the stacks
        // and part of the heap below 4 GB, inside the __PAGEZERO of a 64-bit
        // program: report only the part that stays unmapped.
        if (!strcmp(name, "__PAGEZERO") && v[0] + v[1] > HeapBase)
          v[1] = v[0] < HeapBase ? HeapBase - v[0] : 0;

        segs += fmt("%s{\"name\":\"%s\",\"vmaddr\":%llu,\"vmsize\":%llu,"
                    "\"fileoff\":%llu,\"filesize\":%llu,"
                    "\"maxprot\":%u}",
                    segs.empty() ? "" : ",", name, (unsigned long long)v[0],
                    (unsigned long long)v[1], (unsigned long long)v[2],
                    (unsigned long long)v[3], maxprot);
      }

      off += size;
    }

    std::string path;

    for (char ch : absolute(l.first)) {
      path +=
          ch == '"' || ch == '\\' ? std::string("\\") + ch : std::string(1, ch);
    }

    j += fmt("%s{\"load_address\":%llu,\"mod_date\":0,\"pathname\":\"%s\","
             "\"uuid\":\"%s\",\"mach_header\":{"
             "\"magic\":%u,\"cputype\":%u,\"cpusubtype\":%u,\"filetype\":%u,"
             "\"flags\":%u,\"ncmds\":%u,"
             "\"sizeofcmds\":%u},\"segments\":[%s]}",
             first ? "" : ",", (unsigned long long)at, path.c_str(),
             uuid.c_str(), h[0], h[1], h[2], h[3], h[6], h[4], h[5],
             segs.c_str());
    first = false;
  }

  return j + "]}";
}

std::vector<std::pair<std::string, uint64_t>> GdbStub::imageList() {
  std::vector<std::pair<std::string, uint64_t>> list;

  if (m.dynLoader()) {
    for (Image *img : m.dynLoader()->imageList())
      if (img->loaded)
        list.push_back({img->path, img->base + img->slide});
  }

  if (!m.programInfo().libPath.empty())
    list.push_back({m.programInfo().libPath, m.programInfo().libHeader});

  return list;
}

// The address of the first section of the image whose mach header is at HEADER
// (__TEXT,__text), as loaded.
uint64_t GdbStub::firstSection(uint64_t header) {
  uint32_t h[8] = {0};

  if (!m.mem().read(header, h, sizeof h) ||
      (h[0] != 0xfeedfacf && h[0] != 0xfeedface)) {
    return header;
  }

  bool wide = h[0] == 0xfeedfacf;
  std::vector<uint8_t> cmds(h[5]);

  if (!m.mem().read(header + (wide ? 32 : 28), cmds.data(), cmds.size()))
    return header;

  uint64_t textVm = 0, first = 0;
  bool haveText = false, haveFirst = false;

  for (size_t off = 0, k = 0; k < h[4] && off + 8 <= cmds.size(); k++) {
    uint32_t cmd, size;
    memcpy(&cmd, &cmds[off], 4);
    memcpy(&size, &cmds[off + 4], 4);

    if (size < 8 || off + size > cmds.size())
      break;

    if ((cmd == 0x19 && size >= 72) || (cmd == 0x1 && size >= 56)) {
      const uint8_t *c = &cmds[off];
      uint64_t vm = 0, sect = 0;
      uint32_t nsects = 0;

      if (cmd == 0x19) {
        memcpy(&vm, c + 24, 8);
        memcpy(&nsects, c + 64, 4);

        if (nsects && size >= 72 + 80)
          memcpy(&sect, c + 72 + 32, 8);
      } else {
        uint32_t v32 = 0, s32 = 0;
        memcpy(&v32, c + 24, 4);
        memcpy(&nsects, c + 48, 4);

        if (nsects && size >= 56 + 68)
          memcpy(&s32, c + 56 + 32, 4);

        vm = v32;
        sect = s32;
      }

      if (!strncmp((const char *)c + 8, "__TEXT", 16)) {
        textVm = vm;
        haveText = true;
      }

      if (nsects && !haveFirst) {
        first = sect;
        haveFirst = true;
      }
    }

    off += size;
  }

  return haveText && haveFirst ? header + (first - textVm) : header;
}

uint64_t GdbStub::imagesSignature() {
  uint64_t s = 1;

  if (m.dynLoader())
    for (Image *img : m.dynLoader()->imageList())
      s = s * 1000003 + (img->loaded ? img->base + img->slide : 0);

  return s;
}

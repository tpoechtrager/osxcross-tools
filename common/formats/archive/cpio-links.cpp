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

#include "common/formats/archive/cpio-links.h"

namespace archive {

CpioLinks::CpioLinks(size_t maxGroups, size_t maxNames)
    : maxGroups(maxGroups), maxNames(maxNames), nameCount(0) {}

bool CpioLinks::note(const CpioEntry &entry, bool wanted,
                     std::string &error) {
  if (!entry.isRegular() || entry.nlink < 2)
    return true;

  const std::pair<uint64_t, uint64_t> key(entry.dev, entry.ino);
  std::map<std::pair<uint64_t, uint64_t>, Group>::iterator it =
      pending.find(key);

  if (it == pending.end()) {
    if (pending.size() >= maxGroups) {
      error = "the cpio archive has more hard-linked files than this program "
              "handles";
      return false;
    }

    it = pending.insert(std::make_pair(key, Group())).first;
  }

  Group &group = it->second;

  if (entry.size != 0) {
    if (group.carriers++ == 0) {
      group.carrier = entry.headerOffset;
      group.size = entry.size;
    }

    return true;
  }

  if (!wanted)
    return true;

  if (nameCount >= maxNames) {
    error = "the cpio archive has more hard links without data than this "
            "program handles";
    return false;
  }

  nameCount++;
  group.members.push_back(entry.headerOffset);
  group.names.push_back(entry.name);
  group.modes.push_back(entry.mode);
  group.mtimes.push_back(entry.mtime);
  return true;
}

bool CpioLinks::finish(std::string &error) {
  found.clear();
  carriers.clear();
  deferred.clear();

  for (std::map<std::pair<uint64_t, uint64_t>, Group>::iterator it =
           pending.begin();
       it != pending.end(); ++it) {
    Group &group = it->second;

    // Without data in any link the links are empty files.
    if (group.members.empty() || group.carriers == 0)
      continue;

    if (group.carriers > 1) {
      error = group.names[0] +
              " is a hard link without data, but other links of its file have "
              "data and it is not known which";
      return false;
    }

    CpioLinkGroup result;
    result.carrier = group.carrier;
    result.size = group.size;
    result.members.swap(group.members);
    result.names.swap(group.names);
    result.modes.swap(group.modes);
    result.mtimes.swap(group.mtimes);
    found.push_back(std::move(result));
  }

  pending.clear();

  for (size_t i = 0; i < found.size(); i++) {
    carriers[found[i].carrier] = i;

    for (uint64_t member : found[i].members)
      deferred[member] = i;
  }

  return true;
}

CpioLinkAction CpioLinks::action(const CpioEntry &entry, bool wanted) const {
  CpioLinkAction result;
  result.readData = wanted;
  result.writeHere = wanted;

  if (!entry.isRegular() || entry.nlink < 2)
    return result;

  std::unordered_map<uint64_t, size_t>::const_iterator carrier =
      carriers.find(entry.headerOffset);

  if (carrier != carriers.end()) {
    result.readData = true;
    result.others = &found[carrier->second].names;
    result.group = &found[carrier->second];
    return result;
  }

  if (deferred.find(entry.headerOffset) != deferred.end()) {
    result.readData = false;
    result.writeHere = false;
    result.defer = true;
  }

  return result;
}

bool CpioLinks::getDeferredSize(const CpioEntry &entry,
                                uint64_t &size) const {
  std::unordered_map<uint64_t, size_t>::const_iterator it =
      deferred.find(entry.headerOffset);

  if (it == deferred.end())
    return false;

  size = found[it->second].size;
  return true;
}

bool CpioLinks::getDeferredCarrier(const CpioEntry &entry,
                                   uint64_t &carrier) const {
  std::unordered_map<uint64_t, size_t>::const_iterator it =
      deferred.find(entry.headerOffset);

  if (it == deferred.end())
    return false;

  carrier = found[it->second].carrier;
  return true;
}

} // namespace archive

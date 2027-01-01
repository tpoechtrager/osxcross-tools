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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/walk.h"

#include <map>
#include <memory>

namespace uikit {

Note &getNote(const document::Node &node, nib::Builder &builder) {
  if (!builder.findNote(node))
    builder.setNote(node, std::unique_ptr<nib::Note>(new Note()));
  return const_cast<Note &>(static_cast<const Note &>(*builder.findNote(node)));
}

bool isUnlisted(const document::Node &node, const nib::Builder &builder) {
  const nib::Note *note = builder.findNote(node);
  return note && static_cast<const Note *>(note)->unlisted;
}

namespace {

// The list for 'topLevel', and in 'referrers' for each of its objects the one
// that the walk got to it through.
std::vector<resources::Object *>
walk(const std::vector<resources::Object *> &topLevel,
     const nib::Builder &builder,
     std::map<const resources::Object *, const resources::Object *>
         &referrers) {
  std::map<const resources::Object *, const Note *> notes;
  for (const document::Node *node : builder.getNodes())
    if (const nib::Note *note = builder.findNote(*node))
      notes[builder.findObject(*node)] = static_cast<const Note *>(note);

  std::vector<resources::Object *> queue;
  const auto add = [&](resources::Object *object,
                       const resources::Object *referrer) {
    const auto at = notes.find(object);
    if (at != notes.end() && at->second->listedAs)
      object = at->second->listedAs;
    const auto found = notes.find(object);
    if (found != notes.end() && found->second->unlisted)
      return;
    if (referrers.emplace(object, referrer).second)
      queue.push_back(object);
  };
  for (resources::Object *object : topLevel)
    add(object, nullptr);
  for (size_t i = 0; i < queue.size(); ++i) {
    const auto at = notes.find(queue[i]);
    if (at != notes.end())
      for (resources::Object *reference : at->second->references)
        add(reference, queue[i]);
  }
  return queue;
}

} // unnamed namespace

std::map<const resources::Object *, const resources::Object *>
findReferrers(const std::vector<resources::Object *> &topLevel,
              const nib::Builder &builder) {
  std::map<const resources::Object *, const resources::Object *> referrers;
  walk(topLevel, builder, referrers);
  return referrers;
}

std::vector<resources::Object *>
listObjects(const std::vector<resources::Object *> &topLevel,
            const nib::Builder &builder) {
  std::map<const resources::Object *, const resources::Object *> referrers;
  return walk(topLevel, builder, referrers);
}

} // namespace uikit

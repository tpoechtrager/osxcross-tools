/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "settings/plist.h"

namespace settings {

void expandPropertyList(plist::Value &value, const Table &table,
                        bool expandKeys) {
  if (value.type == plist::Value::STRING)
    value.string = table.expand(value.string);

  if (expandKeys) {
    for (std::string &key : value.keys)
      key = table.expand(key);
  }

  for (plist::Value &member : value.values)
    expandPropertyList(member, table, expandKeys);
}

} // namespace settings

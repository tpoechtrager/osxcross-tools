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

#include "program/program.h"

#include "program/compile.h"
#include "program/messages.h"
#include "program/options.h"

namespace program {

int run(const std::vector<std::string> &args, std::istream &,
        std::ostream &out, std::ostream &) {
  if (args.empty())
    return 0;

  Options options;
  Messages messages;
  std::string error;
  if (!parseOptions(args, options, error)) {
    messages.addError(std::string(), error);
  } else if (options.version) {
    if (options.inputs.empty() && options.compile.empty()) {
      out << formatVersion(options.format);
      return 0;
    }
    messages.addError(std::string(), "--version cannot be used with inputs.");
  } else if (options.inputs.empty()) {
    messages.addError(std::string(),
                      "Not enough arguments provided; where is the input "
                      "document to operate on?");
  } else if (!options.link.empty()) {
    linkStoryboards(options, messages);
  } else {
    compileDocument(options, messages);
  }

  if (messages.failed())
    removeProducts(options);
  messages.print(options, out);
  return messages.failed() ? 1 : 0;
}

} // namespace program

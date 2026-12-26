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
 *  exception for OpenSSL; see productsign/COPYING.                    *
 ***********************************************************************/

#ifndef PRODUCTSIGN_PROGRAM_OPTIONS_H
#define PRODUCTSIGN_PROGRAM_OPTIONS_H

// The command line of productsign:
//
//   productsign [options] --sign <identity> <input> <output>
//
// Options and their abbreviations are read as getopt_long() does, as Apple's
// productsign does.

#include <string>
#include <vector>

namespace program {

struct Options {
  Options() : version(false), timestamp(true) {}

  // --version; the arguments after it are not read.
  bool version;
  std::string identity;
  std::vector<std::string> keychains;
  // The names of certificates to add to the chain (--cert).
  std::vector<std::string> certificates;
  // --timestamp (also the default) and --timestamp=none.
  bool timestamp;
  // The URL of --timestamp=<url>, an extension; else empty.
  std::string timestampURL;
  std::string input;
  std::string output;
};

// The usage line, with the line feeds that Apple's productsign writes.
extern const char *const Usage;

// Reads the arguments after the program name. False, with the message of
// Apple's productsign without its "productsign: " prefix in 'error' (empty
// if only the usage is to be shown).
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // PRODUCTSIGN_PROGRAM_OPTIONS_H

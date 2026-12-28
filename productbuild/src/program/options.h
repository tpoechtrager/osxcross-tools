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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#ifndef PRODUCTBUILD_PROGRAM_OPTIONS_H
#define PRODUCTBUILD_PROGRAM_OPTIONS_H

// The command line of productbuild:
//
//   productbuild [options] --package <package> [<location>] ... <product>
//   productbuild [options] --component <bundle> [<location>] ... <product>
//   productbuild [options] --root <directory> [<location>] ... <product>
//   productbuild [options] --content <directory> ... <product>
//   productbuild [options] --distribution <file> <product>
//   productbuild --synthesize [options] --package <package> ...
//                <distribution>
//
// Options are read as getopt_long() does. Of an option that is given twice,
// the last one counts, except --package, --component, --content, --root,
// --package-path, --keychain and --cert.

#include <string>
#include <vector>

#include "common/formats/package/signing.h"

namespace program {

// What goes into the product: a package, or a bundle or folder that is packed.
struct Input {
  enum Kind { PACKAGE, COMPONENT, CONTENT, ROOT };

  Input() : kind(PACKAGE) {}

  Kind kind;
  std::string path;
  std::string location; // where to install it; empty: not given
};

struct Options {
  Options()
      : version(false), synthesize(false), largePayload(false), quiet(false),
        sign(false) {}

  bool version; // --version alone: of this program
  bool synthesize;
  bool largePayload; // --large-payload, for what is packed here
  std::vector<Input> inputs;    // in the order of the command line
  std::string componentCompression; // empty without the option
  std::string requirements;   // --product; empty without it
  std::string distribution;   // --distribution; empty without it
  std::vector<std::string> packagePaths; // --package-path, in order
  std::string resources;      // --resources; empty without it
  std::string scripts;        // --scripts; empty without it
  std::string identifier;     // of the product; empty without --identifier
  std::string productVersion; // empty without --version
  std::string ui;             // empty without --ui
  bool quiet;
  bool sign; // --sign
  // What --sign, --keychain, --cert and --timestamp ask for.
  package::SigningRequest signing;
  std::string output;
};

extern const char *const Usage;

// Reads the arguments after the program name. False with the message, without
// the "productbuild: " prefix, in 'error' (empty if only the usage is to be
// shown). 'usage' says whether the usage follows the message.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error, bool &usage);

} // namespace program

#endif // PRODUCTBUILD_PROGRAM_OPTIONS_H

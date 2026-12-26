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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "program/help.h"

namespace program {

namespace {

const char *const Overview =
    "Checks software for macOS for what Apple's notary service is known to\n"
    "refuse, and submits software to the service. It works without a Mac.\n"
    "\n"
    "Commands:\n"
    "  check       examine programs, apps and directories on this computer\n"
    "              (extension)\n"
    "  submit      send software to Apple's notary service\n"
    "  wait        wait until a submission is processed\n"
    "  info        show the status of a submission\n"
    "  log         get Apple's log of a submission\n"
    "  history     list the last submissions of the team\n"
    "\n"
    "Only 'check' works without a network and an account with Apple.\n"
    "'notarytool help <command>' shows the options.\n";

const char *const Untested =
    "\n"
    "The commands that contact Apple follow Apple's documentation. They were\n"
    "tested with a server of our own, but not with Apple's service.\n";

const char *const CheckText =
    "Checks programs, apps and directories for what Apple's notary service\n"
    "is known to refuse. It works without a Mac, an Apple account and a\n"
    "network, and sends nothing to Apple.\n"
    "\n"
    "  --json      print the result as JSON\n"
    "  --strict    count warnings as errors\n"
    "\n"
    "Exit status: 0 no known problem, 1 errors, 2 wrong arguments or files\n"
    "that cannot be read.\n";

const char *const ServiceOptionsText =
    "  -k, --key <file>       private key of App Store Connect (.p8)\n"
    "  -d, --key-id <id>      identifier of the key\n"
    "  -i, --issuer <uuid>    identifier of the issuer, only for the key of a\n"
    "                         team\n"
    "  -f, --output-format <format>\n"
    "                         normal (default), json or plist\n"
    "  --no-progress          print only the result\n"
    "  -v, --verbose          print the requests, without keys and tokens\n"
    "\n"
    "Without --key, --key-id and --issuer, the key comes from the variables\n"
    "OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE, OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID "
    "and\n"
    "OSXCROSS_TOOLS_NOTARYTOOL_ISSUER. An Apple ID with a password and\n"
    "keychain profiles are not supported.\n"
    "\n"
    "Exit status: 0, 1 after an error, 64 for wrong arguments.\n";

struct HelpText {
  const char *command;
  const char *usage;
  const char *text;
};

const HelpText HelpTexts[] = {
    {"check", "check [--json] [--strict] <path>...", CheckText},
    {"submit", "submit [<options>] <file>",
     "Sends a ZIP archive, a disk image or a signed installer package to\n"
     "Apple's notary service. Only the format of the file is checked before.\n"
     "Run 'notarytool check' on the software in it.\n"
     "\n"
     "  --wait                 wait until the submission is processed; the\n"
     "                         exit status is 0 only if it was accepted\n"
     "  --timeout <number>[s|m|h]\n"
     "                         with --wait: stop waiting after this time\n"
     "  --webhook <url>        Apple calls this address when it is ready\n"
     "  --no-s3-acceleration   upload to the usual address of the storage\n"
     "  --no-check, --force    do not check the format of the file\n"},
    {"wait", "wait [<options>] <submission-id>",
     "Waits until Apple has processed a submission, and shows the result.\n"
     "The exit status is 0 only if the submission was accepted.\n"
     "\n"
     "  --timeout <number>[s|m|h]\n"
     "                         stop waiting after this time; Apple goes on\n"
     "                         with the submission\n"},
    {"info", "info [<options>] <submission-id>",
     "Shows the name, the date and the status of a submission.\n"
     "\n"},
    {"log", "log [<options>] <submission-id> [<file>]",
     "Prints Apple's log of a submission, or writes it to the file. The log\n"
     "is JSON and has the reasons if the submission was not accepted.\n"
     "\n"},
    {"history", "history [<options>]",
     "Lists the last 100 submissions of the team.\n"
     "\n"},
};

} // unnamed namespace

void printUsage(const std::string &command, std::ostream &out) {
  const char *prefix = "usage: ";

  for (const HelpText &help : HelpTexts) {
    if (!command.empty() && command != help.command)
      continue;

    out << prefix << "notarytool " << help.usage << "\n";
    prefix = "       ";
  }

  if (command.empty())
    out << prefix << "notarytool help [<command>] | --version\n";
}

void printHelp(const std::string &command, std::ostream &out) {
  printUsage(command, out);
  out << "\n";

  if (command.empty()) {
    out << Overview << Untested;
    return;
  }

  for (const HelpText &help : HelpTexts) {
    if (command == help.command)
      out << help.text;
  }

  if (command != "check")
    out << ServiceOptionsText << Untested;
}

} // namespace program

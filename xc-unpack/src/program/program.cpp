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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "program/program.h"

#include <cstdio>

#include "common/formats/archive/file-source.h"
#include "handler/handler.h"
#include "program/options.h"

namespace program {

namespace {

void printChecks(io::Output &output, bool toOutput) {
  std::string checked, notChecked;

  for (const std::string &item : output.checkedList())
    checked += (checked.empty() ? "" : "; ") + item;

  for (const std::string &item : output.notCheckedList())
    notChecked += (notChecked.empty() ? "" : "; ") + item;

  if (toOutput) {
    output.print("checked: %s\n",
                 checked.empty() ? "nothing" : checked.c_str());
    output.print("not checked: %s\n",
                 notChecked.empty() ? "nothing" : notChecked.c_str());
  } else {
    output.printError("checked: %s\n",
                      checked.empty() ? "nothing" : checked.c_str());
    output.printError("not checked: %s\n",
                      notChecked.empty() ? "nothing" : notChecked.c_str());
  }
}

} // unnamed namespace

int run(const std::vector<std::string> &args, io::Output &output) {
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    output.printError("xc-unpack: %s\n%s", error.c_str(), usage().c_str());
    return handler::FAILED;
  }

  if (options.help) {
    output.print("%s", usage().c_str());
    return handler::OK;
  }

#ifdef _WIN32
  if (options.command == "x") {
    output.printError("xc-unpack: x is not supported on Windows\n");
    return handler::UNSUPPORTED;
  }
#endif

  archive::FileSource file;

  if (!file.open(options.file, error)) {
    output.printError("xc-unpack: %s: %s\n", options.file.c_str(),
                     error.c_str());
    return handler::FAILED;
  }

  const detect::Format format =
      options.forced ? options.format : detect::detectFormat(file);

  if (format == detect::UNKNOWN_FORMAT) {
    output.printError("xc-unpack: %s: unknown format (use --format to name "
                      "one)\n",
                      options.file.c_str());
    return handler::UNKNOWN;
  }

  std::unique_ptr<handler::Handler> handler = handler::createHandler(format);
  handler::Context context(file, options.request, output);
  handler::Status status = handler::FAILED;
  const std::string &command = options.command;

  if (command == "info")
    status = handler->info(context);
  else if (command == "ls")
    status = handler->list(context);
  else if (command == "cat")
    status = handler->cat(context);
  else if (command == "dump")
    status = handler->dump(context);
  else if (command == "bench")
    status = handler->bench(context);
  else if (command == "x")
    status = handler->extract(context);
  else
    status = handler->rsrc(context);

  if (status == handler::FAILED || status == handler::PARTIAL) {
    // A failed command is a recognized format that cannot be read.
    if (status == handler::FAILED && command == "x" &&
        !context.error.empty())
      output.printError("xc-unpack: %s: cannot extract: %s\n",
                        options.file.c_str(), context.error.c_str());
    else if (status == handler::FAILED && !context.error.empty())
      output.printError("xc-unpack: %s: recognized as %s but cannot be read: "
                        "%s\n",
                        options.file.c_str(), detect::formatTitle(format),
                        context.error.c_str());
    else if (status == handler::PARTIAL)
      output.printError("xc-unpack: %s: the content of some entries could "
                        "not be read (marked ERROR)\n",
                        options.file.c_str());
  } else if (status != handler::OK && !context.error.empty()) {
    output.printError("xc-unpack: %s: %s\n", options.file.c_str(),
                      context.error.c_str());
  }

  if (options.verbose && !context.summary.empty())
    output.printError("%s\n", context.summary.c_str());

  if (command == "info" && status == handler::OK)
    printChecks(output, true);
  else if (options.verbose && status != handler::UNSUPPORTED)
    printChecks(output, false);

  return status;
}

int run(const std::vector<std::string> &args) {
  io::StdioSink out(stdout);
  io::StdioSink err(stderr);
  io::Output output(out, err);
  const int status = run(args, output);

  if (fflush(stdout) != 0 && status == handler::OK) {
    fprintf(stderr, "xc-unpack: cannot write the output\n");
    return handler::FAILED;
  }

  return status;
}

} // namespace program

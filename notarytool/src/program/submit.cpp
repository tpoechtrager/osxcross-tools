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

#include "program/submit.h"

#include <cerrno>
#include <cstdio>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/base/util/text.h"
#include "program/message.h"
#include "program/submission-file.h"
#include "program/wait.h"
#include "service/upload.h"

namespace program {

namespace {

// So that a script does not submit the file again without a look.
constexpr int UnknownResultStatus = 2;

// The line that shows how much was sent, on a terminal.
class ProgressLine {
public:
  ProgressLine(uint64_t total, std::ostream *out) : total(total), out(out) {}

  void show(uint64_t sent) {
    const int thousandths = static_cast<int>(
        static_cast<double>(sent) / static_cast<double>(total) * 1000);

    if (!out || thousandths == last)
      return;

    char percent[16];
    snprintf(percent, sizeof(percent), "%d.%d", thousandths / 10,
             thousandths % 10);
    // The line before may have been longer.
    *out << "\rUpload progress: " << percent << "% ("
         << util::formatBytes(sent) << " of " << util::formatBytes(total)
         << ")   " << std::flush;
    last = thousandths;
  }

  void finish() {
    if (out && last >= 0)
      *out << std::endl;
  }

private:
  const uint64_t total;
  std::ostream *const out;
  int last = -1;
};

bool openFile(const std::string &path, bool check, platform::FileReader &file,
              std::string &error) {
  if (util::isDirectory(path)) {
    error = "is a directory. Put an app into a ZIP archive, a disk image or a "
            "package";
    return false;
  }

  if (!util::isRegularFile(path) || !file.open(path)) {
    error = util::pathExists(path) ? "cannot be read"
                                   : platform::getErrorMessage(ENOENT);
    return false;
  }

  if (!file.getSize()) {
    error = "is empty";
    return false;
  }

  if (file.getSize() > service::MaxUploadSize) {
    error = "is larger than 5 GiB, which this program cannot upload";
    return false;
  }

  return !check || checkSubmissionFormat(file, error);
}

} // unnamed namespace

int runSubmit(const Session &session) {
  const Options &options = session.options;
  const std::string path = platform::normalizePath(options.operands[0]);
  const std::string shownPath = util::escape(path);
  const std::string name = util::getBaseName(path);
  platform::FileReader file;
  std::string error;

  if (!util::isUTF8(name))
    return session.fail(shownPath + ": the name is not UTF-8");

  if (!openFile(path, options.checksFile, file, error))
    return session.fail(shownPath + ": " + error);

  if (options.checksFile)
    session.err << "notarytool: note: only the format of the file was "
                   "checked. Run 'notarytool check' on the software in it "
                   "before\n";

  if (options.timeoutSeconds && !options.wait)
    session.err << "notarytool: warning: --timeout has no effect without "
                   "--wait\n";

  if (session.showsProgress())
    session.out << "Conducting pre-submission checks for "
                << util::escape(name)
                << " and initiating connection to the Apple notary service..."
                << std::endl;

  service::FileState state;

  if (!service::hashFile(file, state, error))
    return session.fail(shownPath + ": " + error);

  service::UploadTicket ticket;
  service::Failure failure;

  if (!session.client.createSubmission(name, state.hash, options.webhook,
                                       ticket, failure))
    return session.fail(failure.text);

  if (session.showsProgress()) {
    printMessage({"Submission ID received", {{"id", ticket.id}}}, NORMAL,
                 session.out);
    session.out << std::flush;
  }

  ProgressLine progress(file.getSize(),
                        session.showsProgress() && session.isTerminal
                            ? &session.out
                            : nullptr);
  const bool uploaded = service::upload(
      file, state, ticket, options.accelerates, session.clock, session.log,
      [&](uint64_t sent) { progress.show(sent); }, failure);
  progress.finish();

  if (!uploaded && failure.mayHaveWorked) {
    session.fail(failure.text + ". Apple may have got the software of the "
                 "submission " + ticket.id + " in spite of that. Look at it "
                 "with 'notarytool info " + ticket.id + "' before you submit "
                 "the file again");
    return UnknownResultStatus;
  }

  if (!uploaded)
    return session.fail(failure.text + ". The submission " + ticket.id +
                        " has no software and cannot be used again");

  if (options.format == NORMAL || !options.wait) {
    printMessage({"Successfully uploaded file",
                  {{"id", ticket.id}, {"path", util::getRealPath(path)}}},
                 options.format, session.out);
    session.out << std::flush;
  }

  return options.wait ? waitAndPrint(session, ticket.id) : 0;
}

} // namespace program

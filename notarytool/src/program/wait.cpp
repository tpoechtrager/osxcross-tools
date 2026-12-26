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

#include "program/wait.h"

#include "common/base/util/text.h"
#include "program/message.h"
#include "service/waiting.h"

namespace program {

int waitAndPrint(const Session &session, const std::string &id) {
  const Options &options = session.options;

  if (session.showsProgress())
    session.out << "Waiting for processing to complete." << std::endl;

  service::Submission submission;
  service::Failure failure;
  const service::WaitResult result = service::waitForSubmission(
      session.client, session.clock, id, options.timeoutSeconds,
      [&](const std::string &status) {
        if (session.showsProgress())
          session.out << "Current status: " << util::escape(status)
                      << std::endl;
      },
      submission, failure);

  if (result == service::WAIT_FAILED)
    return session.fail(failure.text + ". Apple may still process the "
                        "submission, see 'notarytool info " + id + "'");

  const std::string text =
      result == service::WAIT_FINISHED
          ? "Processing complete"
          : "Timeout of " + std::to_string(options.timeoutSeconds) +
                " second(s) was reached before processing completed.";
  printMessage({text, {{"id", submission.id}, {"status", submission.status}}},
               options.format, session.out);

  if (result == service::WAIT_TIMEOUT)
    return 1;

  if (submission.status == "Accepted")
    return 0;

  return session.fail("Apple did not accept the submission. See the reasons "
                      "with 'notarytool log " + id + "'");
}

} // namespace program

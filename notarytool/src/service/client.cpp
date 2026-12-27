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

#include "service/client.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/text.h"
#include "service/exchange.h"

namespace service {

namespace {

const char *const Host = "appstoreconnect.apple.com";
const char *const SubmissionsPath = "/notary/v2/submissions";
const char *const LogsSuffix = "/logs";
constexpr int TimeoutSeconds = 60;
constexpr int Attempts = 3;
// A command does not wait longer than this for another attempt.
constexpr int MaxDelay = 30;
constexpr size_t MaxRequestIDSize = 64;
constexpr size_t MinSecretSize = 16;

// Whether the text can be a part of the credentials that S3 takes. The
// shortest one, the identifier of the key, has at least 16 characters. A text
// of a few letters would be hidden everywhere in the messages.
bool isCredential(const std::string &text) {
  return text.size() >= MinSecretSize &&
         std::all_of(text.begin(), text.end(),
                     [](char c) { return c > 0x20 && c < 0x7f; });
}

// Reads an element of "data". Its texts are printed as they are, so that none
// may repeat a secret of the requests.
bool readSubmission(const json::Value &data, const Log &log,
                    Submission &submission) {
  const json::Value &attributes = data["attributes"];
  submission.id = data["id"].string;
  submission.name = attributes["name"].string;
  submission.createdDate = attributes["createdDate"].string;
  submission.status = attributes["status"].string;
  return isUUID(submission.id) && attributes["status"].isString() &&
         !log.hasSecret(submission.name) &&
         !log.hasSecret(submission.createdDate) &&
         !log.hasSecret(submission.status);
}

bool setInvalidAnswer(Failure &failure) {
  failure = Failure();
  failure.text = std::string(Host) +
                 ": the answer does not have the documented form";
  return false;
}

// Reads the answer to the question for one submission.
bool readSubmission(const json::Value &answer, const std::string &id,
                    const Log &log, Submission &submission,
                    Failure &failure) {
  return (readSubmission(answer["data"], log, submission) &&
          util::asciiLower(submission.id) == util::asciiLower(id)) ||
         setInvalidAnswer(failure);
}

// The word after "Request ID: ", which Apple's support may ask for.
std::string findRequestID(const std::string &text) {
  static const char Label[] = "Request ID: ";
  const size_t label = text.find(Label);

  if (label == std::string::npos)
    return std::string();

  const size_t start = label + strlen(Label);
  const std::string id = text.substr(start, text.find(' ', start) - start);

  // Nothing longer, so that no part of a secret gets past Log::clean().
  return id.size() > MaxRequestIDSize ? std::string() : Label + id;
}

// Whether a text that is not valid JSON has a part of it, such as an answer
// that was cut. Its members may be secrets that nobody has registered.
bool hasPartOfJSON(const std::string &text) {
  return text.find_first_of("{[\"") == 0 ||
         text.find("\":") != std::string::npos ||
         text.find("\" :") != std::string::npos;
}

// A body that is not JSON, as one line. Nothing for HTML, which is a page for
// a browser, and for damaged JSON.
std::string readPlainText(const http::Response &response, const Log &log) {
  std::string text;
  bool blank = false;

  for (char c : util::toString(response.body)) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      blank = !text.empty();
    } else {
      if (blank)
        text += ' ';

      text += c;
      blank = false;
    }
  }

  const std::string type =
      util::asciiLower(response.getHeader("Content-Type"));

  if (text.compare(0, 1, "<") == 0 || type.find("html") != std::string::npos ||
      hasPartOfJSON(text))
    return std::string();

  std::string result = log.clean(text);
  const std::string id = log.clean(findRequestID(text));

  // A long text is cut.
  if (!id.empty() && result.find(id) == std::string::npos)
    result += " " + id;

  return result;
}

// The text of an error: name and description as in the documentation of the
// Notary API, or title and detail as in that of the App Store Connect API.
// Apple's server can also answer in plain text.
std::string readErrorText(const http::Response &response, const Log &log) {
  json::Value answer;

  if (!json::parse(util::toString(response.body), answer))
    return readPlainText(response, log);

  const json::Value &first =
      answer["errors"].size() ? answer["errors"][0] : answer;
  const char *const keys[][2] = {{"title", "detail"},
                                 {"name", "description"}};

  for (const auto &pair : keys) {
    const std::string &title = first[pair[0]].string;
    const std::string &detail = first[pair[1]].string;

    if (!title.empty() || !detail.empty())
      return log.clean(title + (title.empty() || detail.empty() ? "" : ": ") +
                       detail);
  }

  return std::string();
}

} // unnamed namespace

bool isUUID(const std::string &text) {
  static const char Pattern[] = "00000000-0000-0000-0000-000000000000";

  if (text.size() != sizeof(Pattern) - 1)
    return false;

  for (size_t i = 0; i < text.size(); ++i) {
    if (Pattern[i] == '-' ? text[i] != '-'
                          : !text[i] || !strchr("0123456789abcdefABCDEF",
                                                text[i]))
      return false;
  }

  return true;
}

bool Client::explain(const std::string &path, const http::Response &response,
                     Failure &failure) const {
  const int status = response.status;
  std::string reason;
  failure.temporary = isTemporary(status);
  failure.retryAfter = getRetryDelay(response);

  if (status == 401 || status == 403)
    reason = "Apple refused the login. Check the key, its identifier and the "
             "issuer";
  else if (status == 404 && util::endsWith(path, LogsSuffix))
    reason = "Apple has no log for this submission, or not yet";
  else if (status == 404)
    reason = "Apple has no such submission of your team";
  else if (status == 429)
    reason = "too many requests with this key. Try again later";
  else if (status / 100 == 3)
    reason = "the server answered with a redirect, which is not followed";
  else if (status / 100 == 5)
    reason = "Apple's service has a problem. Try again later";
  else
    reason = "Apple's service refused the request";

  const std::string detail = readErrorText(response, log);
  failure.text = reason + " (status " + std::to_string(status) +
                 (detail.empty() ? "" : ", " + detail) + ")";

  if (status == 401 || status == 403) {
    const std::string note = checkClock(response, clock);

    if (!note.empty())
      failure.text += ". " + note;
  }

  return false;
}

bool Client::send(const std::string &method, const std::string &path,
                  const std::string &body, http::Clock::time_point deadline,
                  json::Value &answer, Failure &failure) {
  http::Request request;
  request.method = method;
  request.url.secure = true;
  request.url.host = request.url.hostHeader = Host;
  request.url.port = "443";
  request.url.path = path;
  request.body = util::toBytes(body);
  http::Response response;

  for (int attempt = 0;; ++attempt) {
    std::string token;
    failure = Failure();

    if (!login.getToken(token, failure.text))
      return false;

    request.headers = {{"Accept", "application/json"},
                       {"Authorization", "Bearer " + token}};

    if (!body.empty())
      request.headers.push_back({"Content-Type", "application/json"});

    if (!exchange(request, method + " https://" + Host + path, deadline,
                  log, response, failure)) {
      if (method != "GET" && response.wasSent)
        failure.text += ". Apple may have got the request, see "
                        "'notarytool history'";

      return false;
    }

    // The token may have ended earlier than expected, for example because the
    // clock was set. Nothing has happened then, so that this is safe for a
    // POST, too.
    if (response.status != 401 || attempt > 0)
      break;

    login.renew();
  }

  if (response.status / 100 != 2)
    return explain(path, response, failure);

  const std::string text = util::toString(response.body);

  if (!util::isUTF8(text) || !json::parse(text, answer))
    return setInvalidAnswer(failure);

  return true;
}

bool Client::get(const std::string &path, json::Value &answer,
                 Failure &failure) {
  for (int attempt = 1, backoff = 2;; ++attempt, backoff *= 2) {
    if (send("GET", path, std::string(), getDeadline(TimeoutSeconds), answer,
             failure))
      return true;

    const int delay = std::max(backoff, failure.retryAfter);

    if (!failure.temporary || attempt == Attempts || delay > MaxDelay)
      return false;

    clock.sleep(delay);
  }
}

bool Client::createSubmission(const std::string &name,
                              const std::string &hash,
                              const std::string &webhook, UploadTicket &ticket,
                              Failure &failure) {
  plist::Value body = plist::makeDict();
  body.set("submissionName", plist::makeString(name));
  body.set("sha256", plist::makeString(hash));

  if (!webhook.empty()) {
    // The address may have a secret of its receiver.
    log.protect(webhook);
    plist::Value notification = plist::makeDict();
    notification.set("channel", plist::makeString("webhook"));
    notification.set("target", plist::makeString(webhook));
    plist::Value notifications = plist::makeArray();
    notifications.append(notification);
    body.set("notifications", notifications);
  }

  json::Value answer;

  if (!send("POST", SubmissionsPath, json::writeCompact(body),
            getDeadline(TimeoutSeconds), answer, failure)) {
    failure.temporary = false;
    return false;
  }

  const json::Value &data = answer["data"];
  const json::Value &attributes = data["attributes"];
  ticket.id = data["id"].string;
  ticket.credentials.accessKeyID = attributes["awsAccessKeyId"].string;
  ticket.credentials.secretAccessKey = attributes["awsSecretAccessKey"].string;
  ticket.credentials.sessionToken = attributes["awsSessionToken"].string;
  ticket.bucket = attributes["bucket"].string;
  ticket.object = attributes["object"].string;

  for (const std::string *secret :
       {&ticket.credentials.accessKeyID, &ticket.credentials.secretAccessKey,
        &ticket.credentials.sessionToken}) {
    if (!isCredential(*secret))
      return setInvalidAnswer(failure);

    log.protect(*secret);
  }

  return (isUUID(ticket.id) && !ticket.bucket.empty() &&
          !ticket.object.empty()) ||
         setInvalidAnswer(failure);
}

bool Client::getSubmission(const std::string &id, Submission &submission,
                           Failure &failure) {
  json::Value answer;
  return get(std::string(SubmissionsPath) + "/" + id, answer, failure) &&
         readSubmission(answer, id, log, submission, failure);
}

bool Client::pollSubmission(const std::string &id, double timeoutSeconds,
                            Submission &submission, Failure &failure) {
  json::Value answer;
  return send("GET", std::string(SubmissionsPath) + "/" + id, std::string(),
              getDeadline(timeoutSeconds), answer, failure) &&
         readSubmission(answer, id, log, submission, failure);
}

bool Client::getLogAddress(const std::string &id, http::URL &address,
                           Failure &failure) {
  json::Value answer;

  if (!get(std::string(SubmissionsPath) + "/" + id + LogsSuffix, answer,
           failure))
    return false;

  const json::Value &data = answer["data"];
  const std::string &text = data["attributes"]["developerLogUrl"].string;
  log.protect(text);

  if (util::asciiLower(data["id"].string) != util::asciiLower(id) ||
      !http::parseURL(text, address) || !address.secure)
    return setInvalidAnswer(failure);

  // A shorter one has no signature.
  if (address.path.size() >= MinSecretSize)
    log.protect(address.path);

  return true;
}

bool Client::getHistory(std::vector<Submission> &submissions,
                        Failure &failure) {
  json::Value answer;

  if (!get(SubmissionsPath, answer, failure))
    return false;

  if (!answer["data"].isArray())
    return setInvalidAnswer(failure);

  submissions.clear();

  for (const json::Value &data : answer["data"].values) {
    Submission submission;

    if (!readSubmission(data, log, submission))
      return setInvalidAnswer(failure);

    submissions.push_back(submission);
  }

  return true;
}

} // namespace service

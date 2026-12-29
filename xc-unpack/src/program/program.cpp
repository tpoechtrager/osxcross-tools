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

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/known-archives.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/image/sparse.h"
#include "handler/handler.h"
#include "program/options.h"

namespace program {

namespace {

// --verify-signature: Apple's signature of an .xip or .pkg and the archived
// data of every member, checked before the command runs. A disk image has no
// signature that is checked here; it passes if it is a known Xcode archive
// (see common/formats/known-archives/README.md).
handler::Status checkSignature(const archive::FileSource &file,
                               detect::Format format, bool verbose,
                               io::Output &output, std::string &error) {
  if (format == detect::UDIF || format == detect::MACBINARY) {
    std::string text;

    switch (archive::checkKnownDiskImage(file, /*verdict=*/false, text,
                                         error)) {
    case archive::KNOWN_ARCHIVE_MATCH:
      output.checked(text);
      output.notChecked("a signature of the archive (Apple did not sign it)");

      if (format == detect::MACBINARY)
        output.notChecked("the MacBinary header and the resource fork");

      return handler::OK;
    case archive::KNOWN_ARCHIVE_FAILED:
      error = "cannot read the file: " + error;
      return handler::FAILED;
    case archive::KNOWN_ARCHIVE_NO_MATCH:
      break;
    }
  }

  if (format != detect::XIP && format != detect::XAR &&
      format != detect::PKG) {
    error = std::string("--verify-signature supports .aea, .xip and .pkg "
                        "files and known Xcode disk images, not a ") +
            detect::formatTitle(format);
    return handler::UNSUPPORTED;
  }

  archive::XarReader reader;

  if (!reader.open(file, error)) {
    error = "cannot read the XAR archive: " + error;
    return handler::FAILED;
  }

  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  archive::XarSignatureResult result;
  std::string reason;

  switch (archive::verifyXarSignature(
      reader, archive::getAppleSoftwareUpdateTrust(now), result, reason)) {
  case archive::XAR_SIGNATURE_VALID:
    break;
  case archive::XAR_SIGNATURE_MISSING:
    error = "not signed: " + reason;
    return handler::FAILED;
  case archive::XAR_SIGNATURE_UNSUPPORTED:
    error = "cannot check the signature: " + reason;
    return handler::UNSUPPORTED;
  case archive::XAR_SIGNATURE_INVALID:
    error = "invalid signature: " + reason;
    return handler::FAILED;
  case archive::XAR_SIGNATURE_UNTRUSTED:
    error = reason;
    return handler::FAILED;
  }

  if (!archive::verifyXarMembers(reader, error)) {
    error = "damaged: " + error;
    return handler::FAILED;
  }

  output.checked(archive::describeXarSignature(result, false));

  if (verbose)
    output.checked(std::string("the ") +
                   (!result.checkedRsa   ? "CMS signature"
                    : result.checkedCms ? "RSA and CMS signatures"
                                        : "RSA signature") +
                   " of the table of contents");

  output.checked("the archived data of every member against the table");

  output.notChecked("revocation of the signer");
  return handler::OK;
}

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

// The progress line of "x" on a terminal, rewritten in place at most four
// times a second and removed before the next message. With -v there is no
// progress line, only a line for each entry; on a terminal they would scroll
// too fast to read anyway.
class ExtractProgress : public unpack::Progress {
public:
  ExtractProgress(const archive::FileSource &file, io::Output &output,
                  bool terminal, bool list)
      : file(file), output(output), terminal(terminal), list(list),
        shown(false), base(0),
        began(std::chrono::steady_clock::now()) {}

  void update(uint64_t files, uint64_t bytes) override {
    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();

    if (!terminal || list ||
        (shown && now - last < std::chrono::milliseconds(250)))
      return;

    const uint64_t size = file.size();
    const uint64_t read = file.getBytesRead();

    // Some formats read the whole input once before the first file (the
    // first pass over a cpio archive). The percent is of the pass that
    // writes.
    if (!shown && size != 0)
      base = read / size * size;

    const uint64_t done = read - std::min(read, base);
    const unsigned percent =
        size == 0 ? 100
                  : static_cast<unsigned>(std::min<uint64_t>(
                        100, done / (size / 100 == 0 ? 1 : size / 100)));
    const double seconds =
        std::chrono::duration<double>(now - began).count();
    output.printError(
        "\r\x1b[2KExtracting: %u%% (%s of %s read), %llu files, %s written, "
        "%s/s",
        percent, util::formatBytes(std::min(done, size)).c_str(),
        util::formatBytes(size).c_str(), io::number(files),
        util::formatBytes(bytes).c_str(),
        util::formatBytes(seconds > 0 ? static_cast<uint64_t>(bytes / seconds)
                                      : 0)
            .c_str());
    shown = true;
    last = now;
  }

  void entry(const std::string &line) override {
    if (list)
      output.printError("%s\n", line.c_str());
  }

  void clear() {
    if (shown)
      output.printError("\r\x1b[2K");

    shown = false;
  }

  double seconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                         began)
        .count();
  }

private:
  const archive::FileSource &file;
  io::Output &output;
  bool terminal;
  bool list;
  bool shown;
  uint64_t base;
  std::chrono::steady_clock::time_point began;
  std::chrono::steady_clock::time_point last;
};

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

  if (options.version) {
    output.print("%s", util::formatBuildInfo("xc-unpack").c_str());
    return handler::OK;
  }

#ifdef _WIN32
  if (options.command == "x") {
    output.printError("xc-unpack: x is not supported on Windows\n");
    return handler::UNSUPPORTED;
  }
#endif

  archive::FileSource file;
  image::SparseImage sparse;
  platform::FileInfo input;
  const bool bundle = platform::getFileInfo(options.file, true, input) &&
                      input.type == platform::FILE_DIRECTORY;

  if (bundle) {
    const std::string path = platform::normalizePath(options.file);

    if (!platform::getFileInfo(path + "/Info.plist", false, input) ||
        !platform::getFileInfo(path + "/bands", false, input)) {
      output.printError("xc-unpack: %s: a directory that is no sparse "
                        "bundle\n",
                        options.file.c_str());
      return handler::UNKNOWN;
    }
  } else if (!file.open(options.file, error)) {
    output.printError("xc-unpack: %s: %s\n", options.file.c_str(),
                     error.c_str());
    return handler::FAILED;
  }

  const detect::Format format =
      options.forced ? options.format
      : bundle       ? detect::SPARSE
                     : detect::detectFormat(file);

  if (bundle && format != detect::SPARSE) {
    output.printError("xc-unpack: %s: a sparse bundle is a directory, not a "
                      "%s\n",
                      options.file.c_str(), detect::formatTitle(format));
    return handler::FAILED;
  }

  if (format == detect::UNKNOWN_FORMAT) {
    if (image::SparseImage::isEncrypted(file)) {
      output.printError("xc-unpack: %s: encrypted disk images are not "
                        "supported\n",
                        options.file.c_str());
      return handler::UNSUPPORTED;
    }

    output.printError("xc-unpack: %s: unknown format (use --format to name "
                      "one)\n",
                      options.file.c_str());
    return handler::UNKNOWN;
  }

  if (options.request.hasVolume && format != detect::APFS &&
      format != detect::UDIF && format != detect::MACBINARY &&
      format != detect::DISK && format != detect::SPARSE) {
    output.printError("xc-unpack: %s: --volume is only for APFS volumes\n",
                      options.file.c_str());
    return handler::UNSUPPORTED;
  }

  // The AEA handler checks each segment as it reads it.
  if (options.request.verifySignature && format != detect::AEA) {
    const handler::Status checked =
        checkSignature(file, format, options.verbose, output, error);

    if (checked != handler::OK) {
      output.printError("xc-unpack: %s: %s\n", options.file.c_str(),
                        error.c_str());
      return checked;
    }
  }

  if (format == detect::SPARSE &&
      !(bundle ? sparse.openBundle(platform::normalizePath(options.file),
                                   error)
               : sparse.open(file, error))) {
    output.printError("xc-unpack: %s: %s\n", options.file.c_str(),
                      error.c_str());
    return handler::FAILED;
  }

  // The bands are read while "x" writes: it must not write into the bundle.
  if (bundle && options.command == "x") {
    const std::string image = util::getRealPath(options.file) + "/";
    std::string target = platform::normalizePath(options.request.directory);
    std::string below;

    // The target may not exist yet.
    while (!platform::getFileInfo(target, true, input) &&
           util::getDirName(target) != target) {
      below = "/" + util::getBaseName(target) + below;
      target = util::getDirName(target);
    }

    if ((util::getRealPath(target) + below + "/")
            .compare(0, image.size(), image) == 0) {
      output.printError("xc-unpack: %s: cannot extract into the sparse "
                        "bundle itself\n",
                        options.file.c_str());
      return handler::FAILED;
    }
  }

  // "x" never replaces the input: the identity of the open file, and of the
  // symbolic link that it was named through.
  if (options.command == "x" && !bundle) {
    handler::Request &request = options.request;
    uint64_t device = 0, number = 0;
    platform::FileInfo info;
    request.inputKnown = file.getIdentity(device, number);

    if (request.inputKnown) {
      request.input.push_back(std::make_pair(device, number));

      if (platform::getFileInfo(options.file, false, info) &&
          info.type == platform::FILE_SYMLINK)
        request.input.push_back(std::make_pair(info.device, info.file));
    }
  }

  std::unique_ptr<handler::Handler> handler =
      format == detect::SPARSE ? handler::createSparseHandler(sparse)
                               : handler::createHandler(format);
  const archive::Source &source =
      format == detect::SPARSE
          ? static_cast<const archive::Source &>(sparse)
          : static_cast<const archive::Source &>(file);
  handler::Context context(source, options.request, output);
  handler::Status status = handler::FAILED;
  const std::string &command = options.command;
  ExtractProgress progress(file, output, output.errIsTerminal,
                           options.verbose);

  // The progress counts what is read of the file.
  if (command == "x" && (options.verbose || (output.errIsTerminal && !bundle)))
    context.progress = &progress;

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

  progress.clear();

  if (status == handler::FAILED && context.unsupportedCompression)
    status = handler::UNSUPPORTED;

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

  // "x" always says what it wrote; after a failure only with -v.
  if (command == "x" && status == handler::OK && !context.summary.empty())
    output.printError("%s in %s\n", context.summary.c_str(),
                      util::formatSeconds(progress.seconds()).c_str());
  else if (options.verbose && !context.summary.empty())
    output.printError("%s\n", context.summary.c_str());

  if (!context.note.empty() && (status == handler::OK || options.verbose))
    output.printError("%s\n", context.note.c_str());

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
  output.errIsTerminal =
      platform::isTerminal(2) && platform::enableAnsiSequences(2);
  const int status = run(args, output);

  if (fflush(stdout) != 0 && status == handler::OK) {
    fprintf(stderr, "xc-unpack: cannot write the output\n");
    return handler::FAILED;
  }

  return status;
}

} // namespace program

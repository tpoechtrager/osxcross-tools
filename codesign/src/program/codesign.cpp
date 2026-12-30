/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "program/codesign.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <set>

#include "common/codesign/bundle/bundle.h"
#include "common/codesign/bundle/detached.h"
#include "common/codesign/bundle/verify.h"
#include "bundle/changes.h"
#include "bundle/code.h"
#include "bundle/detached.h"
#include "common/codesign/bundle/structure.h"
#include "common/crypto/cms/cms.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/signing-time.h"
#include "common/crypto/crypto.h"
#include "display/display.h"
#include "dmg/dmg.h"
#include "dmg/encrypted.h"
#include "dmg/write.h"
#include "common/base/http/http.h"
#include "identity/identity.h"
#include "common/codesign/verify/cms.h"
#include "common/codesign/verify/arch.h"
#include "policy/names.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "program/options.h"
#include "common/codesign/requirements/requirements.h"
#include "sign/detached.h"
#include "sign/dmg.h"
#include "sign/identifier.h"
#include "sign/macho.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/info-plist.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/detached.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/constraints.h"
#include "common/codesign/signature/entitlements.h"
#include "common/codesign/signature/separate.h"
#include "verify/dmg.h"
#include "verify/profiles.h"
#include "common/codesign/verify/macho.h"
#include "common/codesign/verify/requirement.h"
#include "common/tls/tls.h"

namespace program {

namespace {

const char *const Unsuitable =
    "object file format unrecognized, invalid, or unsuitable";
const char *const NotSigned = "code object is not signed at all";
const char *const BadDiskImage =
    "disk image format unrecognized, invalid, or unsuitable";

int fail(const std::string &path, const std::string &message) {
  std::cerr << path << ": " << message << "\n";
  return 1;
}

// The error of signing or verification. Apple's codesign names the file and
// the attribute of checkSideband() only with -v.
int failCheck(const Options &options, const std::string &path,
              std::string error) {
  const size_t detail = error.find("\nfile with invalid attached data: ");

  if (detail != std::string::npos && options.verbosity < 1)
    error.erase(detail, error.find('\n', detail + 1) - detail);

  return fail(path, error);
}

int failErrno(const std::string &path) {
  return fail(path, platform::getErrorMessage(errno));
}

// Apple's codesign tries Mach-O first.
bool isDiskImage(const util::Bytes &data) {
  return !macho::isMachO(data) && dmg::isDiskImage(data);
}

// Files that are signed in their extended attributes.
bool isGeneric(const util::Bytes &data) {
  return macho::isMachO(data) ? bundle::isObjectOrArchive(data)
                              : !isDiskImage(data);
}

// Opens a disk image, which is not read into memory. False for every other
// file, also one that cannot be read. Such a file is closed again, because
// Windows cannot replace an open one.
bool openDiskImage(const std::string &path, dmg::FileSource &source) {
  {
    dmg::FileSource file;
    util::Bytes start(8);

    if (!file.open(path) || !dmg::isDiskImage(file) ||
        !file.read(0, start.data(), start.size()) || macho::isMachO(start))
      return false;
  }

  return source.open(path);
}

// 'message' is the error for a file that is neither Mach-O nor a disk image.
int readCode(const std::string &path, util::Bytes &data,
             bool allowGeneric = false, const char *message = Unsuitable) {
  if (!util::pathExists(path))
    return failErrno(path);

  if (!util::readRegularFile(path, data))
    return errno == ENOTSUP ? fail(path, Unsuitable) : failErrno(path);

  if (isDiskImage(data)) {
    dmg::Image image;
    std::string error;
    return dmg::parseImage(data, image, error) ? 0
                                               : fail(path, BadDiskImage);
  }

  if (!allowGeneric && !macho::isMachO(data))
    return fail(path, message);

  return 0;
}

//
// Files that are not Mach-O
//

int writeAttributes(const std::string &path, const util::Bytes &data,
                    const util::Bytes &superBlob) {
  std::vector<signature::SeparateBlob> blobs;
  std::vector<platform::Attribute> attributes;
  std::string error;

  if (!signature::splitSignature(superBlob, blobs, error))
    return fail(path, error);

  for (signature::SeparateBlob &item : blobs)
    attributes.push_back(
        {bundle::AttributePrefix + item.name, std::move(item.data)});

  // The attributes of an old signature are not copied to the new file.
  if (util::replaceFile(path, data, attributes))
    return 0;

  // ext4 has room for 4 KB of attributes, less than a signature with a
  // certificate needs.
  if (errno == ENOSPC || errno == E2BIG || errno == ENOTSUP)
    return fail(path, "cannot store the signature in extended attributes: " +
                          platform::getErrorMessage(errno) +
                          "; use --detached");

  return failErrno(path);
}

//
// Signing
//

// The parts that --preserve-metadata keeps. A name may be shortened, and the
// first of this order that starts with it is meant: "r" is "requirements",
// "l" is "launch-constraints". "resource-rules" is accepted and has no
// effect. Without 'hasList', everything that can be kept is kept.
bool parsePreserve(bool hasList, const std::string &list, unsigned &preserve) {
  static const struct {
    const char *name;
    unsigned part;
  } Parts[] = {
      {"identifier", sign::PreserveIdentifier},
      {"entitlements", sign::PreserveEntitlements},
      {"requirements", sign::PreserveRequirements},
      {"resource-rules", 0},
      {"flags", sign::PreserveFlags},
      {"runtime", sign::PreserveRuntime},
      {"launch-constraints", sign::PreserveLaunch},
      {"library-constraints", sign::PreserveLibrary},
  };

  if (!hasList) {
    for (const auto &entry : Parts)
      preserve |= entry.part;

    return true;
  }

  size_t start = 0;

  while (start <= list.size()) {
    size_t comma = list.find(',', start);

    if (comma == std::string::npos)
      comma = list.size();

    const std::string name = list.substr(start, comma - start);
    bool found = false;

    for (const auto &entry : Parts) {
      if (!found && !strncmp(entry.name, name.c_str(), name.size())) {
        preserve |= entry.part;
        found = true;
      }
    }

    if (!found)
      return false;

    start = comma + 1;
  }

  return true;
}

// With 'designated', a single expression becomes the designated requirement
// of a requirement set.
void makeRequirementSet(bool designated, util::Bytes &blob) {
  if (designated && blob::getMagic(blob) == blob::MagicRequirement)
    blob = blob::makeSuperBlob(blob::MagicRequirements,
                               {{requirements::TypeDesignated, blob}});
}

// The standard input, read once: "-r-" and "-R-" give each path the same
// requirements.
bool getStandardInput(util::Bytes &data) {
  static util::Bytes input;
  static const bool Ok = platform::readStandardInput(input);
  data = input;
  return Ok;
}

// The requirements of -r or -R: text after '=', or a file ("-" is the
// standard input) with text or a compiled blob. With 'designated', for -r,
// see makeRequirementSet(). As Apple's codesign, "$self.identifier" in the
// text of -r, but not of -R, is replaced by 'identifier' before the text is
// read.
bool readRequirements(const std::string &argument, bool designated,
                      util::Bytes &blob, std::string &error,
                      const std::string &identifier = "self") {
  std::string text;

  if (!argument.empty() && argument[0] == '=') {
    text = argument.substr(1);
  } else {
    util::Bytes data;

    if (!(argument == "-" ? getStandardInput(data)
                          : util::readFile(argument, data))) {
      error = argument + ": " + platform::getErrorMessage(errno);
      return false;
    }

    const uint32_t magic = blob::getMagic(data);

    if (magic == blob::MagicRequirements ||
        magic == blob::MagicRequirement) {
      // Data after the blob is left out, as Apple's codesign accepts it.
      const uint32_t length = util::readBE32(data.data() + 4);
      std::string ignored, decompiled;

      if (length >= 8 && length <= data.size())
        data.resize(length);

      if (data.size() != length ||
          !requirements::decompile(data, decompiled, ignored)) {
        error = "invalid or corrupted code requirement(s)";
        return false;
      }

      blob = data;
      makeRequirementSet(designated, blob);
      return true;
    }

    text = util::toString(data);
  }

  const std::string variable = "$self.identifier";

  for (size_t pos = designated ? text.find(variable) : std::string::npos;
       pos != std::string::npos;
       pos = text.find(variable, pos + identifier.size()))
    text.replace(pos, variable.size(), identifier);

  if (!requirements::compile(text, blob, error)) {
    error = "invalid requirement: " + error;
    return false;
  }

  makeRequirementSet(designated, blob);
  return true;
}

int readConstraint(const Options &options, const std::string &path,
                   bool library, util::Bytes *der) {
  util::Bytes data;
  plist::Value value;
  std::string error;

  if (path.empty() || !util::readFile(path, data) ||
      !plist::parse(util::toString(data), value) || !value.isDict()) {
    std::cerr << "Error reading constraint from " << path << "\n";
    return 1;
  }

  if (!signature::validateConstraint(value, library, error)) {
    const bool enforce = der && options.enforceConstraints;
    std::cerr << (der && !enforce ? "warning: " : "error: ") << path << ": "
              << error << "\n";

    // Standalone validation reports semantic errors but exits successfully.
    if (!der)
      std::cerr << "Constraint validation failed\n";
    if (enforce)
      return 1;
  } else if (!der && options.verbosity) {
    std::cerr << "Constraint validated successfully\n";
  }

  if (der && !signature::encodeConstraint(value, *der, error))
    return fail(path, error);

  return 0;
}

// Turns the command line into the options of the signer. 'signer' owns
// the signer of an identity that is not "-".
int prepareSigning(const Options &options, sign::Options &signOptions,
                   std::unique_ptr<identity::CertificateSigner> &signer) {
  // Apple's codesign checks the URL also for ad-hoc signatures, which it
  // never time-stamps.
  const bool noTimestamp =
      options.hasTimestampURL && options.timestampURL == "none";
  http::URL timestampURL;

  if (options.hasTimestamp && !noTimestamp &&
      !http::parseURL(options.hasTimestampURL ? options.timestampURL
                                              : identity::DefaultTimestampURL,
                      timestampURL)) {
    std::cerr << "Only HTTP timestamp URLs are supported\n";
    return 1;
  }

  std::string tlsError;

  if (timestampURL.secure && !tls::getConnector().isAvailable(tlsError)) {
    std::cerr << "codesign: https is not possible: " << tlsError << "\n";
    return 1;
  }

  if (options.identity != "-") {
    x509::Identity found;
    std::string error;

    if (!identity::findIdentity(options.identity, options.keychains,
                                identity::getLookupPolicy(), found, error)) {
      std::cerr << error << "\n";
      return 1;
    }

    if (!options.hasTimestamp && identity::isTimestampedByDefault(found.chain))
      http::parseURL(identity::DefaultTimestampURL, timestampURL);

    int64_t signingTime = 0;

    if (!util::getSigningTime(signingTime, error)) {
      std::cerr << "codesign: " << error << "\n";
      return 1;
    }

    const bool timestamp = !noTimestamp && !timestampURL.host.empty();
    signer.reset(new identity::CertificateSigner(
        found, signingTime,
        timestamp ? &timestampURL : nullptr));
    signOptions.signer = signer.get();
  }

  signOptions.force = options.force;
  signOptions.identifier = options.identifier;
  signOptions.prefix = options.prefix;
  signOptions.hasFlags = options.hasFlags;
  signOptions.flags = options.flags;
  signOptions.hasRuntimeVersion = options.hasRuntimeVersion;
  signOptions.runtimeVersion = options.runtimeVersion;
  signOptions.hasPageSize = options.hasPageSize;
  signOptions.pageSize = options.pageSize;

  // Apple's codesign on macOS 27.3 compares the whole argument, so that
  // "sha1,sha1" still signs with SHA-1 alone.
  if (options.digestAlgorithms == "sha1") {
    std::cerr << "error: signing with only SHA1 not allowed. Please remove "
                 "`sha1` from the `--digest-algorithm` code signing flag.\n";
    return 1;
  }

  if (!options.digestAlgorithms.empty() &&
      !policy::parseHashTypes(options.digestAlgorithms,
                              signOptions.hashTypes)) {
    std::cerr << "codesign: invalid digest algorithm \""
              << options.digestAlgorithms << "\"\n";
    return 2;
  }

  if (std::find(signOptions.hashTypes.begin(), signOptions.hashTypes.end(),
                signature::HashTypeSHA1) != signOptions.hashTypes.end())
    std::cerr << "warning: signing with SHA1 will be deprecated soon. Please "
                 "remove `sha1` from the `--digest-algorithm=sha1` code "
                 "signing flag.\n";

  if (options.hasPreserve &&
      !parsePreserve(options.hasPreserveList, options.preserve,
                     signOptions.preserve)) {
    std::cerr << "codesign: invalid argument \"" << options.preserve
              << "\" for --preserve-metadata\n";
    return 2;
  }

  if (options.hasEntitlements) {
    util::Bytes data;

    if (!util::readFile(options.entitlements, data)) {
      std::cerr << options.entitlements << ": cannot read entitlement data\n";
      return 1;
    }

    // Checked here, so that the message comes once and not for each file.
    util::Bytes der;
    std::string error;
    std::string xml = util::toString(data);

    if (blob::getMagic(data) == blob::MagicEntitlements)
      xml.erase(0, 8);

    if (!signature::encodeEntitlements(xml, der, error)) {
      std::cerr << "Failed to parse entitlements: " << error << "\n";
      return 1;
    }

    signOptions.hasEntitlements = true;
    signOptions.entitlements = util::toString(data);
  }

  for (size_t i = 0; i < 4; ++i) {
    if (!options.constraints[i].empty() &&
        readConstraint(options, options.constraints[i], i == 3,
                       &signOptions.constraints[i]))
      return 1;
  }

  signOptions.forceLibraryEntitlements = options.forceLibraryEntitlements;

  if (options.hasRequirements) {
    std::string error;
    util::Bytes set;

    // Errors that do not depend on the identifier end the program here.
    if (!readRequirements(options.requirements, /*designated=*/true, set,
                          error)) {
      std::cerr << "codesign: " << error << "\n";
      return 1;
    }

    const std::string argument = options.requirements;
    signOptions.requirements = [argument](const std::string &identifier,
                                          util::Bytes &result,
                                          std::string &message) {
      return readRequirements(argument, /*designated=*/true, result, message,
                              identifier);
    };

    signOptions.hasRequirements = true;
  }

  return 0;
}

bool hasSignature(const util::Bytes &data, bool &linkerSigned) {
  macho::Container container;
  std::string error;
  bool found = false;
  linkerSigned = true;

  if (!macho::parseContainer(data, container, error))
    return false;

  for (const macho::Slice &entry : container.slices) {
    const uint8_t *slice = data.data() + entry.offset;
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (!macho::parseImage(slice, entry.size, image, error) ||
        !image.hasSignature)
      continue;

    found = true;

    if (!signature::parseEmbeddedSignature(slice + image.signatureOffset,
                                           image.signatureSize, embedded,
                                           error) ||
        !embedded.isLinkerSigned())
      linkerSigned = false;
  }

  return found;
}

// "app bundle with Mach-O thin (arm64)" or "bundle with ...". 'code', if not
// empty, is the format of the executable.
// Apple's codesign calls a bundle an app bundle by CFBundlePackageType,
// not by its name.
std::string getBundleFormat(const bundle::Bundle &bundle,
                            const std::string &code = std::string()) {
  util::Bytes data;
  macho::Container container;
  std::string error;
  const plist::Value &type =
      bundle.infoPlist["CFBundlePackageType"];
  const bool app = type.isString() && type.string == "APPL";

  if (bundle.detached)
    return bundle.executablePath.empty()
               ? "bundle"
               : std::string(app ? "app bundle with " : "bundle with ") +
                     "generic";

  if (!util::readRegularFile(bundle.executablePath, data) ||
      !macho::parseContainer(data, container, error))
    return "bundle";

  return std::string(app ? "app bundle with " : "bundle with ") +
         (code.empty() ? display::getFormat(container) : code);
}

// Reject aliases of the input before opening the output for writing.
// In particular, a signature inside a bundle would change its resources.
int writeDetached(const Options &options, const util::Bytes &signature) {
  const std::string &path = options.detachedPath;
  platform::FileInfo out;
  const bool exists = platform::getFileInfo(path, true, out);
  const std::string resolved =
      exists ? util::getRealPath(path)
             : util::joinPath(util::getRealPath(util::getDirName(path)),
                              util::getBaseName(path));

  if (!exists && util::isSymlink(path))
    return fail(path, "dangling symbolic link");

  for (const std::string &input : options.paths) {
    platform::FileInfo st;

    if (!platform::getFileInfo(input, true, st))
      continue;

    if (exists && st.device == out.device && st.file == out.file)
      return fail(path, "the detached signature would overwrite its input");

    if (st.type == platform::FILE_DIRECTORY &&
        (resolved.find(util::getRealPath(input) + "/") == 0 ||
         (exists && out.linkCount > 1)))
      return fail(path, "the detached signature must be outside the bundle");
  }

  // A device or a pipe cannot be replaced.
  const bool replace = !exists || out.type == platform::FILE_REGULAR;

  if (!(replace ? util::replaceFile(resolved, signature)
                : util::writeFile(path, signature)))
    return failErrno(path);

  return 0;
}

bool findExecutableBundle(const std::string &path, const std::string &version,
                          bundle::Bundle &bundle, std::string &error) {
  if (!util::isRegularFile(path))
    return false;

  const std::string executable = util::getRealPath(path);
  const std::string dir = util::getDirName(executable);
  const std::string contents = util::getDirName(dir);
  const bool macApp = util::getBaseName(dir) == "MacOS" &&
                      util::getBaseName(contents) == "Contents";
  std::string root = dir;
  std::string selected = version;

  if (macApp) {
    root = util::getDirName(contents);
  } else if (util::getBaseName(contents) == "Versions") {
    root = util::getDirName(contents);
    if (selected.empty())
      selected = util::getBaseName(dir);
  }

  std::string bundleError;

  if (bundle::openBundle(root, selected, bundle, bundleError)) {
    const std::string name = bundle.infoPlist["CFBundleExecutable"].string;

    if (bundle.shallow && bundle.infoPlistData.empty())
      return false;

    if (!name.empty() &&
        (name == "." || name == ".." ||
         util::getBaseName(platform::normalizePath(name)) != name))
      return false;

    return !bundle.executablePath.empty() &&
           util::getRealPath(bundle.executablePath) == executable;
  }

  // A malformed Info.plist must not silently turn the expected main
  // executable of a macOS app into a standalone signing target.
  if (macApp && util::isRegularFile(util::joinPath(contents, "Info.plist"))) {
    const std::string name = util::getBaseName(root);
    const size_t dot = name.rfind('.');

    if (name.substr(0, dot) == util::getBaseName(executable))
      error = bundleError;
  }

  return false;
}

// Apple's codesign takes the main executable of a bundle as the bundle
// when it verifies or displays it (DiskRep::bestGuess()): Format=bundle,
// the bundle's Info.plist and resources. 'root' and 'version' are those
// of the bundle. Not for -D, whose signature is of the file.
bool findOwningBundle(const Options &options, const std::string &path,
                      std::string &root, std::string &version) {
  bundle::Bundle opened;
  std::string ignored;

  if (options.external || util::isDirectory(path) ||
      !findExecutableBundle(path, options.bundleVersion, opened, ignored))
    return false;

  root = opened.root;
  version = opened.versioned ? util::getBaseName(opened.contentDir)
                             : std::string();
  return true;
}

// --file-list describes the outer signature, even with --deep.
void listSignatureFiles(const std::string &path, const std::string &version,
                        std::vector<std::string> &paths) {
  bundle::Bundle opened;
  std::string error;

  if (util::isDirectory(path)) {
    if (!bundle::openBundle(path, version, opened, error))
      return;

    if (opened.detached) {
      paths.push_back(opened.infoPlistPath);
      bundle::listDetachedFiles(opened, paths);
      return;
    }

    paths.push_back(opened.executablePath);
  } else {
    paths.push_back(path);

    if (!findExecutableBundle(path, version, opened, error))
      return;
  }

  const std::string resources = opened.getCodeResourcesPath();

  if (util::isRegularFile(resources))
    paths.push_back(resources);
}

bundle::Sideband signingSideband(const Options &options) {
  if (options.stripXattrs)
    return options.dryRun ? bundle::IGNORE_XATTRS : bundle::STRIP_XATTRS;

  return options.noStrict ? bundle::IGNORE_XATTRS : bundle::CHECK_XATTRS;
}

int signBundle(const Options &options, const sign::Options &signOptions,
               const std::string &path, const bundle::Bundle &opened) {
  std::string error;
  util::Bytes data;
  bool linkerSigned = false;

  if ((options.force || signOptions.external) &&
      (opened.detached
           ? bundle::hasDetachedSignature(opened)
           : util::readRegularFile(opened.executablePath, data) &&
                 hasSignature(data, linkerSigned) && !linkerSigned))
    std::cerr << path << (signOptions.external
                             ? ": not disturbing embedded signature\n"
                             : ": replacing existing signature\n");

  bundle::SignOptions bundleOptions;
  util::Bytes output;
  bundleOptions.output = signOptions.external ? &output : nullptr;
  bundleOptions.sign = signOptions;
  bundleOptions.deep = options.deep;
  bundleOptions.dryRun = options.dryRun;
  bundleOptions.strict = !options.noStrict;
  bundleOptions.sideband = signingSideband(options);
  bundleOptions.bundleVersion = opened.versioned
                                    ? util::getBaseName(opened.contentDir)
                                    : options.bundleVersion;

  if (!bundle::signBundle(opened.root, bundleOptions, error))
    return failCheck(options, path, error);

  if (signOptions.external && !options.dryRun) {
    if (int status = writeDetached(options, output))
      return status;
  }

  if (options.verbosity < 1)
    return 0;

  std::string identifier = signOptions.identifier;
  signature::EmbeddedSignature embedded;

  // The signature has the one of --prefix or of the old signature, if the
  // files were written.
  if (identifier.empty() && !options.dryRun && !signOptions.external &&
      !opened.detached)
    identifier = bundle::readSignedIdentifier(opened.executablePath);

  if (identifier.empty())
    identifier = opened.getIdentifier();

  // The identifier of a bundle without CFBundleIdentifier is derived.
  if (opened.detached && signOptions.external) {
    signature::DetachedSignature detached;

    if (signature::parseDetachedSignature(output, detached, error) &&
        detached.read(0, embedded, error))
      identifier = embedded.getPrimary().identifier;
  } else if (opened.detached &&
             bundle::readDetachedSignature(opened, embedded, error)) {
    identifier = embedded.getPrimary().identifier;
  } else if (identifier.empty()) {
    identifier = bundle::readSignedIdentifier(opened.executablePath);
  }

  std::cerr << path << ": signed " << getBundleFormat(opened) << " ["
            << identifier << "]\n";

  return 0;
}

int signDiskImageFile(const Options &options, const sign::Options &signOptions,
                      const std::string &path, const dmg::FileSource &source) {
  dmg::Image image;
  std::string error;

  if (!dmg::parseImage(source, image, error))
    return fail(path, BadDiskImage);

  // Apple's codesign on macOS 26 reports the format and the identifier of the
  // old signature, and none for an image without one: "signed disk image
  // [old.id]" or "signed  []". For an encrypted image, macOS 27 reports
  // those of the new signature.
  std::string identifier, format;
  signature::EmbeddedSignature old;

  if (dmg::readDiskImageSignature(source, image, old, error)) {
    format = dmg::getFormatName(image);
    identifier = old.getPrimary().identifier;

    if (signOptions.external)
      std::cerr << path << ": not disturbing embedded signature\n";
    else if (options.force)
      std::cerr << path << ": replacing existing signature\n";
  }

  util::Bytes superBlob;

  if (!sign::makeDiskImageSignature(source, image, util::getBaseName(path),
                                    signOptions, superBlob, error))
    return fail(path, error);

  if (!source.isUnchanged())
    return fail(path, "the file changed while it was read");

  if (!options.dryRun) {
    if (signOptions.external) {
      if (int status = writeDetached(options, superBlob))
        return status;
    } else if (!dmg::writeSignature(path, source, image, superBlob, error)) {
      return fail(path, error);
    }
  }

  signature::EmbeddedSignature written;

  // With --dryrun, the old one stays. Apple's codesign on macOS 27 writes a
  // signature without CodeDirectory into an encrypted image then.
  if (image.encrypted && (!options.dryRun || signOptions.external) &&
      signature::parseEmbeddedSignature(superBlob.data(), superBlob.size(),
                                        written, error)) {
    format = dmg::getFormatName(image);
    identifier = written.getPrimary().identifier;
  }

  if (options.verbosity >= 1)
    std::cerr << path << ": signed " << format << " [" << identifier
              << "]\n";

  return 0;
}

int signFile(const Options &options, const sign::Options &signOptions,
             const std::string &path) {
  bundle::Bundle opened;
  std::string error;

  if (util::isDirectory(path)) {

    if (!bundle::openBundle(path, options.bundleVersion, opened, error))
      return fail(path, error);

    return signBundle(options, signOptions, path, opened);
  }

  if (findExecutableBundle(path, std::string(), opened, error)) {
    if (opened.versioned && !options.bundleVersion.empty())
      return fail(path, "cannot find code object on disk");

    return signBundle(options, signOptions, path, opened);
  }

  if (!error.empty())
    return fail(path, error);

  dmg::FileSource image;

  if (openDiskImage(path, image))
    return signDiskImageFile(options, signOptions, path, image);

  util::Bytes data;

  if (int status = readCode(path, data, /*allowGeneric=*/true))
    return status;

  std::string identifier, format;
  bool plain = false;
  const std::string name = util::getBaseName(path);

  if (isGeneric(data)) {
    signature::EmbeddedSignature old;
    const bool hasOld =
        bundle::readAttributeSignature(path, old, error) == verify::VALID;

    if (hasOld && signOptions.external)
      std::cerr << path << ": not disturbing embedded signature\n";
    else if (hasOld && !options.force && !old.isLinkerSigned())
      return fail(path, "is already signed");
    else if (hasOld && options.force)
      std::cerr << path << ": replacing existing signature\n";

    if (!signOptions.external &&
        !bundle::checkSideband(path, signingSideband(options), error))
      return failCheck(options, path, error);

    const util::Bytes id = signOptions.signer
                               ? util::Bytes()
                               : crypto::hash(crypto::SHA1, data);
    identifier = signOptions.identifier.empty()
                     ? sign::deriveIdentifier(name, signOptions.prefix,
                                              util::Bytes(), id)
                     : signOptions.identifier;
    util::Bytes output;

    if (!sign::signDetached(data, identifier, signOptions,
                            hasOld && !signOptions.external ? &old : nullptr,
                            output, error))
      return fail(path, error);

    plain = !signOptions.external;

    // It may be the one of the old signature.
    if (plain && hasOld &&
        signature::parseEmbeddedSignature(output.data(), output.size(), old,
                                          error))
      identifier = old.getPrimary().identifier;

    if (plain && !options.dryRun) {
      if (int status = writeAttributes(path, data, output))
        return status;
    }

    data.swap(output);
    format = "generic";
  } else {
    bool linkerSigned = false;

    if (hasSignature(data, linkerSigned) && !linkerSigned) {
      if (signOptions.external)
        std::cerr << path << ": not disturbing embedded signature\n";
      else if (options.force)
        std::cerr << path << ": replacing existing signature\n";
    }

    macho::Container container;

    if (!sign::getMachOIdentifier(data, name, signOptions, identifier,
                                  error) ||
        !macho::parseContainer(data, container, error))
      return fail(path, error);

    if (!bundle::checkSideband(path, signingSideband(options), error) ||
        !sign::signMachO(data, name, signOptions, error))
      return failCheck(options, path, error);

    format = display::getFormat(container);
  }

  if (!options.dryRun && !plain) {
    if (signOptions.external) {
      if (int status = writeDetached(options, data))
        return status;
    } else if (!util::replaceFile(path, data)) {
      return failErrno(path);
    }
  }

  if (options.verbosity >= 1)
    std::cerr << path << ": signed " << format << " [" << identifier
              << "]\n";

  return 0;
}

//
// Verification
//

// Checks the designated requirement and the one of -R against the verified
// code. Returns 3 after a message if one is not satisfied, as Apple's
// codesign does. 'verified' has the signature of each architecture; on
// macOS 26, Apple's codesign checks the designated requirement only for the
// first one, but -R for all of them.
int checkRequirements(const Options &options, const std::string &path,
                      const std::vector<verify::VerifiedCode> &verified) {
  if (verified.empty())
    return fail(path, "no signature was checked");

  std::string error;
  bool satisfied = false;

  // Apple's codesign on macOS 26 checks the designated requirement only
  // with -vv and more; with -v alone, code that does not satisfy it is
  // valid.
  if (options.verbosity >= 1) {
    const verify::VerifiedCode &code = verified.front();
    util::Bytes designated;
    bool isExplicit = false;

    if (!verify::getDesignatedRequirement(code.getSignature(), designated,
                                          isExplicit, error) ||
        !verify::evaluateRequirement(code, designated, satisfied, error))
      return fail(path, error);

    std::cerr << path << ": valid on disk";

    if (options.ignoreResources)
      std::cerr << " (not all contents verified)";

    std::cerr << "\n";

    if (!satisfied) {
      std::cerr << path << ": does not satisfy its designated Requirement\n";
      return 3;
    }

    std::cerr << path << ": satisfies its Designated Requirement\n";
  }

  if (options.hasTestRequirement) {
    util::Bytes test;

    if (!readRequirements(options.testRequirement, /*designated=*/false,
                          test, error))
      return fail(path, error);

    if (blob::getMagic(test) == blob::MagicRequirements) {
      std::vector<blob::Entry> set;

      if (!requirements::parseSet(test, set, error) || set.empty())
        return fail(path, "invalid requirement: " + error);

      test = set.front().payload;
    }

    if (!verify::checkRequirement(verified, test, satisfied, error))
      return fail(path, error);

    // Apple's codesign asks macOS for these, so its answer may differ.
    std::set<std::string> unchecked;
    requirements::Context context;
    bool ignored = false;
    context.unchecked = &unchecked;

    if (requirements::evaluate(test, context, ignored, error)) {
      for (const std::string &term : unchecked)
        std::cerr << "test-requirement: cannot check \"" << term
                  << "\" on this system, so it counts as not satisfied\n";
    }

    // Apple's codesign does not name the file in this message.
    if (!satisfied) {
      std::cerr << "test-requirement: code failed to satisfy specified "
                   "code requirement(s)\n";
      return 3;
    }

    if (options.verbosity >= 1)
      std::cerr << path << ": explicit requirement satisfied\n";
  }

  return 0;
}

int verifyFile(const Options &options, const std::string &path) {
  verify::Options verifyOptions;
  verifyOptions.external = options.external;
  verifyOptions.ignoreResources = options.ignoreResources;
  verifyOptions.strictSymlinks = options.strictSymlinks;
  verifyOptions.strictSideband = options.strictSideband;
  // Apple's codesign accepts files next to Contents/ with --strict=none,
  // which its library only does without any strict validation.
  verifyOptions.strict = !options.noStrict && !options.strictNone;
  verifyOptions.architecture = options.architecture;
  verifyOptions.verifyCMS = verify::verifyCMS;
  signature::EmbeddedSignature generic;
  bool plain = false;
  verify::Result result;
  bundle::VerifyResult bundleResult;
  util::Bytes data;
  std::string target = path, version = options.bundleVersion;
  const bool isBundle = util::isDirectory(path) ||
                        findOwningBundle(options, path, target, version);

  if (isBundle) {
    std::string error;

    if (!bundle::verifyBundle(target, options.deep, version, verifyOptions,
                              bundleResult, error))
      return failCheck(options, path, error);

    result = bundleResult.code;

    // Apple's codesign prints them as it checks the nested code.
    if (options.verbosity >= 2) {
      for (const std::string &line : bundleResult.progress)
        std::cerr << line << "\n";
    }
  } else {
    dmg::FileSource image;
    const bool isImage = openDiskImage(path, image);

    if (isImage) {
      dmg::Image parsed;
      std::string error;

      if (!dmg::parseImage(image, parsed, error))
        return fail(path, BadDiskImage);
    } else if (int status = readCode(path, data, /*allowGeneric=*/true)) {
      return status;
    }

    if (options.strictSideband) {
      std::string error;

      if (!bundle::checkSideband(path, bundle::CHECK_XATTRS, error))
        return failCheck(options, path, error);
    }

    plain = !isImage && isGeneric(data);

    if (plain) {
      std::string error;

      if (!options.external)
        result.status =
            bundle::readAttributeSignature(path, generic, error);
      else if (!options.external->read(0, generic, error))
        return fail(path, error);

      if (result.status == verify::VALID &&
          !verify::checkSignature(data.data(), data.size(), generic,
                                  verify::Components(), verifyOptions,
                                  result) &&
          result.status == verify::INVALID &&
          generic.getPrimary().codeLimit < data.size())
        result.status = verify::UNSUPPORTED_SIGNATURE;
    } else {
      result = isImage ? verify::verifyDiskImage(image, verifyOptions)
                       : verify::verifyMachO(data, verifyOptions);
    }
  }

  if (result.status == verify::NO_ARCHITECTURE) {
    // Apple's codesign has this message for numbers.
    if (verify::isNumericArchitecture(options.architecture))
      return fail(path, Unsuitable);

    return fail(path, "architecture " + options.architecture +
                          " not found in the file");
  }

  const char *message = verify::getMessage(result.status);

  if (!message && bundleResult.invalidSymlink)
    message = "invalid destination for symbolic link in bundle";
  else if (!message && !bundleResult.problems.empty())
    message = bundleResult.nestedCodeModified
                  ? "nested code is modified or invalid"
                  : "a sealed resource is missing or invalid";

  // In the order of Apple's codesign. Apple's codesign on macOS 26 lists
  // the changed files only from -vv on, and on the standard output. It
  // prints no details of the failed check, also not with -vvvvvv.
  if (message) {
    std::cerr << path << ": " << message;

    if (result.status == verify::UNTRUSTED ||
        result.status == verify::EXPIRED)
      std::cerr << " (" << result.detail << ")";

    std::cerr << "\n";

    if (!bundleResult.subcomponent.empty())
      std::cerr << "In subcomponent: " << bundleResult.subcomponent << "\n";

    if (!result.architecture.empty())
      std::cerr << "In architecture: " << result.architecture << "\n";

    if (options.verbosity >= 1) {
      for (const std::string &problem : bundleResult.problems)
        std::cout << problem << "\n";
    }

    return 1;
  }

  const int status = checkRequirements(options, path, result.verified);

  if (status || !options.checkProfiles)
    return status;

  if (!isBundle)
    return fail(path, "--check-profiles needs a bundle");

  return verify::checkProfiles(target, version, verifyOptions,
                               options.verbosity >= 1)
             ? 0
             : 1;
}

//
// Display
//

bool readSliceSignature(const Options &options, const util::Bytes &slice,
                        const macho::Image &image,
                        signature::EmbeddedSignature &embedded,
                        std::string &error) {
  if (options.external)
    return options.external->read(image.cpuType, embedded, error);

  return signature::readEmbeddedSignature(slice, image, embedded, error);
}

int writeOutput(const std::string &target, const util::Bytes &data) {
  if (!util::writeFile(target, data))
    return failErrno(target);

  return 0;
}

int displayEntitlements(const Options &options,
                        const signature::EmbeddedSignature &embedded) {
  std::string target = options.entitlements;
  bool xml = options.xml;

  // ":-" asked for the XML blob before macOS 12.
  if (!target.empty() && target[0] == ':') {
    std::cerr << "warning: Specifying ':' in the path is deprecated and will "
                 "not work in a future release\n";
    target.erase(0, 1);
    xml = true;
  }

  const blob::Entry *xmlBlob =
      blob::find(embedded.blobs, signature::SlotEntitlements);
  const blob::Entry *derBlob =
      blob::find(embedded.blobs, signature::SlotDEREntitlements);

  if (!xmlBlob && !derBlob)
    return 0;

  if (options.der && derBlob)
    return writeOutput(target, util::Bytes(derBlob->payload.begin() + 8,
                                           derBlob->payload.end()));

  // As Apple's codesign, --der converts the XML of a signature without DER,
  // and wins over --xml.
  if (options.der) {
    util::Bytes der;
    std::string message;

    if (!signature::encodeEntitlements(
            std::string(xmlBlob->payload.begin() + 8, xmlBlob->payload.end()),
            der, message, /*preserved=*/true)) {
      std::cerr << "codesign: cannot convert the entitlements to DER: "
                << message << "\n";
      return 1;
    }

    return writeOutput(target, der);
  }

  plist::Value value;
  std::string error;
  bool found = derBlob && signature::decodeEntitlements(
                              util::Bytes(derBlob->payload.begin() + 8,
                                          derBlob->payload.end()),
                              value, error);

  if (!found && xmlBlob)
    found = plist::parse(
        std::string(xmlBlob->payload.begin() + 8, xmlBlob->payload.end()),
        value);

  if (!found) {
    std::cerr << "codesign: cannot read the entitlements of the signature\n";
    return 1;
  }

  return writeOutput(target,
                     util::toBytes(xml ? display::formatEntitlementsXML(value)
                                       : display::formatEntitlements(value)));
}

// The requirement set of the first signature (that of the native
// architecture of a Mach-O file, macho::getSliceOrder()) as text. Without
// a designated requirement, "# designated => cdhash H"..."" follows: the
// implicit one, with the CDHashes of all signatures in their order.
int displayRequirements(
    const Options &options, const std::string &path,
    const std::vector<signature::EmbeddedSignature> &signatures) {
  std::string text, implicit;
  bool hasDesignated = false;

  for (size_t i = 0; i < signatures.size(); ++i) {
    const signature::EmbeddedSignature &embedded = signatures[i];
    const blob::Entry *set =
        blob::find(embedded.blobs, signature::SlotRequirements);
    std::string error;

    // Apple's codesign checks the requirements against their hash in the
    // CodeDirectory before it shows them.
    const signature::CodeDirectory &directory = embedded.getPrimary();
    const util::Bytes bound =
        directory.getSpecialSlot(signature::SlotRequirements);

    if (i == 0 && !bound.empty() &&
        (set ? signature::hashData(directory.hashType, set->payload.data(),
                                   set->payload.size()) != bound
             : bound != util::Bytes(bound.size(), 0)))
      return fail(path, "invalid signature (code or signature have been "
                        "modified)");

    if (i == 0 && set) {
      std::vector<blob::Entry> entries;

      if (!requirements::parseSet(set->payload, entries, error) ||
          !requirements::decompile(set->payload, text, error))
        return fail(path, error);

      for (const auto &requirement : entries)
        hasDesignated = hasDesignated ||
                        requirement.type == requirements::TypeDesignated;
    }

    implicit += (implicit.empty() ? "# designated => " : " or ") +
                verify::getImplicitRequirement(embedded);
  }

  if (!hasDesignated)
    text += implicit + "\n";

  return writeOutput(options.requirements, util::toBytes(text));
}

// The signatures of the architectures that can be read, or only of that of -a,
// in the order of macho::getSliceOrder() with the native one first.
std::vector<signature::EmbeddedSignature> readMachOSignatures(
    const Options &options, const util::Bytes &data,
    const macho::Container &container) {
  std::vector<signature::EmbeddedSignature> signatures;

  for (size_t i : verify::selectSlices(container, options.architecture)) {
    const macho::Slice &entry = container.slices[i];
    const util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;
    signature::EmbeddedSignature embedded;
    std::string error;

    if (macho::parseImage(slice, image, error) &&
        readSliceSignature(options, slice, image, embedded, error))
      signatures.push_back(embedded);
  }

  return signatures;
}

// "Dec 6, 2026 at 3:04:05 AM" in local time, as Apple's codesign prints
// the signing time with the English locale.
std::string formatTime(int64_t seconds) {
  static const char *const Months[] = {"Jan", "Feb", "Mar", "Apr",
                                       "May", "Jun", "Jul", "Aug",
                                       "Sep", "Oct", "Nov", "Dec"};
  platform::LocalTime local;

  if (!platform::getLocalTime(seconds, local))
    return std::string();

  char text[64];
  const int hour = local.hour % 12 ? local.hour % 12 : 12;
  snprintf(text, sizeof(text), "%s %d, %d at %d:%02d:%02d %s",
           Months[local.month - 1], local.day, local.year, hour,
           local.minute, local.second, local.hour < 12 ? "AM" : "PM");
  return text;
}

// Prints codesign -d for one signature, and its entitlements with
// --entitlements. 'image' is empty for a disk image.
int describeSignature(const Options &options, display::Description description,
                      const macho::Image &image,
                      const signature::EmbeddedSignature &embedded) {
  cms::SignedData signedData;
  std::string error;

  // Apple's codesign shows neither the certificates nor the times of a
  // CMS signature that is not valid, also if only its time-stamp token is
  // not.
  if (!embedded.getCMS().empty() &&
      verify::checkCMS(embedded, signedData, error) != verify::VALID) {
    description.authorities.push_back("(unavailable)");
  } else if (!embedded.getCMS().empty()) {
    for (const x509::Certificate &certificate : signedData.chain)
      description.authorities.push_back(certificate.commonName);

    if (signedData.hasSigningTime)
      description.signedTime = formatTime(signedData.signingTime);

    if (signedData.timestamp)
      description.timestamp = formatTime(signedData.timestamp);

    // From the signer to the root, not in the order of the CMS SET OF.
    if (options.hasExtractCertificates) {
      for (size_t i = 0; i < signedData.chain.size(); ++i) {
        const std::string target =
            options.extractCertificates + std::to_string(i);

        if (int status = writeOutput(target, signedData.chain[i].der))
          return status;
      }
    }
  }

  description.external = options.external != nullptr;
  description.listNested = options.deep;

  if (options.external)
    description.resources = options.external->resources;

  std::cerr << display::describe(description, image, embedded,
                                 options.verbosity);

  if (options.hasEntitlements)
    return displayEntitlements(options, embedded);

  return 0;
}

int displayDiskImage(const Options &options, const std::string &path,
                     const dmg::Source &source) {
  dmg::Image image;
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!dmg::parseImage(source, image, error))
    return fail(path, BadDiskImage);

  if ((!image.signatureSize || image.ticketOnly) && !options.external)
    return fail(path, NotSigned);

  if (!(options.external
            ? options.external->read(0, embedded, error)
            : dmg::readDiskImageSignature(source, image, embedded, error)))
    return fail(path, error);

  display::Description description;
  description.executable = util::getRealPath(path);
  description.format = dmg::getFormatName(image);

  if (int status =
          describeSignature(options, description, macho::Image(), embedded))
    return status;

  if (options.hasRequirements)
    return displayRequirements(options, path, {embedded});

  return 0;
}

// The path of 'file' in the bundle as Apple's codesign shows it: the
// bundle's real path, then the path in the bundle as it is, so that a
// framework shows Versions/Current/<name>.
std::string getShownPath(const bundle::Bundle &opened,
                         const std::string &file) {
  const std::string prefix = opened.root + "/";

  if (opened.root.empty() || file.compare(0, prefix.size(), prefix))
    return util::getRealPath(file);

  return util::getRealPath(opened.root) + file.substr(opened.root.size());
}

// A bundle whose code is its Info.plist or a main executable that is not
// Mach-O.
int displayDetachedBundle(const Options &options, const std::string &path,
                          const bundle::Bundle &opened) {
  signature::EmbeddedSignature embedded;
  std::string error;

  if (!(options.external
            ? options.external->read(0, embedded, error)
            : bundle::readDetachedSignature(opened, embedded, error)))
    return fail(path, error);

  display::Description description;
  description.executable = getShownPath(
      opened, opened.executablePath.empty() ? opened.infoPlistPath
                                            : opened.executablePath);
  description.format = getBundleFormat(opened);
  description.hasInfoPlist = true;
  description.infoPlistData = opened.infoPlistData;
  description.infoPlist = opened.infoPlist;
  util::readRegularFile(opened.getCodeResourcesPath(), description.resources);

  if (int status =
          describeSignature(options, description, macho::Image(), embedded))
    return status;

  if (options.hasRequirements)
    return displayRequirements(options, path, {embedded});

  return 0;
}

int displayFile(const Options &options, const std::string &path) {
  util::Bytes data;
  bundle::Bundle opened;
  std::string codePath = path;
  std::string root, version;

  if (util::isDirectory(path)) {
    std::string error;

    if (!bundle::openBundle(path, options.bundleVersion, opened, error))
      return fail(path, error);

    if (opened.detached)
      return displayDetachedBundle(options, path, opened);

    codePath = opened.executablePath;
  } else if (findOwningBundle(options, path, root, version)) {
    std::string error;

    if (!bundle::openBundle(root, version, opened, error))
      return fail(path, error);
  }

  dmg::FileSource image;

  if (opened.root.empty() && openDiskImage(codePath, image))
    return displayDiskImage(options, path, image);

  if (int status = readCode(codePath, data,
                            options.external || opened.root.empty(),
                            NotSigned))
    return status;

  if (opened.root.empty() && isGeneric(data)) {
    signature::EmbeddedSignature embedded;
    std::string error;

    // Apple's codesign does not tell a damaged signature from none here.
    if (!options.external &&
        bundle::readAttributeSignature(path, embedded, error) != verify::VALID)
      return fail(path, NotSigned);

    if (options.external && !options.external->read(0, embedded, error))
      return fail(path, error);

    display::Description description;
    description.executable = util::getRealPath(codePath);
    description.format = "generic";

    if (int status = describeSignature(options, description, macho::Image(),
                                       embedded))
      return status;

    return options.hasRequirements
               ? displayRequirements(options, path, {embedded})
               : 0;
  }

  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return fail(path, error);

  std::vector<size_t> selected =
      verify::selectSlices(container, options.architecture);

  if (selected.empty())
    return fail(path, Unsuitable);

  if (!options.allArchitectures)
    selected.resize(1);

  for (size_t index : selected) {
    const macho::Slice &entry = container.slices[index];
    const util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (!macho::parseImage(slice, image, error))
      return fail(path, error);

    if (!options.external && !image.hasSignature)
      return fail(path, NotSigned);

    if (!readSliceSignature(options, slice, image, embedded, error))
      return fail(path, error);

    display::Description description;
    description.executable = getShownPath(opened, codePath);
    // As Apple's codesign, -a shows a universal file as a thin one.
    const std::string thin =
        verify::isSingleArchitecture(options.architecture)
            ? "Mach-O thin (" +
                  macho::getArchName(entry.cpuType, entry.cpuSubtype) + ")"
            : std::string();
    description.format = thin.empty() ? display::getFormat(container) : thin;

    if (!opened.root.empty()) {
      description.format = getBundleFormat(opened, thin);
      description.hasInfoPlist = true;
      description.infoPlistData = opened.infoPlistData;
      description.infoPlist = opened.infoPlist;
      util::readRegularFile(opened.getCodeResourcesPath(),
                            description.resources);
      // Where stapler puts the ticket, as Apple's
      // copyStapledTicketInBundle() looks for it.
      description.stapledTicket =
          util::isRegularFile(opened.root + "/Contents/CodeResources");
    } else if (image.infoPlistSize) {
      description.infoPlistData.assign(
          slice.begin() + static_cast<ptrdiff_t>(image.infoPlistOffset),
          slice.begin() + static_cast<ptrdiff_t>(image.infoPlistOffset +
                                                 image.infoPlistSize));
      description.hasInfoPlist = signature::parseInfoPlistSection(
          description.infoPlistData, description.infoPlist);
    }

    if (int status = describeSignature(options, description, image,
                                       embedded))
      return status;
  }

  if (options.hasRequirements)
    return displayRequirements(options, path,
                               readMachOSignatures(options, data, container));

  return 0;
}

//
// Removal
//

int removeFile(const Options &options, const std::string &path,
               std::vector<std::string> &written) {
  util::Bytes data;
  bundle::Bundle opened;
  std::string codePath = path;
  std::string error;

  if (util::isDirectory(path)) {
    if (!bundle::openBundle(path, options.bundleVersion, opened, error))
      return fail(path, error);

    verify::Status status;

    if (!bundle::checkSignatureFiles(opened, status, error))
      return fail(path, error);

    // Apple's codesign has changed the main executable when it says this.
    if (status != verify::VALID)
      return fail(path, verify::getMessage(status));

    // Apple's codesign also succeeds for such a bundle without a
    // signature.
    if (opened.detached) {
      if (!options.dryRun && !bundle::removeDetachedSignature(opened, error))
        return fail(path, error);

      return 0;
    }

    codePath = opened.executablePath;
  }

  dmg::FileSource image;

  if (opened.root.empty() && openDiskImage(codePath, image)) {
    dmg::Image parsed;

    if (!dmg::parseImage(image, parsed, error))
      return fail(path, BadDiskImage);

    // Apple's codesign cannot remove the signature of a UDIF image.
    if (!parsed.encrypted)
      return fail(path, "operation inapplicable or not supported for this "
                        "type of code");

    if (options.dryRun)
      return 0;

    // As Apple's codesign, also for an image without a signature.
    if (!dmg::writeSignature(codePath, image, parsed,
                             dmg::makeEmptySignature(), error))
      return fail(path, error);

    written.push_back(codePath);
    return 0;
  }

  if (int status = readCode(codePath, data, opened.root.empty()))
    return status;

  if (opened.root.empty() && isGeneric(data)) {
    signature::EmbeddedSignature old;

    // The new file has no signature. A file without one stays as it is.
    if (options.dryRun ||
        bundle::readAttributeSignature(path, old, error) == verify::NOT_SIGNED)
      return 0;

    if (!util::replaceFile(path, data))
      return failErrno(path);

    written.push_back(path);
    return 0;
  }

  if (!sign::removeMachOSignature(data, error))
    return fail(path, error);

  if (options.dryRun)
    return 0;

  if (opened.root.empty()) {
    if (!util::replaceFile(codePath, data))
      return failErrno(path);
  } else {
    // The resources of a bundle are sealed by the removed signature, so both
    // go or neither does. Apple's codesign leaves the empty _CodeSignature
    // directory.
    bundle::Changes changes;
    changes.write(codePath, std::move(data));
    changes.remove(opened.getCodeResourcesPath());

    if (!changes.apply(error))
      return fail(path, error);
  }

  written.push_back(codePath);
  return 0;
}

int run(int argc, char **argv) {
  Options options;
  const int parsed = parseOptions(argc, argv, options);

  if (parsed >= 0)
    return parsed;

  sign::Options signOptions;
  std::unique_ptr<identity::CertificateSigner> signer;

  signature::DetachedSignature external;

  if (!options.detachedPath.empty()) {
    if (options.action == SIGN) {
      signOptions.external = true;
    } else if (options.action == VERIFY || options.action == DISPLAY) {
      util::Bytes data;
      std::string error;

      if (!util::readFile(options.detachedPath, data))
        return fail(options.detachedPath, "cannot load detached signature");

      if (!signature::parseDetachedSignature(data, external, error))
        return fail(options.paths.front(), error);

      options.external = &external;
    } else {
      return fail(options.paths.front(), "invalid action for --detached");
    }
  }

  if (options.action == SIGN) {
    if (int status = prepareSigning(options, signOptions, signer))
      return status;
  }

  int result = 0;
  std::vector<std::string> written;

  for (const std::string &path : options.paths) {
    int status = 0;

    switch (options.action) {
    case SIGN:
      status = signFile(options, signOptions, path);
      break;
    case VERIFY:
      status = verifyFile(options, path);
      break;
    case DISPLAY:
      status = displayFile(options, path);
      break;
    case REMOVE:
      status = removeFile(options, path, written);
      break;
    case VALIDATE:
      status = readConstraint(options, path, /*library=*/false, nullptr);
      break;
    case NO_ACTION:
      break;
    }

    if (!status && !options.fileList.empty() &&
        (options.action == SIGN || options.action == DISPLAY))
      listSignatureFiles(path, options.bundleVersion, written);

    // As Apple's codesign: verification goes on after a requirement that
    // is not satisfied. Without --continue, the status is that of the error
    // that ends it; with --continue, the first one.
    if (status && (!result || !options.continueOnError))
      result = status;

    if (status && !options.continueOnError &&
        !(options.action == VERIFY && status == 3))
      break;
  }

  if (!options.fileList.empty() && !written.empty()) {
    std::string list;

    for (const std::string &path : written)
      list += util::getRealPath(path) + "\n";

    if (!platform::writeFile(options.fileList, util::toBytes(list),
                             /*append=*/true)) {
      const int status = failErrno(options.fileList);
      return result ? result : status;
    }
  }

  return result;
}

} // unnamed namespace

int codesign(int argc, char **argv) {
  crypto::setProgramName("codesign");
  const int status = run(argc, argv);
  const std::string note = crypto::getLibraryErrorNote();

  if (status && !note.empty())
    std::cerr << "codesign: " << note << std::endl;

  return status;
}

} // namespace program

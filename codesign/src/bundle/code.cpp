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

#include "bundle/code.h"

#include "bundle/bundle.h"
#include "bundle/detached.h"
#include "bundle/resources.h"
#include "crypto/crypto.h"
#include "macho/file.h"
#include "macho/image.h"
#include "sign/detached.h"
#include "sign/identifier.h"
#include "sign/macho.h"
#include "signature/blob.h"
#include "signature/embedded.h"
#include "requirements/requirements.h"
#include "util/file.h"
#include "verify/requirement.h"

namespace bundle {

namespace {

// The first architecture of a signed Mach-O file.
bool readFirstSignature(const std::string &path,
                        signature::EmbeddedSignature &embedded,
                        std::string &error) {
  util::Bytes data;
  macho::Container container;
  macho::Image image;

  if (!util::readFile(path, data) ||
      !macho::parseContainer(data, container, error)) {
    error = "code object is not signed at all";
    return false;
  }

  const macho::Slice &entry = container.slices.front();
  const util::Bytes slice(
      data.begin() + static_cast<ptrdiff_t>(entry.offset),
      data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));

  if (!macho::parseImage(slice, image, error))
    return false;

  if (!image.hasSignature) {
    error = "code object is not signed at all";
    return false;
  }

  return signature::readEmbeddedSignature(slice, image, embedded, error);
}

// The signature of code at 'path': the first architecture of a Mach-O
// file or of the main executable of a bundle, or the files of a bundle
// without one.
bool readCodeSignature(const std::string &path,
                       signature::EmbeddedSignature &embedded,
                       std::string &error) {
  if (!util::isDirectory(path))
    return readFirstSignature(path, embedded, error);

  Bundle inner;

  if (!openBundle(path, std::string(), inner, error))
    return false;

  return inner.executablePath.empty()
             ? readDetachedSignature(inner, embedded, error)
             : readFirstSignature(inner.executablePath, embedded, error);
}

// Whether CodeResources gets the SHA-1 of each file: if the signature has
// a SHA-1 CodeDirectory, which is the default for a bundle without a main
// executable and for executables with old deployment targets.
bool usesSHA1(const Bundle &bundle, const sign::Options &options) {
  if (!options.hashTypes.empty()) {
    for (uint8_t type : options.hashTypes) {
      if (type == signature::HashTypeSHA1)
        return true;
    }

    return false;
  }

  if (bundle.executablePath.empty())
    return true;

  util::Bytes data;
  return util::readFile(bundle.executablePath, data) &&
         sign::getDefaultHashTypes(data).front() == signature::HashTypeSHA1;
}

bool signFile(const std::string &path, const std::string &name,
              const sign::Options &options, std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = path + ": cannot read the file";
    return false;
  }

  if (!sign::signMachO(data, name, options, error))
    return false;

  if (!util::replaceFile(path, data)) {
    error = path + ": cannot write the file";
    return false;
  }

  return true;
}

// Signs a bundle without a main executable with the files of
// detached.h. Without -i and CFBundleIdentifier, the identifier is the
// canonical name of the bundle; ad-hoc signatures add the SHA-1 of the
// Info.plist (Apple's SingleDiskRep::identification()).
bool signDetachedBundle(const Bundle &bundle, const sign::Options &options,
                        const util::Bytes &resources, std::string &error) {
  sign::Options detached = options;
  detached.hasInfoPlist = true;
  detached.infoPlist = bundle.infoPlistData;
  detached.hasResources = true;
  detached.resources = resources;

  signature::EmbeddedSignature old;
  std::string ignored;
  const bool useOld =
      options.force && readDetachedSignature(bundle, old, ignored);
  const util::Bytes identification =
      options.signer ? util::Bytes()
                     : crypto::hash(crypto::SHA1, bundle.infoPlistData);
  const std::string derived =
      sign::deriveIdentifier(util::getBaseName(bundle.root), options.prefix,
                             bundle.infoPlistData, identification);
  util::Bytes superBlob;

  return sign::signDetached(bundle.infoPlistData, derived, detached,
                            useOld ? &old : nullptr, superBlob, error) &&
         writeDetachedSignature(bundle, superBlob, error);
}

} // unnamed namespace

bool getCodeIdentity(const std::string &path, util::Bytes &cdHash,
                     std::string &requirement, std::string &error) {
  signature::EmbeddedSignature embedded;

  if (!readCodeSignature(path, embedded, error))
    return false;

  util::Bytes blob;
  const signature::CodeDirectory &best =
      embedded.getBestDirectory(&blob);
  cdHash = signature::getCDHash(blob, best.hashType);
  cdHash.resize(20);

  util::Bytes designated;
  bool isExplicit = false;
  return verify::getDesignatedRequirement(embedded, designated, isExplicit,
                                          error) &&
         requirements::decompile(designated, requirement, error);
}

bool signBundle(const std::string &path, const SignOptions &options,
                std::vector<std::string> &signedFiles, std::string &error) {
  Bundle bundle;

  if (!openBundle(path, options.bundleVersion, bundle, error))
    return false;

  // The same check as sign::signMachO(), before anything is written.
  signature::EmbeddedSignature old;
  std::string ignored;

  if (!options.sign.force &&
      (bundle.executablePath.empty()
           ? hasDetachedSignature(bundle)
           : readFirstSignature(bundle.executablePath, old, ignored) &&
                 !old.isLinkerSigned())) {
    error = "is already signed";
    return false;
  }

  if (options.deep) {
    std::vector<std::string> nested;

    if (!findNestedCode(bundle, nested, error))
      return false;

    // Apple's codesign signs nested code with all options of the outer
    // code, -i, -r and --entitlements included.
    SignOptions inner = options;
    inner.deep = false;
    inner.bundleVersion.clear();

    for (const std::string &code : nested) {
      std::string innerError;
      const bool ok =
          util::isDirectory(code)
              ? signBundle(code, inner, signedFiles, innerError)
              : signFile(code, util::getBaseName(code), inner.sign,
                         innerError);

      if (!ok) {
        error = innerError + "\nIn subcomponent: " + code;
        return false;
      }

      if (!util::isDirectory(code))
        signedFiles.push_back(code);
    }
  }

  const NestedCodeInfo nested = [](const std::string &code,
                                   util::Bytes &cdHash,
                                   std::string &requirement,
                                   std::string &message) {
    if (!getCodeIdentity(code, cdHash, requirement, message)) {
      message += "\nIn subcomponent: " + code;
      return false;
    }

    return true;
  };

  util::Bytes resources;

  if (!buildCodeResources(bundle, usesSHA1(bundle, options.sign), nested,
                          resources, error))
    return false;

  const std::string resourcesPath = bundle.getCodeResourcesPath();

  if (!util::makeDirectory(util::getDirName(resourcesPath)) ||
      !util::writeFile(resourcesPath, resources)) {
    error = resourcesPath + ": cannot write the file";
    return false;
  }

  if (bundle.executablePath.empty())
    return signDetachedBundle(bundle, options.sign, resources, error);

  sign::Options mainOptions = options.sign;
  mainOptions.hasInfoPlist = true;
  mainOptions.infoPlist = bundle.infoPlistData;
  mainOptions.hasResources = true;
  mainOptions.resources = resources;

  if (mainOptions.identifier.empty())
    mainOptions.identifier = bundle.getIdentifier();

  if (!signFile(bundle.executablePath,
                util::getBaseName(bundle.executablePath), mainOptions, error))
    return false;

  signedFiles.push_back(bundle.executablePath);
  return true;
}

bool verifyBundle(const std::string &path, bool deep,
                  const std::string &bundleVersion,
                  const verify::Options &codeOptions, VerifyResult &result,
                  std::string &error) {
  Bundle bundle;

  if (!openBundle(path, bundleVersion, bundle, error))
    return false;

  util::Bytes executable, resources;
  verify::Options options = codeOptions;
  options.hasInfoPlist = true;
  options.infoPlist = bundle.infoPlistData;
  options.hasResources =
      util::readFile(bundle.getCodeResourcesPath(), resources);
  options.resources = resources;

  if (bundle.executablePath.empty()) {
    signature::EmbeddedSignature embedded;
    std::string detail;

    if (!readDetachedSignature(bundle, embedded, detail)) {
      result.code.status = hasDetachedSignature(bundle) ? verify::INVALID
                                                        : verify::NOT_SIGNED;
      result.code.detail = detail;
    } else {
      verify::Components components;
      components.hasInfoPlist = true;
      components.infoPlist = bundle.infoPlistData;
      components.hasResources = options.hasResources;
      components.resources = resources;
      verify::checkSignature(bundle.infoPlistData.data(),
                             bundle.infoPlistData.size(), embedded,
                             components, options, result.code);
    }
  } else if (util::readFile(bundle.executablePath, executable)) {
    result.code = verify::verifyMachO(executable, options);
  } else {
    error = bundle.executablePath + ": cannot read the file";
    return false;
  }

  if (result.code.status != verify::VALID || !options.hasResources)
    return true;

  const NestedCodeInfo nested = [](const std::string &code,
                                   util::Bytes &cdHash,
                                   std::string &requirement,
                                   std::string &message) {
    return getCodeIdentity(code, cdHash, requirement, message);
  };

  if (!checkCodeResources(bundle, resources, nested, result.problems, error))
    return false;

  for (std::string &problem : result.problems) {
    const size_t colon = problem.find(": ");
    problem = problem.substr(0, colon + 2) +
              util::joinPath(util::getRealPath(bundle.contentDir),
                             problem.substr(colon + 2));
  }

  if (!deep || !result.problems.empty())
    return true;

  std::vector<std::string> nestedCode;

  if (!findNestedCode(bundle, nestedCode, error))
    return false;

  for (const std::string &code : nestedCode) {
    VerifyResult inner;

    if (util::isDirectory(code)) {
      if (!verifyBundle(code, /*deep=*/false, std::string(), codeOptions,
                        inner, error))
        return false;
    } else {
      util::Bytes data;

      if (!util::readFile(code, data)) {
        error = code + ": cannot read the file";
        return false;
      }

      inner.code = verify::verifyMachO(data, codeOptions);
    }

    if (inner.code.status != verify::VALID || !inner.problems.empty()) {
      result.code = inner.code;
      result.problems = inner.problems;
      result.subcomponent = util::getRealPath(code);
      return true;
    }
  }

  return true;
}

} // namespace bundle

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
#include "bundle/resources.h"
#include "display/display.h"
#include "macho/file.h"
#include "macho/image.h"
#include "sign/macho.h"
#include "signature/blob.h"
#include "signature/embedded.h"
#include "util/file.h"

namespace bundle {

namespace {

// The executable of code at 'path': the main executable of a bundle or
// the file itself.
bool getExecutable(const std::string &path, std::string &executable,
                   std::string &error) {
  if (!util::isDirectory(path)) {
    executable = path;
    return true;
  }

  Bundle inner;

  if (!openBundle(path, std::string(), inner, error))
    return false;

  if (inner.executablePath.empty()) {
    error = "bundle has no main executable";
    return false;
  }

  executable = inner.executablePath;
  return true;
}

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

bool usesSHA1(const std::string &executable, const sign::Options &options) {
  if (!options.hashTypes.empty()) {
    for (uint8_t type : options.hashTypes) {
      if (type == signature::HashTypeSHA1)
        return true;
    }

    return false;
  }

  util::Bytes data;
  macho::Container container;
  macho::Image image;
  std::string error;

  if (!util::readFile(executable, data) ||
      !macho::parseContainer(data, container, error))
    return false;

  const macho::Slice &entry = container.slices.front();
  const util::Bytes slice(
      data.begin() + static_cast<ptrdiff_t>(entry.offset),
      data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));

  return macho::parseImage(slice, image, error) &&
         sign::getDefaultHashTypes(image).front() == signature::HashTypeSHA1;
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

} // unnamed namespace

bool getCodeIdentity(const std::string &path, util::Bytes &cdHash,
                     std::string &requirement, std::string &error) {
  std::string executable;
  signature::EmbeddedSignature embedded;

  if (!getExecutable(path, executable, error) ||
      !readFirstSignature(executable, embedded, error))
    return false;

  util::Bytes blob;
  const signature::CodeDirectory &best =
      display::getBestDirectory(embedded, &blob);
  cdHash = signature::getCDHash(blob, best.hashType);
  cdHash.resize(20);

  const signature::BlobEntry *requirements =
      embedded.findBlob(signature::SlotRequirements);

  if (requirements && requirements->blob.size() >= 12 &&
      util::readBE32(requirements->blob.data() + 8)) {
    error = "nested code with explicit requirements is not supported";
    return false;
  }

  requirement = "cdhash H\"" + util::toHex(cdHash) + "\"";
  return true;
}

bool signBundle(const std::string &path, const SignOptions &options,
                std::vector<std::string> &signedFiles, std::string &error) {
  Bundle bundle;

  if (!openBundle(path, options.bundleVersion, bundle, error))
    return false;

  if (bundle.executablePath.empty()) {
    error = "bundles without a main executable cannot be signed";
    return false;
  }

  // The same check as sign::signMachO(), before anything is written.
  signature::EmbeddedSignature old;
  std::string ignored;

  if (!options.sign.force &&
      readFirstSignature(bundle.executablePath, old, ignored) &&
      !old.isLinkerSigned()) {
    error = "is already signed";
    return false;
  }

  if (options.deep) {
    std::vector<std::string> nested;

    if (!findNestedCode(bundle, nested, error))
      return false;

    // The options of the outer code, without what only belongs to it.
    SignOptions inner = options;
    inner.deep = false;
    inner.bundleVersion.clear();
    inner.sign.identifier.clear();
    inner.sign.hasEntitlements = false;
    inner.sign.hasRequirements = false;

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

  if (!buildCodeResources(bundle, usesSHA1(bundle.executablePath,
                                           options.sign),
                          nested, resources, error))
    return false;

  const std::string resourcesPath = bundle.getCodeResourcesPath();

  if (!util::makeDirectory(util::getDirName(resourcesPath)) ||
      !util::writeFile(resourcesPath, resources)) {
    error = resourcesPath + ": cannot write the file";
    return false;
  }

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

  if (bundle.executablePath.empty()) {
    error = "bundles without a main executable are not supported";
    return false;
  }

  util::Bytes executable, resources;

  if (!util::readFile(bundle.executablePath, executable)) {
    error = bundle.executablePath + ": cannot read the file";
    return false;
  }

  verify::Options options = codeOptions;
  options.hasInfoPlist = true;
  options.infoPlist = bundle.infoPlistData;
  options.hasResources =
      util::readFile(bundle.getCodeResourcesPath(), resources);
  options.resources = resources;
  result.code = verify::verifyMachO(executable, options);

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

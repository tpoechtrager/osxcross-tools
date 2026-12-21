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

#include <map>
#include <utility>

#include "bundle/bundle.h"
#include "bundle/changes.h"
#include "bundle/detached.h"
#include "bundle/resources.h"
#include "common/crypto/crypto.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "sign/detached.h"
#include "sign/identifier.h"
#include "sign/macho.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/requirements/requirements.h"
#include "common/base/util/file.h"
#include "policy/directory.h"
#include "verify/requirement.h"

namespace bundle {

namespace {

// CodeResources stores a single CDHash but the implicit requirement
// must accept every architecture of a universal binary.
struct CodeIdentity {
  util::Bytes cdHash;
  std::string requirement;
};

bool describeIdentity(const signature::EmbeddedSignature &embedded,
                      CodeIdentity &identity, bool &isExplicit,
                      std::string &error) {
  util::Bytes blob;
  const signature::CodeDirectory &best =
      policy::getBestDirectory(embedded, &blob);
  identity.cdHash = signature::getCDHash(blob, best.hashType);
  identity.cdHash.resize(20);

  util::Bytes designated;
  return verify::getDesignatedRequirement(embedded, designated, isExplicit,
                                          error) &&
         requirements::decompile(designated, identity.requirement, error);
}

bool readSlice(const util::Bytes &data, const macho::Slice &entry,
               signature::EmbeddedSignature &embedded, std::string &error) {
  const util::Bytes slice(
      data.begin() + static_cast<ptrdiff_t>(entry.offset),
      data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
  macho::Image image;

  if (!macho::parseImage(slice, image, error))
    return false;

  if (!image.hasSignature) {
    error = "code object is not signed at all";
    return false;
  }

  return signature::readEmbeddedSignature(slice, image, embedded, error);
}

bool readFirstSignature(const std::string &path,
                        signature::EmbeddedSignature &embedded,
                        std::string &error) {
  util::Bytes data;
  macho::Container container;

  if (!util::readFile(path, data) ||
      !macho::parseContainer(data, container, error)) {
    error = "code object is not signed at all";
    return false;
  }

  return readSlice(data, container.slices.front(), embedded, error);
}

bool getMachOIdentity(const util::Bytes &data, CodeIdentity &identity,
                      std::string &error) {
  macho::Container container;

  if (!macho::parseContainer(data, container, error)) {
    error = "code object is not signed at all";
    return false;
  }

  for (size_t i = 0; i < container.slices.size(); ++i) {
    signature::EmbeddedSignature embedded;

    if (!readSlice(data, container.slices[i], embedded, error))
      return false;

    if (i == 0) {
      bool isExplicit = false;

      if (!describeIdentity(embedded, identity, isExplicit, error))
        return false;

      if (isExplicit)
        break;
    } else {
      identity.requirement += " or " + verify::getImplicitRequirement(embedded);
    }
  }

  return true;
}

bool readIdentity(const std::string &path, CodeIdentity &identity,
                  std::string &error) {
  std::string code = path;

  if (util::isDirectory(path)) {
    Bundle inner;

    if (!openBundle(path, std::string(), inner, error))
      return false;

    if (inner.detached) {
      signature::EmbeddedSignature embedded;
      bool isExplicit = false;
      return readDetachedSignature(inner, embedded, error) &&
             describeIdentity(embedded, identity, isExplicit, error);
    }

    code = inner.executablePath;
  }

  util::Bytes data;

  if (!util::readFile(code, data)) {
    error = "code object is not signed at all";
    return false;
  }

  return getMachOIdentity(data, identity, error);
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

  if (bundle.detached)
    return true;

  util::Bytes data;
  return util::readFile(bundle.executablePath, data) &&
         sign::getDefaultHashTypes(data).front() == signature::HashTypeSHA1;
}

bool signFile(const std::string &path, const std::string &name,
              const sign::Options &options, Changes &changes,
              CodeIdentity *prepared, std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = path + ": cannot read the file";
    return false;
  }

  if (!sign::signMachO(data, name, options, error))
    return false;

  if (prepared && !getMachOIdentity(data, *prepared, error))
    return false;

  changes.write(util::getRealPath(path), std::move(data));
  return true;
}

// Signs a bundle without a main executable with the files of
// detached.h. Without -i and CFBundleIdentifier, the identifier is the
// canonical name of the bundle; ad-hoc signatures add the SHA-1 of the
// Info.plist (Apple's SingleDiskRep::identification()).
bool signDetachedBundle(const Bundle &bundle, const sign::Options &options,
                        const util::Bytes &resources, util::Bytes *output,
                        Changes &changes,
                        CodeIdentity *prepared,
                        std::string &error) {
  sign::Options detached = options;
  detached.hasInfoPlist = true;
  detached.infoPlist = bundle.infoPlistData;
  detached.hasResources = true;
  detached.resources = resources;

  signature::EmbeddedSignature old;
  std::string ignored;
  const bool useOld =
      (options.force || output) && readDetachedSignature(bundle, old, ignored);
  const util::Bytes identification =
      options.signer ? util::Bytes()
                     : crypto::hash(crypto::SHA1, bundle.detachedCode);
  const std::string derived =
      sign::deriveIdentifier(util::getBaseName(bundle.root), options.prefix,
                             bundle.infoPlistData, identification);
  util::Bytes superBlob;

  if (!sign::signDetached(bundle.detachedCode, derived, detached,
                          useOld ? &old : nullptr, superBlob, error))
    return false;

  if (prepared) {
    signature::EmbeddedSignature embedded;
    bool isExplicit = false;

    if (!signature::parseEmbeddedSignature(superBlob.data(), superBlob.size(),
                                           embedded, error) ||
        !describeIdentity(embedded, *prepared, isExplicit, error))
      return false;
  }

  if (!output)
    return prepareDetachedSignature(bundle, superBlob, changes, error);

  output->swap(superBlob);
  return true;
}

// The content directory as Apple's codesign shows it in messages: below
// 'shownRoot', with the symbolic link Versions/Current of a framework
// instead of its target.
std::string getShownContentDir(const Bundle &bundle,
                               const std::string &shownRoot,
                               const std::string &version) {
  if (bundle.shallow)
    return shownRoot;

  return util::joinPath(
      shownRoot, bundle.versioned
                     ? "Versions/" + (version.empty() ? std::string("Current")
                                                      : version)
                     : std::string("Contents"));
}

// Checks the main code of a bundle: its main executable or the files of
// detached.h, with Info.plist and CodeResources; with options.quick only
// the signature. 'resources' receives CodeResources if there is one.
bool checkMainCode(const Bundle &bundle, const verify::Options &codeOptions,
                   util::Bytes &resources, verify::Result &result,
                   std::string &error) {
  if (codeOptions.strictSideband &&
      !checkMainSideband(bundle, CHECK_XATTRS, error))
    return false;

  util::Bytes executable;
  verify::Options options = codeOptions;
  options.hasInfoPlist = !bundle.infoPlistData.empty();
  options.infoPlist = bundle.infoPlistData;
  if (options.ignoreResources) {
    options.hasResources = false;
  } else if (options.external) {
    resources = options.external->resources;
    options.hasResources = !resources.empty();
  } else {
    options.hasResources =
        util::readFile(bundle.getCodeResourcesPath(), resources);
  }

  options.resources = resources;
  signature::EmbeddedSignature embedded;

  if (bundle.detached) {
    std::string detail;

    if (!(options.external ? options.external->read(0, embedded, detail)
                           : readDetachedSignature(bundle, embedded, detail))) {
      result.status = options.external || hasDetachedSignature(bundle)
                          ? verify::INVALID
                          : verify::NOT_SIGNED;
      result.detail = detail;
      return true;
    }

    verify::Components components;
    components.hasInfoPlist = !bundle.infoPlistData.empty();
    components.infoPlist = bundle.infoPlistData;
    components.hasResources = options.hasResources;
    components.resources = resources;
    verify::checkSignature(bundle.detachedCode.data(),
                           bundle.detachedCode.size(), embedded, components,
                           options, result);
  } else if (util::readFile(bundle.executablePath, executable)) {
    result = verify::verifyMachO(executable, options);
  } else {
    error = bundle.executablePath + ": cannot read the file";
    return false;
  }

  if (options.ignoreResources)
    return true;

  // Apple's codesign wants the resources of a bundle sealed
  // (SecStaticCode::loadResources(), errSecCSResourcesNotFound).
  std::string ignored;

  if (result.status == verify::VALID && options.external &&
      !bundle.detached) {
    if (!options.hasResources)
      result.status = verify::NO_RESOURCES;

    for (const auto &entry : options.external->signatures) {
      const util::Bytes slot =
          entry.second.getPrimary().getSpecialSlot(signature::SlotResources);

      if (slot.empty() || slot == util::Bytes(slot.size(), 0))
        result.status = verify::NO_RESOURCES;
    }

    return true;
  }

  if (result.status == verify::VALID && !options.quick &&
      (bundle.detached ||
       readFirstSignature(bundle.executablePath, embedded, ignored))) {
    const util::Bytes slot =
        embedded.getPrimary().getSpecialSlot(signature::SlotResources);

    if (slot.empty() || slot == util::Bytes(slot.size(), 0))
      result.status = verify::NO_RESOURCES;
  }

  return true;
}

// The sealed CDHashes of the nested code in CodeResources, by path.
std::map<std::string, std::string> getSealedCDHashes(
    const util::Bytes &resources) {
  std::map<std::string, std::string> sealed;
  plist::Value stored;

  if (!plist::parse(util::toString(resources), stored))
    return sealed;

  const plist::Value &files = stored["files2"];

  for (size_t i = 0; i < files.keys.size(); ++i) {
    if (files.values[i]["cdhash"].type == plist::Value::DATA)
      sealed[files.keys[i]] = files.values[i]["cdhash"].string;
  }

  return sealed;
}

bool checkBundle(const std::string &path, const std::string &shownRoot,
                 const std::string &version, bool deep,
                 const verify::Options &codeOptions, VerifyResult &result,
                 std::string &error);

// Checks the files that CodeResources seals and the nested code in them,
// as Apple's codesign does while it checks the resources of a bundle:
// nested code with options.quick unless 'deep' is set, and with the
// CDHash that CodeResources has for it. As with Apple's codesign, all of
// it is checked; the first nested code that fails ends up in result.code
// and result.subcomponent.
bool checkContents(const Bundle &bundle, const std::string &shownContent,
                   bool deep, const verify::Options &codeOptions,
                   const util::Bytes &resources,
                   std::vector<ResourceScope> &scopes, VerifyResult &result,
                   std::string &error) {
  // Apple's codesign checks the rules before the files
  // (SecStaticCode::validateResources()).
  bool version1 = false;

  if (codeOptions.strict &&
      (hasWeakRules(resources, bundle.resources, version1) || version1)) {
    result.code.status = version1 ? verify::WEAK_RESOURCE_ENVELOPE
                                  : verify::WEAK_RESOURCE_RULES;
    return true;
  }

  const std::map<std::string, std::string> sealed =
      getSealedCDHashes(resources);
  bool failed = false;

  const NestedCodeInfo nested = [&](const std::string &code,
                                    util::Bytes &cdHash,
                                    std::string &requirement,
                                    std::string &message) {
    if (!getCodeIdentity(code, cdHash, requirement, message))
      cdHash.clear();

    const std::string relative = code.substr(bundle.contentDir.size() + 1);
    const std::string shown = util::joinPath(shownContent, relative);
    VerifyResult inner;
    verify::Options options = codeOptions;
    options.quick = !deep;
    Bundle innerBundle;
    util::Bytes data, innerResources;
    std::string shownPrepared = shown;

    if (util::isDirectory(code)) {
      if (!openBundle(code, std::string(), innerBundle, message) ||
          !checkMainCode(innerBundle, options, innerResources, inner.code,
                         message))
        return false;

      if (innerBundle.versioned)
        shownPrepared += "/Versions/Current/.";
    } else if (util::readFile(code, data)) {
      inner.code = verify::verifyMachO(data, options);
    } else {
      message = code + ": cannot read the file";
      return false;
    }

    // Apple's codesign checks CodeResources after "--prepared".
    const bool resourcesFailed =
        inner.code.status == verify::INVALID_RESOURCE_DIRECTORY ||
        inner.code.status == verify::NO_RESOURCES;

    if (inner.code.status != verify::VALID && !resourcesFailed) {
      if (!failed) {
        failed = true;
        result.code = inner.code;
        result.subcomponent = shown;
      }

      return true;
    }

    // Code that does not match its seal is a problem of the resources.
    const auto seal = sealed.find(relative);

    if (seal == sealed.end() || util::toString(cdHash) != seal->second)
      return true;

    result.progress.push_back("--prepared:" + shownPrepared);

    if (resourcesFailed) {
      if (!failed) {
        failed = true;
        result.code = inner.code;
        result.subcomponent = shown;
      }

      return true;
    }

    if (deep && util::isDirectory(code)) {
      if (!checkContents(innerBundle,
                         getShownContentDir(innerBundle, shown,
                                            std::string()),
                         deep, codeOptions, innerResources, scopes, inner,
                         message))
        return false;

      result.progress.insert(result.progress.end(), inner.progress.begin(),
                             inner.progress.end());

      if (inner.code.status != verify::VALID || !inner.problems.empty()) {
        if (!failed) {
          failed = true;
          result.code = inner.code;
          result.problems = inner.problems;
          result.nestedCodeModified = inner.nestedCodeModified;
          result.invalidSymlink = inner.invalidSymlink;
          result.subcomponent =
              inner.subcomponent.empty() ? shown : inner.subcomponent;
        }

        return true;
      }
    }

    result.progress.push_back("--validated:" + shownPrepared);
    return true;
  };

  std::vector<std::string> problems;
  bool invalidSymlink = false;

  if (!checkCodeResources(bundle, resources, nested, problems, error,
                          codeOptions.strictSymlinks,
                          codeOptions.strictSideband, &scopes,
                          &invalidSymlink))
    return false;

  if (failed)
    return true;

  for (std::string &problem : problems) {
    const size_t colon = problem.find(": ");
    const std::string relative = problem.substr(colon + 2);

    if (result.problems.empty()) {
      result.nestedCodeModified = sealed.count(relative) != 0;
      result.invalidSymlink = invalidSymlink;
    }

    result.problems.push_back(problem.substr(0, colon + 2) +
                              util::joinPath(shownContent, relative));
  }

  return true;
}

bool checkBundle(const std::string &path, const std::string &shownRoot,
                 const std::string &version, bool deep,
                 const verify::Options &codeOptions, VerifyResult &result,
                 std::string &error) {
  Bundle bundle;
  util::Bytes resources;

  if (!openBundle(path, version, bundle, error) ||
      !checkMainCode(bundle, codeOptions, resources, result.code, error))
    return false;

  if (result.code.status != verify::VALID || codeOptions.ignoreResources)
    return true;

  verify::Options nested = codeOptions;
  nested.external = nullptr;
  std::vector<ResourceScope> scopes;
  return checkContents(bundle, getShownContentDir(bundle, shownRoot, version),
                       deep, nested, resources, scopes, result, error);
}

// The parent must seal the new signatures while the old files are
// still in place. Nested code is visited from the leaves upwards.
using Signatures = std::map<std::string, CodeIdentity>;

bool prepareBundle(const std::string &path, const SignOptions &options,
                   Changes &changes, Signatures &signatures,
                   CodeIdentity *prepared, std::string &error) {
  Bundle bundle;

  if (!openBundle(path, options.bundleVersion, bundle, error))
    return false;

  // The same check as sign::signMachO(), before anything is written.
  signature::EmbeddedSignature old;
  std::string ignored;

  if (!options.output && !options.sign.force &&
      (bundle.detached
           ? hasDetachedSignature(bundle)
           : readFirstSignature(bundle.executablePath, old, ignored) &&
                 !old.isLinkerSigned())) {
    error = "is already signed";
    return false;
  }

  if (!checkMainSideband(bundle, options.sideband, error))
    return false;

  // -D must not modify nested code. Seal its existing signature.
  if (options.deep && !options.output) {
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
      // A dry run still seals the signatures on disk, as on macOS.
      auto *next = options.dryRun ? nullptr : &signatures[code];
      const bool ok =
          util::isDirectory(code)
              ? prepareBundle(code, inner, changes, signatures, next,
                              innerError)
              : checkSideband(code, inner.sideband, innerError) &&
                    signFile(code, util::getBaseName(code), inner.sign,
                             changes, next, innerError);

      if (!ok) {
        error = innerError + "\nIn subcomponent: " + code;
        return false;
      }
    }
  }

  const NestedCodeInfo nested = [&](const std::string &code,
                                   util::Bytes &cdHash,
                                   std::string &requirement,
                                   std::string &message) {
    const auto it = signatures.find(code);
    if (it != signatures.end()) {
      cdHash = it->second.cdHash;
      requirement = it->second.requirement;
      return true;
    }

    if (!getCodeIdentity(code, cdHash, requirement, message)) {
      message += "\nIn subcomponent: " + code;
      return false;
    }

    return true;
  };

  util::Bytes resources;

  if (!buildCodeResources(bundle, usesSHA1(bundle, options.sign), nested,
                          resources, error, options.sideband))
    return false;

  if (!options.output && !options.dryRun)
    changes.write(bundle.getCodeResourcesPath(), resources);

  if (bundle.detached)
    return signDetachedBundle(bundle, options.sign, resources, options.output,
                              changes, prepared, error);

  sign::Options mainOptions = options.sign;
  mainOptions.hasInfoPlist = !bundle.infoPlistData.empty();
  mainOptions.infoPlist = bundle.infoPlistData;
  mainOptions.hasResources = true;
  mainOptions.resources = resources;

  if (mainOptions.identifier.empty())
    mainOptions.identifier = bundle.getIdentifier();

  if (options.output) {
    if (!util::readFile(bundle.executablePath, *options.output)) {
      error = bundle.executablePath + ": cannot read the file";
      return false;
    }

    return sign::signMachO(*options.output,
                           util::getBaseName(bundle.executablePath),
                           mainOptions, error);
  }

  return signFile(bundle.executablePath,
                  util::getBaseName(bundle.executablePath), mainOptions,
                  changes, prepared, error);
}

} // unnamed namespace

bool getCodeIdentity(const std::string &path, util::Bytes &cdHash,
                     std::string &requirement, std::string &error) {
  CodeIdentity identity;

  if (!readIdentity(path, identity, error))
    return false;

  cdHash.swap(identity.cdHash);
  requirement.swap(identity.requirement);
  return true;
}

bool signBundle(const std::string &path, const SignOptions &options,
                std::string &error) {
  Changes changes(options.dryRun);
  Signatures signatures;
  SignOptions staged = options;
  staged.sideband.pending = &changes.attributes;

  if (!prepareBundle(path, staged, changes, signatures, nullptr, error))
    return false;

  return options.dryRun || options.output || changes.apply(error);
}

bool verifyBundle(const std::string &path, bool deep,
                  const std::string &bundleVersion,
                  const verify::Options &codeOptions, VerifyResult &result,
                  std::string &error) {
  return checkBundle(path, util::getRealPath(path), bundleVersion, deep,
                     codeOptions, result, error);
}

} // namespace bundle

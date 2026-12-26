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
#include "bundle/structure.h"
#include "common/crypto/crypto.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/platform/platform.h"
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

  if (!util::readRegularFile(path, data) ||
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

  if (!util::readRegularFile(code, data)) {
    error = "code object is not signed at all";
    return false;
  }

  return getMachOIdentity(data, identity, error);
}

// The hash types of the CodeDirectories that sign::signMachO() or
// sign::signDetached() will make.
std::vector<uint8_t> getHashTypes(const Bundle &bundle,
                                  const sign::Options &options) {
  if (!options.hashTypes.empty())
    return options.hashTypes;

  if (bundle.detached)
    return {signature::HashTypeSHA1, signature::HashTypeSHA256};

  util::Bytes data;
  util::readRegularFile(bundle.executablePath, data);
  return sign::getDefaultHashTypes(data);
}

bool signFile(const std::string &path, const std::string &name,
              const sign::Options &options, Changes &changes,
              CodeIdentity *prepared, std::string &error) {
  util::Bytes data;

  if (!util::readRegularFile(path, data)) {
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
  const std::string derived = sign::deriveBundleIdentifier(
      bundle.getName(), options.prefix, bundle.infoPlistData,
      identification);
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
        util::readRegularFile(bundle.getCodeResourcesPath(), resources);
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
  } else if (util::readRegularFile(bundle.executablePath, executable)) {
    result = verify::verifyMachO(executable, options);
  } else {
    error = bundle.executablePath + ": cannot read the file";
    return false;
  }

  if (options.ignoreResources)
    return true;

  // Apple's codesign wants the resources of a bundle sealed
  // (SecStaticCode::loadResources(), errSecCSResourcesNotFound).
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

  if (result.status != verify::VALID || options.quick)
    return true;

  for (const verify::VerifiedCode &code : result.verified) {
    const util::Bytes slot =
        code.getSignature().getPrimary().getSpecialSlot(
            signature::SlotResources);

    if (slot.empty() || slot == util::Bytes(slot.size(), 0))
      result.status = verify::NO_RESOURCES;
  }

  return true;
}

// What the checks of a bundle and of the nested code in it share.
struct CheckState {
  std::vector<ResourceScope> scopes;
  // The bundles whose contents were checked, or are being checked (false),
  // by the real paths of the content directory and the main code.
  std::map<std::string, bool> contents;
};

bool checkContents(const Bundle &bundle, const std::string &shownContent,
                   bool deep, const verify::Options &codeOptions,
                   const util::Bytes &resources, CheckState &state,
                   VerifyResult &result, std::string &error);

// Checks nested code as Apple's codesign does while it checks the resources
// of the bundle that contains it: with options.quick unless 'deep' is set,
// and with the requirement that CodeResources has for it, whose result is in
// 'satisfied' if the signature is valid. 'version' selects the version of a
// framework. Returns false after an error that ends the check.
bool checkNestedCode(const std::string &code, const std::string &shown,
                     const std::string &version, bool deep,
                     const verify::Options &codeOptions,
                     const util::Bytes &requirement, CheckState &state,
                     VerifyResult &result, bool &satisfied,
                     std::string &error) {
  const bool isBundle = util::isDirectory(code);
  verify::Options options = codeOptions;
  options.quick = !deep;
  Bundle bundle;
  util::Bytes data, resources;
  std::string shownPrepared = shown;
  satisfied = true;

  if (isBundle) {
    if (!openBundle(code, version, bundle, error) ||
        !checkMainCode(bundle, options, resources, result.code, error)) {
      error += "\nIn subcomponent: " + shown;
      return false;
    }

    if (bundle.versioned)
      shownPrepared = getShownContentDir(bundle, shown, version) +
                      (version.empty() ? "/." : "");
  } else if (util::readRegularFile(code, data)) {
    result.code = verify::verifyMachO(data, options);
  } else {
    error = code + ": cannot read the file";
    return false;
  }

  // As for a file that is not Mach-O and named on the command line.
  if (result.code.status == verify::UNSUITABLE)
    result.code.status = verify::NOT_SIGNED;

  // Apple's codesign checks CodeResources after "--prepared".
  const bool resourcesFailed =
      result.code.status == verify::INVALID_RESOURCE_DIRECTORY ||
      result.code.status == verify::NO_RESOURCES;

  if (result.code.status != verify::VALID && !resourcesFailed)
    return true;

  // Code that does not satisfy its seal is a problem of the resources.
  if (result.code.status != verify::INVALID_RESOURCE_DIRECTORY) {
    std::string ignored;

    if (!verify::checkRequirement(result.code.verified, requirement,
                                  satisfied, ignored))
      satisfied = false;

    if (!satisfied)
      return true;
  }

  result.progress.push_back("--prepared:" + shownPrepared);

  if (resourcesFailed)
    return true;

  if (isBundle) {
    if (deep &&
        !checkContents(bundle, getShownContentDir(bundle, shown, version),
                       deep, codeOptions, resources, state, result, error))
      return false;

    if (options.strict && result.isValid() &&
        !checkStructure(bundle, options.quick, result.code.status, error))
      return false;
  }

  if (result.isValid())
    result.progress.push_back("--validated:" + shownPrepared);

  return true;
}

// Checks the versions of a nested framework that are not the current one:
// each of them can be loaded by its path, and must satisfy the requirement,
// too (SecStaticCode::validateOtherVersions() of Apple's
// libsecurity_codesigning).
bool checkOtherVersions(const std::string &framework,
                        const std::string &shown, bool deep,
                        const verify::Options &codeOptions,
                        const util::Bytes &requirement, CheckState &state,
                        std::vector<std::string> &progress, bool &valid,
                        std::string &error) {
  const std::string dir = util::joinPath(framework, "Versions");
  const std::string current =
      util::getRealPath(util::joinPath(dir, "Current"));
  std::vector<std::string> names;
  valid = true;

  if (!util::isDirectory(dir))
    return true;

  if (!util::listDirectory(dir, names)) {
    error = dir + ": cannot read the directory";
    return false;
  }

  for (const std::string &name : names) {
    const std::string path = util::joinPath(dir, name);

    if (util::isSymlink(path) || !util::isDirectory(path) ||
        name == "Current" || util::getRealPath(path) == current)
      continue;

    VerifyResult result;
    bool satisfied = false;
    std::string ignored;
    valid = checkNestedCode(framework, shown, name, deep, codeOptions,
                            requirement, state, result, satisfied,
                            ignored) &&
            satisfied && result.isValid();
    progress.insert(progress.end(), result.progress.begin(),
                    result.progress.end());

    if (!valid)
      return true;
  }

  return true;
}

// Checks the files that CodeResources seals and the nested code in them. As
// with Apple's codesign, all of it is checked; the first nested code that
// fails ends up in result.code and result.subcomponent.
bool checkContents(const Bundle &bundle, const std::string &shownContent,
                   bool deep, const verify::Options &codeOptions,
                   const util::Bytes &resources, CheckState &state,
                   VerifyResult &result, std::string &error) {
  // Symbolic links in place of Contents/ or Versions/Current/ can lead to the
  // same directory on any number of paths, which grows with a power of the
  // depth. One check is enough: if it fails, the whole bundle is not valid.
  const std::string &code = bundle.executablePath.empty()
                                ? bundle.infoPlistPath
                                : bundle.executablePath;
  const std::string key = util::getRealPath(bundle.contentDir) + '\0' +
                          util::getRealPath(code);
  const auto inserted = state.contents.emplace(key, false);
  bool &checked = inserted.first->second;

  if (!inserted.second) {
    if (!checked)
      error = shownContent + ": the bundle contains itself";

    return checked;
  }

  bool failed = false;

  const NestedCodeCheck nested = [&](const std::string &code,
                                     const util::Bytes &requirement,
                                     bool &satisfied, std::string &message) {
    const std::string shown = util::joinPath(
        shownContent, code.substr(bundle.contentDir.size() + 1));
    VerifyResult inner;

    if (!checkNestedCode(code, shown, std::string(), deep, codeOptions,
                         requirement, state, inner, satisfied, message))
      return false;

    result.progress.insert(result.progress.end(), inner.progress.begin(),
                           inner.progress.end());

    if (!satisfied)
      return true;

    const std::string suffix = ".framework";

    if (codeOptions.strict && inner.isValid() &&
        code.size() > suffix.size() &&
        !code.compare(code.size() - suffix.size(), suffix.size(), suffix)) {
      bool valid = false;

      if (!checkOtherVersions(code, shown, deep, codeOptions, requirement,
                              state, result.progress, valid, message))
        return false;

      if (!valid)
        inner.code.status = verify::BAD_FRAMEWORK_VERSION;
    }

    if (inner.isValid() || failed)
      return true;

    failed = true;
    result.code = inner.code;
    result.problems = inner.problems;
    result.nestedCodeModified = inner.nestedCodeModified;
    result.invalidSymlink = inner.invalidSymlink;
    result.subcomponent =
        inner.subcomponent.empty() ? shown : inner.subcomponent;
    return true;
  };

  ResourceOptions options;
  options.strict = codeOptions.strict;
  options.strictSymlinks = codeOptions.strictSymlinks;
  options.strictSideband = codeOptions.strictSideband;
  options.scopes = &state.scopes;

  // As Apple's codesign, which checks the resources once, for the first
  // architecture.
  for (const signature::CodeDirectory &directory :
       result.code.verified.front().getSignature().directories)
    options.hashTypes.push_back(directory.hashType);

  ResourceResult found;

  if (!checkCodeResources(bundle, resources, options, nested, found, error))
    return false;

  checked = true;

  if (failed)
    return true;

  if (found.status != verify::VALID) {
    result.code.status = found.status;
    result.code.detail = found.detail;
    return true;
  }

  result.nestedCodeModified = found.nestedCodeModified;
  result.invalidSymlink = found.invalidSymlink;

  for (const std::string &problem : found.problems) {
    const size_t colon = problem.find(": ");
    result.problems.push_back(
        problem.substr(0, colon + 2) +
        util::joinPath(shownContent, problem.substr(colon + 2)));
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

  if (result.code.status != verify::VALID)
    return true;

  if (!codeOptions.ignoreResources) {
    verify::Options nested = codeOptions;
    nested.external = nullptr;
    // Nested code need not have the architecture of -a. All of its
    // architectures are checked.
    nested.architecture.clear();
    CheckState state;

    if (!checkContents(bundle,
                       getShownContentDir(bundle, shownRoot, version), deep,
                       nested, resources, state, result, error))
      return false;
  }

  return !codeOptions.strict || !result.isValid() ||
         checkStructure(bundle, /*quick=*/false, result.code.status, error);
}

// Refuses a bundle that the verification would refuse for its structure.
bool checkSigningStructure(const Bundle &bundle, bool strict,
                           std::string &error) {
  verify::Status status = verify::VALID;

  if (strict) {
    if (!checkStructure(bundle, /*quick=*/true, status, error))
      return false;
  } else if (util::isSymlink(bundle.executablePath)) {
    // Its target would be signed and then be sealed as another file.
    status = verify::NOT_REGULAR_FILE;
  }

  if (status == verify::VALID)
    return true;

  error = verify::getMessage(status);
  return false;
}

// Removes what an older signature left in _CodeSignature/, as Apple's
// purgeMetaDirectory() (BundleDiskRep in libsecurity_codesigning) does.
bool removeOldFiles(const Bundle &bundle, bool strict, Changes &changes,
                    std::string &error) {
  const std::string directory =
      util::getDirName(bundle.getCodeResourcesPath());
  std::vector<platform::DirectoryEntry> entries;

  // Changes refuses a link.
  if (!util::isDirectory(directory) || util::isSymlink(directory))
    return true;

  if (!platform::listDirectory(directory, entries)) {
    error = directory + ": cannot read the directory";
    return false;
  }

  for (const platform::DirectoryEntry &entry : entries) {
    if (Changes::isTemporary(util::joinPath(directory, entry.name), error))
      return false;

    if (entry.type != platform::FILE_REGULAR) {
      if (strict) {
        error = verify::getMessage(verify::UNSEALED_ROOT);
        return false;
      }
    } else if (entry.name != "CodeResources" &&
               !(bundle.detached && isDetachedFile(entry.name))) {
      changes.remove(util::joinPath(directory, entry.name));
    }
  }

  return true;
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
           ? hasDetachedSignature(bundle) &&
                 !(readDetachedSignature(bundle, old, ignored) &&
                   old.isLinkerSigned())
           : readFirstSignature(bundle.executablePath, old, ignored) &&
                 !old.isLinkerSigned())) {
    error = "is already signed";
    return false;
  }

  if (!checkSigningStructure(bundle, options.strict, error) ||
      !checkMainSideband(bundle, options.sideband, error))
    return false;

  if (!options.deep && !options.sealUnsigned) {
    std::string unsignedFile;

    if (!findUnsignedFile(bundle, options.strict, unsignedFile, error))
      return false;

    if (!unsignedFile.empty()) {
      error = "code object is not signed at all\nIn subcomponent: " +
              util::getRealPath(unsignedFile);
      return false;
    }
  }

  // -D must not modify nested code. Seal its existing signature.
  if (options.deep && !options.output) {
    std::vector<std::string> nested;

    if (!findNestedCode(bundle, options.strict, nested, error))
      return false;

    // Apple's codesign signs nested code with all options of the outer
    // code, -i, -r and --entitlements included.
    SignOptions inner = options;
    inner.deep = false;
    inner.sealUnsigned = true;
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

  if (!buildCodeResources(bundle, getHashTypes(bundle, options.sign),
                          options.strict, nested, resources, error,
                          options.sideband))
    return false;

  if (!options.output) {
    if (!removeOldFiles(bundle, options.strict, changes, error))
      return false;

    changes.write(bundle.getCodeResourcesPath(), resources);
  }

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

  mainOptions.bundleName = bundle.getName();

  if (options.output) {
    if (!util::readRegularFile(bundle.executablePath, *options.output)) {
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

std::string readSignedIdentifier(const std::string &path) {
  signature::EmbeddedSignature embedded;
  std::string ignored;

  return readFirstSignature(path, embedded, ignored)
             ? embedded.getPrimary().identifier
             : std::string();
}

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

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

#include "bundle/changes.h"
#include "bundle/detached.h"
#include "bundle/resources.h"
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
#include "common/codesign/bundle/bundle.h"
#include "common/codesign/bundle/detached.h"
#include "common/codesign/bundle/structure.h"
#include "common/codesign/verify/directory.h"
#include "common/codesign/verify/requirement.h"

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
      verify::getBestDirectory(embedded, &blob);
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
    return {signature::HashTypeSHA256};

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

} // namespace bundle

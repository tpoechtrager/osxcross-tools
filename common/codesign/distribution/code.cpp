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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/codesign/distribution/code.h"

#include <cstring>

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/codesign/distribution/entitlements.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/entitlements.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/verify/directory.h"
#include "common/codesign/verify/macho.h"

namespace distribution {

namespace {

const char *const OIDDeveloperIDApplication = "1.2.840.113635.100.6.1.13";
const char *const OIDDeveloperIDCA = "1.2.840.113635.100.6.2.6";
constexpr uint32_t OldestSDK = 0x000a0900; // 10.9

verify::Status checkSigner(const signature::EmbeddedSignature &embedded,
                           cms::SignedData &data, std::string &error) {
  return verify::checkCMS(embedded, data, error,
                          [](const util::Bytes &) { return false; });
}

// Checks one architecture.
class SliceCheck {
public:
  SliceCheck(const std::string &path, const std::string &arch,
             const util::Bytes &slice, const macho::Image &image,
             const verify::RootPredicate &isAppleRoot, Report &report)
      : path(path), arch(arch), slice(slice), image(image),
        isAppleRoot(isAppleRoot), report(report) {}

  void run(const verify::Options &options) {
    checkSDK();
    const verify::Result result = verify::verifyMachO(slice, options);

    if (result.status == verify::NOT_SIGNED) {
      add(Unsigned);
      return;
    }

    if (result.status != verify::VALID) {
      std::vector<std::string> details;

      if (!result.detail.empty())
        details.push_back(result.detail);
      else if (const char *message = verify::getMessage(result.status))
        details.push_back(message);

      add(result.status == verify::EXPIRED     ? CertificateExpired
          : result.status == verify::UNTRUSTED ? WrongCertificate
                                               : InvalidSignature,
          details);
    }

    // The other rules also apply to a signature that is not valid, so that
    // all of them can be corrected at once.
    signature::EmbeddedSignature embedded;
    std::string error;

    if (!image.hasSignature ||
        !signature::readEmbeddedSignature(slice, image, embedded, error))
      return;

    checkEntitlements(embedded);

    if (verify::getBestDirectory(embedded).flags & signature::FlagAdhoc) {
      add(embedded.isLinkerSigned() ? LinkerSigned : Adhoc);
      return;
    }

    checkCertificates(embedded);
    checkRuntime(embedded);
  }

private:
  void add(const Rule &rule, const std::vector<std::string> &details =
                                 std::vector<std::string>()) {
    report.add(rule, path, arch, details);
  }

  void checkSDK() {
    // Files of other platforms have no macOS SDK.
    if (image.buildVersions.empty())
      add(UnknownSDK);

    for (const macho::BuildVersion &version : image.buildVersions) {
      if (version.platform != macho::PlatformMacOS)
        continue;

      if (version.sdk == 0)
        add(UnknownSDK);
      else if (version.sdk < OldestSDK)
        add(OldSDK, {"SDK " + std::to_string(version.sdk >> 16) + "." +
                     std::to_string((version.sdk >> 8) & 0xff)});
    }
  }

  void checkCertificates(const signature::EmbeddedSignature &embedded) {
    cms::SignedData data;
    std::string error;

    // Otherwise the verification has reported it.
    if (checkSigner(embedded, data, error) != verify::VALID)
      return;

    const x509::Certificate &signer = data.chain.front();

    if (!signer.extensions.count(OIDDeveloperIDApplication) ||
        data.chain.size() < 2 ||
        !data.chain[1].extensions.count(OIDDeveloperIDCA) ||
        !isAppleRoot(data.chain.back().der))
      add(WrongCertificate, {signer.commonName});

    if (data.timestampChain.empty())
      add(NoTimestamp);
    else if (!isAppleRoot(data.timestampChain.back().der))
      add(TimestampAuthority, {data.timestampChain.front().commonName});
  }

  void checkRuntime(const signature::EmbeddedSignature &embedded) {
    const uint32_t platform = image.getPlatform();

    if (image.fileType == macho::FileTypeExecute &&
        (platform == 0 || platform == macho::PlatformMacOS ||
         platform == macho::PlatformMacCatalyst)) {
      if (!(verify::getBestDirectory(embedded).flags & signature::FlagRuntime))
        add(NoHardenedRuntime);
    } else if (image.fileType == macho::FileTypeExecute ||
               image.fileType == macho::FileTypeDylinker ||
               image.fileType == macho::FileTypeKextBundle) {
      add(RuntimeNotChecked);
    }
  }

  void checkEntitlements(const signature::EmbeddedSignature &embedded) {
    bool debug = false;
    bool plugins = false;

    for (const blob::Entry &entry : embedded.blobs) {
      const bool xml = entry.type == signature::SlotEntitlements;

      if ((!xml && entry.type != signature::SlotDEREntitlements) ||
          entry.payload.size() < 8)
        continue;

      const util::Bytes content(entry.payload.begin() + 8,
                                entry.payload.end());
      plist::Value entitlements;
      std::string problem;

      if (xml) {
        if (!checkEntitlementsFormat(content, problem))
          add(EntitlementsFormat, {problem});

        plist::parse(util::toString(content), entitlements);
      } else if (!signature::decodeEntitlements(content, entitlements,
                                                problem)) {
        continue;
      }

      debug = debug ||
              isEntitlementSet(entitlements,
                               "com.apple.security.get-task-allow");
      plugins =
          plugins ||
          isEntitlementSet(entitlements,
                           "com.apple.security.cs.disable-library-validation");
    }

    if (debug && image.fileType == macho::FileTypeExecute)
      add(plugins ? GetTaskAllowPlugins : GetTaskAllow);
  }

  const std::string &path;
  const std::string arch;
  const util::Bytes &slice;
  const macho::Image &image;
  const verify::RootPredicate &isAppleRoot;
  Report &report;
};

bool isStaticLibrary(const util::Bytes &data) {
  return data.size() >= 8 && memcmp(data.data(), "!<arch>\n", 8) == 0;
}

// LLVM bitcode with or without its wrapper: an object file of link-time
// optimization.
bool isBitcode(const util::Bytes &data) {
  return data.size() >= 4 && (memcmp(data.data(), "BC\xc0\xde", 4) == 0 ||
                              memcmp(data.data(), "\xde\xc0\x17\x0b", 4) == 0);
}

} // unnamed namespace

verify::Options getVerifyOptions() {
  verify::Options options;
  options.strictSymlinks = true;
  options.assumeSystemFiles = true;
  options.strictSideband = true;
  options.verifyCMS = [](const signature::EmbeddedSignature &embedded,
                         std::vector<requirements::Certificate> &certificates,
                         std::string &error) {
    cms::SignedData data;
    const verify::Status status = checkSigner(embedded, data, error);

    if (status == verify::VALID)
      certificates = verify::convertChain(data.chain);

    return status;
  };
  return options;
}

void checkMachO(const std::string &path, const util::Bytes &data,
                const util::Bytes *infoPlist,
                const verify::RootPredicate &isAppleRoot, Report &report) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error)) {
    report.add(DamagedFile, path, std::string(), {error});
    return;
  }

  verify::Options options = getVerifyOptions();
  options.ignoreResources = true;

  if (infoPlist) {
    options.hasInfoPlist = true;
    options.infoPlist = *infoPlist;
  }

  const size_t errors = report.count(LEVEL_ERROR);
  bool isCode = false;

  for (const macho::Slice &entry : container.slices) {
    const std::string arch =
        macho::getArchName(entry.cpuType, entry.cpuSubtype);
    const util::Bytes slice(
        data.begin() + static_cast<std::ptrdiff_t>(entry.offset),
        data.begin() + static_cast<std::ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;

    if (isStaticLibrary(slice)) {
      report.add(StaticLibraries, path, arch);
    } else if (isBitcode(slice)) {
      report.add(ObjectFiles, path, arch);
    } else if (!macho::parseImage(slice, image, error)) {
      report.add(DamagedFile, path, arch, {error});
    } else if (image.fileType == macho::FileTypeObject) {
      report.add(ObjectFiles, path, arch);
    } else if (image.fileType == macho::FileTypeDSYM) {
      report.add(DebugInformation, path, arch);
    } else {
      isCode = true;
      SliceCheck(path, arch, slice, image, isAppleRoot, report).run(options);
    }
  }

  if (!isCode)
    return;

  ++report.codeFiles;

  // What is wrong with the file as a whole, such as different team IDs.
  if (container.fat && report.count(LEVEL_ERROR) == errors) {
    const verify::Result result = verify::verifyMachO(data, options);

    if (result.status != verify::VALID)
      report.add(InvalidSignature, path, std::string(), {result.detail});
  }
}

} // namespace distribution

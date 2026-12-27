/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include "exporting/output.h"

#include <cerrno>
#include <cstdio>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/zip-writer.h"
#include "common/formats/package/output.h"

namespace exporting {

namespace {

bool addTree(archive::ZipWriter &zip, const std::string &root,
             const std::string &relative, int64_t time, std::string &error) {
  const std::string dir =
      relative.empty() ? root : util::joinPath(root, relative);
  std::vector<std::string> names;

  if (!util::listDirectory(dir, names)) {
    error = "unable to read the directory " + dir;
    return false;
  }

  for (const std::string &name : names) {
    const std::string entry =
        relative.empty() ? name : util::joinPath(relative, name);
    const std::string path = util::joinPath(root, entry);
    platform::FileInfo info;

    if (!platform::getFileInfo(path, false, info)) {
      error = "unable to read " + path;
      return false;
    }

    if (info.type == platform::FILE_SYMLINK) {
      std::string target;

      if (!util::readLink(path, target) ||
          !zip.addSymlink(entry, target, time, error))
        return false;
    } else if (info.type == platform::FILE_DIRECTORY) {
      if (!zip.addDirectory(entry, info.mode & 07777, time, error) ||
          !addTree(zip, root, entry, time, error))
        return false;
    } else {
      archive::FileSource source;

      if (!source.open(path, error) ||
          !zip.addFile(entry, info.mode & 07777, time, source, error))
        return false;
    }
  }

  return true;
}

void setString(plist::Value &dictionary, const std::string &key,
               const std::string &value) {
  dictionary.set(key, plist::makeString(value));
}

plist::Value makeStrings(const std::vector<std::string> &texts) {
  plist::Value array = plist::makeArray();

  for (const std::string &text : texts)
    array.append(plist::makeString(text));

  return array;
}

// The certificate of a signature as Xcode's summary names it.
plist::Value describeCertificate(const util::Bytes &der) {
  plist::Value result = plist::makeDict();
  x509::Certificate certificate;
  std::string error;

  if (der.empty() || !x509::parseCertificate(der, certificate, error)) {
    setString(result, "SHA1", "");
    setString(result, "dateExpires", "");
    setString(result, "type", "Sign to Run Locally");
    return result;
  }

  const util::CivilTime expires = util::toCivilTime(certificate.notAfter);
  char date[32];
  snprintf(date, sizeof(date), "%04d-%02d-%02d",
           static_cast<int>(expires.year), expires.month, expires.day);
  setString(result, "SHA1", x509::getFingerprint(certificate));
  setString(result, "dateExpires", date);
  setString(result, "type",
            certificate.commonName.substr(0, certificate.commonName.find(':')));
  return result;
}

plist::Value describeProduct(const SignedProduct &product,
                             const std::string &team) {
  plist::Value result = plist::makeDict();
  result.set("architectures", makeStrings(product.info.archs));
  setString(result, "buildNumber", product.info.build);
  result.set("certificate",
             describeCertificate(product.signature.certificate));
  setString(result, "name", util::getBaseName(product.path));

  if (product.provisioned) {
    plist::Value profile = plist::makeDict();
    setString(profile, "name", product.profile.name);
    setString(profile, "UUID", product.profile.uuid);
    result.set("profile", profile);
  }

  plist::Value identity = plist::makeDict();
  setString(identity, "id", team);
  setString(identity, "name", "");
  result.set("team", identity);
  setString(result, "versionNumber", product.info.version);
  return result;
}

} // unnamed namespace

bool writeZip(const std::string &root, const std::string &path, int64_t time,
              std::string &error) {
  package::PackageOutput output(path,
                                std::vector<std::pair<uint64_t, uint64_t> >());
  archive::ZipWriter zip(output);

  if (!addTree(zip, root, std::string(), time, error) || !zip.finish(error) ||
      !output.commit(error)) {
    if (!output.getError().empty())
      error = output.getError();

    return false;
  }

  return true;
}

plist::Value makeSummary(const std::string &name, const SignResult &result) {
  plist::Value app = describeProduct(result.products.back(), result.team);
  plist::Value embedded = plist::makeArray();

  for (size_t i = 0; i + 1 < result.products.size(); ++i)
    embedded.append(describeProduct(result.products[i], result.team));

  if (embedded.size() > 0)
    app.set("embeddedBinaries", embedded);

  plist::Value apps = plist::makeArray();
  apps.append(app);
  plist::Value summary = plist::makeDict();
  summary.set(name, apps);
  return summary;
}

plist::Value makeResolvedOptions(const ExportOptions &options,
                                 const SignResult &result) {
  plist::Value value = plist::makeDict();
  setString(value, "destination", "export");
  setString(value, "method", options.methodName);
  plist::Value profiles = plist::makeDict();

  for (const SignedProduct &product : result.products) {
    if (product.provisioned)
      setString(profiles, product.info.bundleID, product.profile.name);
  }

  if (profiles.size() > 0)
    value.set("provisioningProfiles", profiles);

  if (!options.signingCertificate.empty())
    setString(value, "signingCertificate", options.signingCertificate);

  if (!options.installerCertificate.empty())
    setString(value, "installerSigningCertificate",
              options.installerCertificate);

  setString(value, "signingStyle", "manual");
  value.set("stripSwiftSymbols",
            plist::makeBoolean(options.stripSwiftSymbols));
  setString(value, "teamID", result.team);
  setString(value, "thinning", "<none>");

  if (!options.iCloudEnvironment.empty())
    setString(value, "iCloudContainerEnvironment", options.iCloudEnvironment);

  if (options.hasManifest) {
    plist::Value manifest = plist::makeDict();
    setString(manifest, "appURL", options.appURL);
    setString(manifest, "displayImageURL", options.displayImageURL);
    setString(manifest, "fullSizeImageURL", options.fullSizeImageURL);
    value.set("manifest", manifest);
  }

  return value;
}

plist::Value makeManifest(const ExportOptions &options,
                          const BundleInfo &info, const std::string &title) {
  const struct {
    const char *kind;
    const std::string &url;
  } files[] = {{"software-package", options.appURL},
               {"display-image", options.displayImageURL},
               {"full-size-image", options.fullSizeImageURL}};
  plist::Value assets = plist::makeArray();

  for (const auto &file : files) {
    plist::Value asset = plist::makeDict();
    setString(asset, "kind", file.kind);
    setString(asset, "url", file.url);
    assets.append(asset);
  }

  plist::Value metadata = plist::makeDict();
  setString(metadata, "bundle-identifier", info.bundleID);
  setString(metadata, "bundle-version", info.version);
  setString(metadata, "kind", "software");
  setString(metadata, "platform-identifier",
            "com.apple.platform." + info.sdkPlatform);
  setString(metadata, "title", title);
  plist::Value item = plist::makeDict();
  item.set("assets", assets);
  item.set("metadata", metadata);
  plist::Value items = plist::makeArray();
  items.append(item);
  plist::Value manifest = plist::makeDict();
  manifest.set("items", items);
  return manifest;
}

bool publish(const std::string &from, const std::string &to,
             const std::string &backup, bool &keepBackup, std::string &error,
             const Rename &move) {
  const Rename rename = move ? move : Rename(::rename);
  keepBackup = false;
  std::vector<std::string> names;

  if (!util::listDirectory(from, names)) {
    error = "unable to read the directory " + from;
    return false;
  }

  // What is replaced is checked before anything is moved.
  for (const std::string &name : names) {
    const std::string target = util::joinPath(to, name);

    if (util::isSymlink(target) ||
        (util::isDirectory(target) && !util::endsWith(name, ".app"))) {
      error = target + " is in the way and is not replaced";
      return false;
    }
  }

  std::vector<std::string> done;
  std::vector<std::string> saved;

  for (const std::string &name : names) {
    const std::string target = util::joinPath(to, name);

    if (util::pathExists(target)) {
      if (rename(target.c_str(), util::joinPath(backup, name).c_str()) != 0)
        break;

      saved.push_back(name);
    }

    if (rename(util::joinPath(from, name).c_str(), target.c_str()) != 0)
      break;

    done.push_back(name);
  }

  if (done.size() == names.size())
    return true;

  error = "unable to write into " + to + ": " +
          platform::getErrorMessage(errno);

  for (const std::string &name : done) {
    if (!util::removeTree(util::joinPath(to, name)))
      error += "\n" + util::joinPath(to, name) + " is a new file that could "
                                                 "not be removed";
  }

  for (const std::string &name : saved) {
    const std::string kept = util::joinPath(backup, name);

    if (rename(kept.c_str(), util::joinPath(to, name).c_str()) != 0) {
      keepBackup = true;
      error += "\n" + util::joinPath(to, name) +
               " could not be restored, it is kept in " + kept;
    }
  }

  return false;
}

} // namespace exporting

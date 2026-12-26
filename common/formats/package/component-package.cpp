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

#include "common/formats/package/component-package.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/bom.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/package/scripts.h"

namespace package {

namespace {

const int ZlibLevel = 9;
// Each thread of the pbzx writer needs about 130 MiB.
const unsigned MaxPbzxThreads = 4;

// The payload in the compression of the settings.
bool packPayload(const ComponentSettings &settings, compress::Sink &output,
                 PayloadContents &contents, std::string &error) {
  if (settings.compression == PAYLOAD_PBZX) {
    archive::PbzxWriter pbzx(
        output, std::min(platform::getCpuCount(), MaxPbzxThreads));
    return writePayload(*settings.payload, settings.payloadSettings, pbzx,
                        contents, error) &&
           pbzx.finish(error);
  }

  compress::GzipStream gzip(compress::GzipDefaultLevel, output);
  return writePayload(*settings.payload, settings.payloadSettings, gzip,
                      contents, error) &&
         gzip.finish(error);
}

std::string sha1Of(const std::vector<uint8_t> &data) {
  return util::toHex(crypto::hash(crypto::SHA1, data));
}

bool hasScript(const Tree &tree, const std::string &name) {
  for (size_t i = 1; i < tree.entries.size(); ++i)
    if (tree.entries[i].parent == 0 && tree.entries[i].name == name)
      return true;

  return false;
}

// Each script that the settings name for a component must be in the scripts
// folder; Apple's pkgbuild does not look.
bool checkScripts(const std::vector<PackageScript> &list, const Tree *tree,
                  std::string &error) {
  for (const PackageScript &script : list) {
    bool found = false;

    for (size_t i = 1; tree && i < tree->entries.size(); ++i)
      found = found || (tree->entries[i].info.path == script.file.substr(2) &&
                        tree->entries[i].info.type != platform::FILE_DIRECTORY);

    if (!found) {
      error = "the script \"" + printablePath(script.file) +
              "\" of the component " + script.componentId +
              (tree ? " is not in the scripts folder"
                    : " needs a scripts folder");
      return false;
    }
  }

  return true;
}

} // unnamed namespace

bool ComponentPackage::prepare(const ComponentSettings &settings,
                               const std::string &stagingDirectory,
                               const platform::SignalBlock &block,
                               std::string &error) {
  info = settings.info;
  members.clear();

  if (!checkScripts(info.preinstall, settings.scripts, error) ||
      !checkScripts(info.postinstall, settings.scripts, error))
    return false;

  if (settings.payload &&
      !addPayload(settings, stagingDirectory, block, error))
    return false;

  if (settings.scripts && !addScripts(settings, error))
    return false;

  std::string document;

  if (!writePackageInfo(info, document, error))
    return false;

  return addCompressed("PackageInfo",
                       std::vector<uint8_t>(document.begin(), document.end()),
                       error);
}

bool ComponentPackage::addPayload(const ComponentSettings &settings,
                                  const std::string &stagingDirectory,
                                  const platform::SignalBlock &block,
                                  std::string &error) {
  const std::shared_ptr<StagedFile> staged =
      std::make_shared<StagedFile>(block);

  if (!staged->create(stagingDirectory, error))
    return false;

  PayloadContents contents;

  if (!packPayload(settings, *staged, contents, error) ||
      !staged->finish(error))
    return false;

  std::vector<uint8_t> bom;

  if (!archive::writeBom(contents.bom, contents.totals, bom, error) ||
      !addCompressed("Bom", bom, error))
    return false;

  Member member;
  member.name = "Payload";
  member.stored = {staged->size(), staged->size(), "application/octet-stream",
                   staged->sha1(), staged->sha1()};
  member.file = staged;
  members.push_back(member);

  info.hasPayload = true;
  info.numberOfFiles = contents.numberOfFiles;
  info.installKBytes = contents.installKBytes;
  return true;
}

bool ComponentPackage::addScripts(const ComponentSettings &settings,
                                  std::string &error) {
  const Tree &tree = *settings.scripts;
  std::vector<uint8_t> packed;

  if (!packScripts(tree, 0, packed, error, settings.payloadSettings.maxTime))
    return false;

  if (hasScript(tree, "preinstall"))
    info.preinstall.push_back({"./preinstall", "", "600"});

  if (hasScript(tree, "postinstall"))
    info.postinstall.push_back({"./postinstall", "", "600"});

  addPlain("Scripts", std::move(packed));
  return true;
}

// A member that is stored as one zlib stream, which XAR calls "x-gzip".
bool ComponentPackage::addCompressed(const std::string &name,
                                     const std::vector<uint8_t> &data,
                                     std::string &error) {
  std::vector<uint8_t> packed;

  if (!compress::encodeZlib(ZlibLevel, data.data(), data.size(), packed,
                            error))
    return false;

  Member member;
  member.name = name;
  member.stored = {packed.size(), data.size(), "application/x-gzip",
                   sha1Of(packed), sha1Of(data)};
  member.bytes =
      std::make_shared<const std::vector<uint8_t> >(std::move(packed));
  members.push_back(member);
  return true;
}

void ComponentPackage::addPlain(const std::string &name,
                                std::vector<uint8_t> data) {
  Member member;
  member.name = name;
  const std::string sha1 = sha1Of(data);
  member.stored = {data.size(), data.size(), "application/octet-stream", sha1,
                   sha1};
  member.bytes = std::make_shared<const std::vector<uint8_t> >(std::move(data));
  members.push_back(member);
}

void ComponentPackage::addTo(archive::XarWriter &writer, xml::Element &parent,
                             uint64_t &nextId) const {
  std::vector<xml::Element> files;

  for (const Member &member : members) {
    uint64_t offset;

    if (member.file) {
      const std::shared_ptr<const StagedFile> staged = member.file;
      offset = writer.addData(
          member.stored.length,
          [staged](compress::Sink &output, std::string &error) {
            return staged->copyTo(output, error);
          });
    } else {
      offset = writer.addData(*member.bytes);
    }

    xml::Element file = archive::makeXarElement("file");
    file.attributes.push_back({"id", std::to_string(nextId++)});
    file.children.push_back(
        archive::makeXarData("data", member.stored, offset));
    file.children.push_back(archive::makeXarElement("type", "file"));
    file.children.push_back(archive::makeXarElement("name", member.name));
    files.push_back(std::move(file));
  }

  // The table lists the members last to first, as Apple's packages do.
  for (size_t i = files.size(); i-- > 0;)
    parent.children.push_back(std::move(files[i]));
}

bool readComponentPackageInfo(const std::string &path, PackageInfo &info,
                              std::string &error) {
  archive::FileSource source;
  archive::XarReader reader;

  if (!source.open(path, error) || !reader.open(source, error))
    return false;

  const archive::XarFile *member = reader.find("PackageInfo");

  if (!member || member->size > MaxPackageInfoSize) {
    error = "no component package";
    return false;
  }

  compress::MemorySink document;
  return reader.readData(*member, document, error) &&
         readPackageInfo(document.bytes, info, error);
}

} // namespace package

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

#include "common/formats/package/distribution.h"

#include <set>

#include "common/base/xml/writer.h"

namespace package {

namespace {

const char *const DefaultArchitectures[] = {"x86_64", "arm64"};

typedef std::vector<std::pair<std::string, std::string> > Attributes;

xml::Element makeElement(const std::string &name,
                         const Attributes &attributes = Attributes(),
                         const std::string &text = std::string()) {
  xml::Element element;
  element.name = name;
  element.attributes = attributes;
  element.text = text;
  return element;
}

void add(xml::Element &parent, xml::Element child) {
  parent.children.push_back(std::move(child));
}

// An attribute, if it has a value.
void addAttribute(xml::Element &element, const std::string &name,
                  const std::string &value) {
  if (!value.empty())
    element.attributes.push_back({name, value});
}

std::string join(const std::vector<std::string> &values) {
  std::string text;

  for (const std::string &value : values)
    text += (text.empty() ? "" : ",") + value;

  return text;
}

// A <bundle> of a <bundle-version> or of <required-bundles>.
xml::Element makeBundle(const PlistString &shortVersion,
                        const PlistString &version, const std::string &id,
                        const PlistString &path) {
  xml::Element bundle = makeElement("bundle");

  if (shortVersion.present)
    bundle.attributes.push_back(
        {"CFBundleShortVersionString", shortVersion.text});

  if (version.present)
    bundle.attributes.push_back({"CFBundleVersion", version.text});

  bundle.attributes.push_back({"id", id});

  if (path.present)
    bundle.attributes.push_back({"path", path.text});

  return bundle;
}

xml::Element makeProduct(const DistributionSettings &settings) {
  xml::Element product = makeElement("product");
  addAttribute(product, "id", settings.productId);
  addAttribute(product, "version", settings.productVersion);
  return product;
}

xml::Element makeVolumeCheck(const DistributionSettings &settings) {
  xml::Element check = makeElement("volume-check");

  if (!settings.os.ranges.empty()) {
    xml::Element versions = makeElement("allowed-os-versions");

    for (const OsRange &range : settings.os.ranges) {
      xml::Element version = makeElement("os-version", {{"min", range.min}});
      addAttribute(version, "before", range.before);
      add(versions, std::move(version));
    }

    add(check, std::move(versions));
  }

  const Requirements &requirements = settings.requirements;

  if (!requirements.bundles.empty()) {
    xml::Element required = makeElement(
        "required-bundles",
        {{"all", requirements.allBundles ? "true" : "false"}});

    for (const RequiredBundle &bundle : requirements.bundles) {
      xml::Element element = makeBundle(bundle.shortVersion, bundle.version,
                                        bundle.id, bundle.path);
      element.attributes.push_back(
          {"search", bundle.search ? "true" : "false"});
      add(required, std::move(element));
    }

    add(check, std::move(required));
  }

  return check;
}

xml::Element makeInstallationCheck(const Requirements &requirements) {
  xml::Element check = makeElement("installation-check");

  if (!requirements.ram.empty())
    add(check, makeElement("ram", {{"min-gb", requirements.ram}}));

  xml::Element graphics = makeElement("required-graphics");

  if (requirements.singleGraphicsDevice)
    graphics.attributes.push_back({"single-device", "true"});

  const std::pair<const char *, const std::string &> devices[] = {
      {"required-gl-renderer", requirements.glRenderer},
      {"required-cl-device", requirements.clDevice},
      {"required-metal-device", requirements.metalDevice}};

  for (const auto &device : devices) {
    if (!device.second.empty())
      add(graphics, makeElement(device.first, Attributes(), device.second));
  }

  if (!graphics.children.empty())
    add(check, std::move(graphics));

  if (!requirements.sysctl.empty()) {
    xml::Element hardware = makeElement("hardware-properties");
    add(hardware, makeElement("sysctl-requirements", Attributes(),
                              requirements.sysctl));
    add(check, std::move(hardware));
  }

  return check;
}

// The id of the choice that holds those of the packages.
std::string getTopChoiceId(const DistributionSettings &settings) {
  return settings.ui.empty() ? "default" : settings.ui;
}

// The identifiers as ids of pkg-refs and choices.
std::vector<std::string> makeIds(const DistributionSettings &settings,
                                 std::vector<std::string> &duplicates) {
  const std::string prefix = settings.ui.empty() ? "" : settings.ui + "-";
  std::set<std::string> used = {getTopChoiceId(settings)};
  std::set<std::string> identifiers;
  std::vector<std::string> ids;

  for (const DistributionPackage &package : settings.packages) {
    std::string id = prefix + package.identifier;

    for (unsigned i = 1; used.count(id); ++i)
      id = prefix + package.identifier + "-" + std::to_string(i);

    if (!identifiers.insert(package.identifier).second)
      duplicates.push_back(package.identifier);

    used.insert(id);
    ids.push_back(id);
  }

  return ids;
}

// 'renamed': the id is not the one that the identifier gives.
void addPackageChoice(xml::Element &root, const DistributionPackage &package,
                      const std::string &id, bool renamed) {
  xml::Element choice = makeElement("choice", {{"id", id}});
  addAttribute(choice, "title", package.title);
  choice.attributes.push_back({"visible", "false"});
  addAttribute(choice, "customLocation", package.location);
  add(choice, makeElement("pkg-ref", {{"id", id}}));
  add(root, std::move(choice));

  xml::Element reference = makeElement(
      "pkg-ref",
      {{"id", id}, {"version", package.version}, {"onConclusion", "none"}});

  if (package.hasContents) {
    if (renamed)
      reference.attributes.push_back(
          {"packageIdentifier", package.identifier});

    reference.attributes.push_back(
        {"installKBytes", std::to_string(package.installKBytes)});
    reference.attributes.push_back({"updateKBytes", "0"});
  }

  reference.text = (package.hasContents ? "#" : "") +
                   encodeReference(package.file);
  add(root, std::move(reference));
}

} // unnamed namespace

std::string encodeReference(const std::string &name) {
  static const char *const Digits = "0123456789ABCDEF";
  static const std::string Plain = "-._~!$&'()*+,;=:@";
  std::string encoded;

  for (char c : name) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
        (byte >= '0' && byte <= '9') || Plain.find(c) != std::string::npos) {
      encoded += c;
    } else {
      encoded += '%';
      encoded += Digits[byte >> 4];
      encoded += Digits[byte & 0xf];
    }
  }

  return encoded;
}

xml::Element makeBundleVersion(const std::vector<BundleRecord> &bundles) {
  xml::Element list = makeElement("bundle-version");

  for (const BundleRecord &bundle : bundles) {
    const std::string path = bundle.path.compare(0, 2, "./") == 0
                                 ? bundle.path.substr(2)
                                 : bundle.path;
    add(list,
        makeBundle(bundle.shortVersion, bundle.version, bundle.id, path));
  }

  return list;
}

bool writeDistribution(const DistributionSettings &settings,
                       std::string &document,
                       std::vector<std::string> &duplicates,
                       std::string &error) {
  const std::vector<std::string> ids = makeIds(settings, duplicates);
  const bool hasProduct =
      !settings.productId.empty() || !settings.productVersion.empty();
  xml::Element root = makeElement("installer-gui-script");

  for (size_t i = 0; i < ids.size(); ++i) {
    const DistributionPackage &package = settings.packages[i];
    xml::Element reference = makeElement("pkg-ref", {{"id", ids[i]}});

    if (package.hasContents)
      add(reference, makeBundleVersion(package.bundles));

    add(root, std::move(reference));
  }

  if (settings.fromComponent && hasProduct)
    add(root, makeProduct(settings));

  if (!settings.title.empty())
    add(root, makeElement("title", Attributes(), settings.title));

  const std::vector<std::string> architectures =
      !settings.requirements.architectures.empty()
          ? settings.requirements.architectures
          : !settings.architectures.empty()
                ? settings.architectures
                : std::vector<std::string>(std::begin(DefaultArchitectures),
                                           std::end(DefaultArchitectures));
  add(root, makeElement("options", {{"customize", "never"},
                                    {"require-scripts", "false"},
                                    {"hostArchitectures",
                                     join(architectures)}}));

  if (settings.requirements.home)
    add(root, makeElement("domains", {{"enable_localSystem", "true"},
                                      {"enable_anywhere", "true"},
                                      {"enable_currentUserHome", "true"}}));

  xml::Element volumeCheck = makeVolumeCheck(settings);
  xml::Element installationCheck =
      makeInstallationCheck(settings.requirements);
  const bool hasVolumeCheck = !volumeCheck.children.empty();
  const bool hasInstallationCheck = !installationCheck.children.empty();

  // A volume check that only the graphics requirements ask for comes last.
  if (hasVolumeCheck && !settings.os.fromFloorsOnly)
    add(root, volumeCheck);

  if (hasInstallationCheck)
    add(root, std::move(installationCheck));

  const std::string top = getTopChoiceId(settings);
  xml::Element outline = makeElement("choices-outline");
  addAttribute(outline, "ui", settings.ui);
  xml::Element line = makeElement("line", {{"choice", top}});

  for (const std::string &id : ids)
    add(line, makeElement("line", {{"choice", id}}));

  add(outline, std::move(line));
  add(root, std::move(outline));

  xml::Element choice = makeElement("choice", {{"id", top}});
  addAttribute(choice, "title", settings.title);

  addAttribute(choice, "versStr", settings.componentVersion);

  add(root, std::move(choice));

  const std::string prefix = settings.ui.empty() ? "" : settings.ui + "-";

  for (size_t i = 0; i < ids.size(); ++i)
    addPackageChoice(root, settings.packages[i], ids[i],
                     ids[i] != prefix + settings.packages[i].identifier);

  if (hasVolumeCheck && settings.os.fromFloorsOnly)
    add(root, std::move(volumeCheck));

  if (!settings.fromComponent && hasProduct)
    add(root, makeProduct(settings));

  root.attributes.push_back(
      {"minSpecVersion",
       hasVolumeCheck || hasInstallationCheck ? "2" : "1"});

  xml::WriteSettings layout;
  layout.indent = "    ";
  layout.declaration = false;
  layout.cdata = {"required-gl-renderer", "required-cl-device",
                  "required-metal-device", "sysctl-requirements"};
  std::string text = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";

  if (!xml::write(root, layout, text, error)) {
    error = "cannot write the Distribution: " + error;
    return false;
  }

  text.pop_back(); // productbuild ends without a line feed
  document = std::move(text);
  return true;
}

} // namespace package

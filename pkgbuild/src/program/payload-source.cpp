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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include "program/payload-source.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"
#include "common/formats/package/component-properties.h"
#include "common/formats/package/output.h"
#include "program/messages.h"

namespace program {

namespace {

const uint64_t MaxPropertyListSize = 16 << 20;

// Whether XML can hold 'text': UTF-8 without the control characters that it
// does not allow.
bool isXMLText(const std::string &text) {
  for (char c : text) {
    if (static_cast<unsigned char>(c) < 0x20 && c != '\t' && c != '\n' &&
        c != '\r')
      return false;
  }

  return util::isUTF8(text);
}

bool collect(const std::string &folder, const package::TreeRules &rules,
             package::Tree &tree, std::ostream &err, std::string &error) {
  std::string refusal;

  if (!package::collectTree(folder, rules, tree, refusal, error)) {
    if (!refusal.empty())
      error = refusal;

    return false;
  }

  printWarnings(tree, err);
  return true;
}

// The bundles of the folder of --root.
bool findRootBundles(const Options &options, const package::TreeRules &rules,
                     package::Tree &tree,
                     std::vector<package::Bundle> &bundles, std::ostream &out,
                     std::ostream &err, std::string &error) {
  if (!collect(options.root, rules, tree, err, error))
    return false;

  if (!options.quiet && options.componentPropertyList.empty())
    out << "pkgbuild: Inferring bundle components from contents of "
        << options.root << "\n";

  return package::findBundles(tree, bundles, error);
}

bool readPropertyList(const std::string &path,
                      std::vector<package::ComponentProperties> &list,
                      std::string &error) {
  platform::FileReader reader;

  if (!reader.open(path) || reader.getSize() > MaxPropertyListSize) {
    error = "cannot read the component property list \"" + path + "\"";
    return false;
  }

  std::string data(static_cast<size_t>(reader.getSize()), '\0');
  size_t count = 0;

  if (!data.empty() &&
      (!reader.read(0, &data[0], data.size(), count) || count != data.size())) {
    error = "cannot read the component property list \"" + path + "\"";
    return false;
  }

  return package::readComponentProperties(data, list, error);
}

void printComponents(const std::vector<package::ComponentProperties> &list,
                     std::ostream &out) {
  for (const package::ComponentProperties &properties : list) {
    out << "pkgbuild: Adding component at " << properties.path << "\n";
    printComponents(properties.children, out);
  }
}

} // unnamed namespace

bool readRoot(const Options &options, const package::TreeRules &rules,
              PayloadSource &source, package::PackageInfo &info,
              std::ostream &out, std::ostream &err, std::string &error) {
  std::vector<package::Bundle> bundles;

  if (!findRootBundles(options, rules, source.tree, bundles, out, err, error))
    return false;

  std::vector<package::ComponentProperties> list;

  if (options.componentPropertyList.empty()) {
    list = package::defaultComponentProperties(bundles);
  } else {
    if (!options.quiet)
      out << "pkgbuild: Reading components from "
          << options.componentPropertyList << "\n";

    if (!readPropertyList(options.componentPropertyList, list, error))
      return false;
  }

  if (!options.quiet)
    printComponents(list, out);

  return package::applyComponentProperties(list, source.tree, bundles, info,
                                           error);
}

bool readComponents(const Options &options, const package::TreeRules &rules,
                    PayloadSource &source, package::PackageInfo &info,
                    std::ostream &out, std::ostream &err, std::string &error) {
  package::ComponentLocations locations;
  std::string refusal;

  if (!package::locateComponents(options.components, locations, refusal,
                                 error) ||
      !package::collectComponentTree(locations, rules, source.tree, refusal,
                                     error)) {
    if (!refusal.empty())
      error = refusal;

    return false;
  }

  printWarnings(source.tree, err);
  std::vector<package::Bundle> bundles, named;

  if (!package::findBundles(source.tree, bundles, error))
    return false;

  for (size_t i = 0; i < locations.paths.size(); ++i) {
    if (!options.quiet)
      out << "pkgbuild: Adding component at "
          << platform::getAbsolutePath(options.components[i]) << "\n";

    const auto found = std::find_if(
        bundles.begin(), bundles.end(), [&](const package::Bundle &bundle) {
          return bundle.path == locations.paths[i];
        });

    if (found == bundles.end()) {
      error = "path \"" + options.components[i] +
              "\" is not a valid bundle component";
      return false;
    }

    named.push_back(*found);
  }

  source.installLocation = locations.root;
  source.hasSingleComponent = named.size() == 1;

  if (source.hasSingleComponent)
    source.component = named.front();

  if (!options.quiet && !options.hasInstallLocation)
    out << "pkgbuild: Inferred install-location of " << locations.root << "\n";

  package::addComponentBundles(named, info);
  return true;
}

bool analyzeRoot(const Options &options, const package::TreeRules &rules,
                 std::ostream &out, std::ostream &err, std::string &error) {
  package::Tree tree;
  std::vector<package::Bundle> bundles;

  if (!findRootBundles(options, rules, tree, bundles, out, err, error))
    return false;

  for (const package::Bundle &bundle : bundles) {
    if (!isXMLText(bundle.path)) {
      error = "the path \"" + package::printablePath(bundle.path) +
              "\" cannot be written into a property list";
      return false;
    }
  }

  const std::string document = package::writeComponentProperties(
      package::defaultComponentProperties(bundles));
  // Outlives the temporary file of the output.
  platform::SignalBlock block;
  package::PackageOutput output(options.output,
                                std::vector<std::pair<uint64_t, uint64_t>>());

  if (!output.write(reinterpret_cast<const uint8_t *>(document.data()),
                    document.size()) ||
      !output.commit(error)) {
    if (!output.getError().empty())
      error = output.getError();

    return false;
  }

  if (!options.quiet)
    out << "pkgbuild: Writing new component property list to "
        << options.output << "\n";

  return true;
}

} // namespace program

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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/compile.h"

#include <algorithm>
#include <map>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/car-names.h"
#include "common/formats/image/car.h"
#include "compile/colors.h"
#include "compile/context.h"
#include "compile/icons.h"
#include "compile/images.h"
#include "compile/problems.h"
#include "compile/selection.h"
#include "compile/stickers-icons.h"

namespace compile {
namespace {

using resources::CatalogContents;
using resources::CatalogSet;

// The type that actool gives data without one, by the extension of its file.
std::string getDataType(const std::string &filename) {
  static const char *const Types[][2] = {{"bin", "com.apple.macbinary-archive"},
                                         {"json", "public.json"},
                                         {"pdf", "com.adobe.pdf"},
                                         {"plist", "com.apple.property-list"},
                                         {"png", "public.png"},
                                         {"txt", "public.plain-text"},
                                         {"xml", "public.xml"},
                                         {"zip", "public.zip-archive"}};

  const size_t dot = filename.rfind('.');
  if (dot != std::string::npos) {
    const std::string extension = util::asciiLower(filename.substr(dot + 1));
    for (const auto &type : Types)
      if (extension == type[0])
        return type[1];
  }
  return "public.data";
}

struct Compiler {
  Compiler(Context &context, const image::CarOptions &options)
      : context(context), writer(options) {}

  Context &context;
  image::CarWriter writer;
  size_t renditions = 0;
  std::vector<LooseFile> loose;
  // The colors that are in the catalog, for the accent color.
  std::map<std::string, bool> colors;
  bool hasAppIcon = false;
  std::vector<std::string> alternates; // app icons with renditions
  std::set<std::string> locales;       // of colors and images in Assets.car
  std::vector<SymbolAsset> assets;

  void addAsset(const CatalogSet &set, SymbolKind kind) {
    assets.push_back({kind, set.name, context.catalogs[set.catalog], set.path});
  }

  void addColors(const CatalogSet &set, const std::vector<Choice> &choices) {
    for (const Choice &choice : choices) {
      const auto appearance = choice.key.find(image::CAR_APPEARANCE);
      image::CarColor color;
      if (!makeColor(context, set, *choice.entry,
                     appearance == choice.key.end() ? 0 : appearance->second,
                     color))
        continue;
      std::string error;
      if (!writer.addColor(set.name, choice.key, color, error)) {
        context.fail(set, error);
        continue;
      }
      ++renditions;
      colors[set.name] = true;
    }
  }

  void addData(const CatalogSet &set, const std::vector<Choice> &choices) {
    for (const Choice &choice : choices) {
      image::CarData data;
      data.type = choice.entry->dataType.empty()
                      ? getDataType(choice.entry->filename)
                      : choice.entry->dataType;
      // macOS before 10.11 has no data assets.
      std::string looseName;
      if (context.isMac() && context.options.targetMajor == 10 &&
          context.options.targetMinor < 11) {
        const size_t dot = choice.entry->filename.rfind('.');
        looseName =
            set.name + "." +
            (dot == std::string::npos ? std::string()
                                      : choice.entry->filename.substr(dot + 1));
        context.looseNames.insert(looseName);
      }
      if (!context.readFile(set, *choice.entry, data.data))
        continue;
      if (!looseName.empty()) {
        addLooseFile(context, set, *choice.entry, looseName, data.data, loose);
        continue;
      }
      std::string error;
      if (writer.addData(set.name, choice.key, data, error))
        ++renditions;
      else
        context.fail(set, error);
    }
  }

  void addSet(const CatalogSet &set, const SetState &state,
              plist::Value &partialPlist) {
    if (set.type == resources::SET_APP_ICON) {
      const bool alternate = set.name != context.options.appIcon;
      hasAppIcon = hasAppIcon || !alternate;
      const size_t added =
          addAppIcon(context, writer, set, state.omittedEntries,
                     state.unassignedFiles, loose, partialPlist, alternate);
      renditions += added;
      if (alternate && added)
        alternates.push_back(set.name);
      return;
    }
    if (set.type == resources::SET_STICKERS_ICON) {
      if (set.name != context.options.appIcon) {
        context.unsupported(set, "The stickers icon set \"" +
                                     util::escape(set.name) +
                                     "\" is an alternate icon, which is not "
                                     "supported.");
        return;
      }
      hasAppIcon = true;
      renditions += addStickersIcon(context, writer, set, state.omittedEntries,
                                    state.unassignedFiles, loose, partialPlist);
      return;
    }
    if (set.type == resources::SET_ICONSET) {
      renditions += addIconFolder(context, writer, set, state.omittedEntries,
                                  state.unassignedFiles);
      return;
    }

    const std::vector<Choice> choices = selectEntries(
        context, set, state.omittedEntries, state.unassignedFiles);

    if (set.type == resources::SET_DATA)
      return addData(set, choices);

    std::vector<std::string> added;
    for (const Choice &choice : choices) {
      const std::string &locale = choice.entry->locale;
      uint16_t number;
      std::string error;
      if (locale.empty())
        continue;
      if (!writer.addLocalization(locale, number, error))
        return context.fail(set, error);
      added.push_back(locale);
    }

    const size_t before = renditions;
    if (set.type == resources::SET_COLOR)
      addColors(set, choices);
    else
      renditions += addImages(context, writer, set, choices, loose);
    if (renditions > before)
      locales.insert(added.begin(), added.end());
  }

  void addSets(const CatalogContents &contents,
               const std::vector<SetState> &states,
               plist::Value &partialPlist) {
    // The first set of a name and a type counts, as the reader warns.
    std::map<std::pair<std::string, int>, std::string> names;
    bool tagged = false;

    for (size_t i = 0; i < contents.sets.size(); ++i) {
      const CatalogSet &set = contents.sets[i];
      // Symbol sets are not compiled yet. Their names are generated all the
      // same, so that the code that uses them compiles.
      if (set.suffix == "symbolset" && isCompiledSet(context, set))
        addAsset(set, SYMBOL_SET_SYMBOL);
      if (states[i].omitted || !isCompiledSet(context, set) ||
          set.type == resources::SET_UNSUPPORTED)
        continue;

      std::string error;
      if (!image::checkCarName(set.name, error)) {
        context.fail(set, error);
        continue;
      }

      const auto added = names.insert(std::make_pair(
          std::make_pair(image::composeCarName(set.name), int(set.type)),
          set.name));
      if (!added.second) {
        // Two forms of one name would leave an image without a name.
        if (added.first->second != set.name)
          context.fail(set,
                       "The name \"" + util::escape(set.name) +
                           "\" is used twice, in composed and in decomposed "
                           "Unicode form.");
        continue;
      }

      if (!tagged && !getOnDemandTags(contents, set).empty()) {
        tagged = true;
        context.warn(set,
                     "On-demand resource tags have no effect; all assets are "
                     "in Assets.car.",
                     "Unsupported Configuration");
      }

      const size_t before = renditions + loose.size();
      addSet(set, states[i], partialPlist);
      if (renditions + loose.size() > before &&
          (set.type == resources::SET_COLOR ||
           set.type == resources::SET_IMAGE))
        addAsset(set, set.type == resources::SET_COLOR ? COLOR_SYMBOL
                                                       : IMAGE_SYMBOL);
    }
  }
};

image::CarProfile getProfile(const program::Options &options) {
  if (options.platform != "macosx")
    return image::CAR_IOS;
  return options.uikit ? image::CAR_CATALYST : image::CAR_MACOS;
}

} // unnamed namespace

void compileCatalogs(const program::Options &options,
                     const std::vector<std::string> &catalogs,
                     report::Report &report, Compilation &compilation) {
  Context context = {options, report, catalogs, getProfile(options)};

  CatalogContents contents;
  resources::readAssetCatalogs(catalogs, contents);
  compilation.inputs = contents.inputs;

  const std::vector<SetState> states = handleProblems(context, contents);

  compilation.iconNames = getAppIconFileNames(context, options.appIcon);
  for (std::string &name : getStickersIconFileNames(context, options.appIcon))
    compilation.iconNames.push_back(std::move(name));
  for (const resources::CatalogSet &set : contents.sets) {
    if (set.suffix != "appiconset" || set.name == options.appIcon)
      continue;
    const std::vector<std::string> names =
        getAppIconFileNames(context, set.name);
    compilation.otherIconNames.insert(compilation.otherIconNames.end(),
                                      names.begin(), names.end());
  }
  context.looseNames.insert(compilation.iconNames.begin(),
                            compilation.iconNames.end());

  const image::CarOptions carOptions = {
      context.profile, options.deploymentTarget, "actool (OSXCross tools)", ""};
  Compiler compiler(context, carOptions);
  compiler.addSets(contents, states, compilation.partialPlist);

  // Apps on the Mac switch icons without keys, and actool writes none without
  // --app-icon.
  if (compiler.context.profile == image::CAR_IOS && !options.appIcon.empty() &&
      !compiler.alternates.empty())
    addAlternateIconKeys(compiler.alternates, compilation.partialPlist);

  if (!options.appIcon.empty() && !compiler.hasAppIcon) {
    const std::string text =
        "None of the input catalogs contained a matching stickers icon set, "
        "app icon set, or icon stack named  \"" +
        util::escape(options.appIcon) + "\".";
    // actool says nothing for macOS.
    if (context.isMac())
      report.notice(catalogs.front(), text);
    else
      report.add({report::ERRORS, catalogs.front(), "", text, "", ""});
  }

  if (options.plistLocalizations && !compiler.locales.empty()) {
    plist::Value list = plist::makeArray();
    for (const std::string &locale : compiler.locales)
      list.append(plist::makeString(locale));
    compilation.partialPlist.set("CFBundleLocalizations", list);
  }

  if (!options.accentColor.empty()) {
    if (compiler.colors.count(options.accentColor))
      compilation.partialPlist.set("NSAccentColorName",
                                   plist::makeString(options.accentColor));
    else if (std::none_of(contents.sets.begin(), contents.sets.end(),
                          [&options](const CatalogSet &set) {
                            return set.type == resources::SET_COLOR &&
                                   set.name == options.accentColor;
                          }))
      report.notice(catalogs.front(),
                    "Accent color \xe2\x80\x98" +
                        util::escape(options.accentColor) +
                        "\xe2\x80\x99 is not present in any asset catalogs.");
  }

  compilation.assets = std::move(compiler.assets);
  compilation.loose = std::move(compiler.loose);
  compilation.looseNames.assign(context.looseNames.begin(),
                                context.looseNames.end());

  if (context.omitted)
    report.notice("", std::to_string(context.omitted) +
                          (context.omitted == 1 ? " item was" : " items were") +
                          " left out.");

  if (report.failed() || !compiler.renditions)
    return;

  compress::MemorySink sink;
  std::string error;
  if (!compiler.writer.write(sink, error))
    report.error("Cannot make Assets.car: " + error + ".");
  else
    compilation.car = sink.bytes;
}

} // namespace compile

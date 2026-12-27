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

#include "compile/selection.h"

#include <algorithm>
#include <map>
#include <set>

#include "common/base/util/text.h"

namespace compile {
namespace {

using resources::CatalogEntry;
using resources::CatalogSet;

enum Idiom { IDIOM_UNIVERSAL, IDIOM_PHONE, IDIOM_PAD, IDIOM_CAR, IDIOM_MAC };

// An entry that the platform can use.
struct Candidate {
  const CatalogEntry *entry;
  image::CarKey key; // without the idiom
  Idiom idiom;
  int gamutRank;       // 0 without a gamut, 1 with one, 2 see classify()
  int appearanceRank;  // 1 if an appearance has no value
};

// DROP is for foreign idioms and scales, which every shared catalog has, and
// UNUSED for classes that the platform does not have.
enum Outcome { KEEP, DROP, UNUSED, UNASSIGNED };

struct Subtype {
  const char *name;
  unsigned scales; // a bit for each scale that keeps it
  uint16_t value;
};

const Subtype Subtypes[] = {
    {"retina4", 1 << 1 | 1 << 2 | 1 << 3, 568},
    {"667h", 1 << 2, 569},
    {"736h", 1 << 3, 570},
    {"1366h", 1 << 2, 2732},
    {"1792h", 1 << 2, 1792},
    {"2436h", 1 << 3, 2436},
    {"2688h", 1 << 3, 2688},
    {"mac-catalyst", 1 << 2, 32401}};

void set(image::CarKey &key, image::CarAttribute attribute, uint16_t value) {
  if (value)
    key[attribute] = value;
}

uint16_t get(const image::CarKey &key, image::CarAttribute attribute) {
  const auto found = key.find(attribute);
  return found == key.end() ? 0 : found->second;
}

// The number of the appearance of an entry, -1 for a combination that the
// platform does not have.
int getAppearance(const Context &context, const CatalogEntry &entry,
                  bool &weak) {
  std::string luminosity;
  bool contrast = false;

  for (const resources::CatalogAppearance &appearance : entry.appearances) {
    if (appearance.value.empty())
      weak = true;
    else if (appearance.appearance == "contrast")
      contrast = appearance.value == "high";
    else
      luminosity = appearance.value;
  }

  const bool mac = context.isMac();
  if (luminosity.empty())
    return contrast ? (mac ? 3 : 2) : 0;
  if (luminosity == "dark")
    return contrast ? (mac ? 6 : 3) : 1;
  if (contrast)
    return -1;
  if (luminosity == "light")
    return mac ? 8 : 4;
  return luminosity == "tinted" ? 10 : -1;
}

uint16_t getSizeClass(const std::string &name) {
  return name == "compact" ? 1 : name == "regular" ? 2 : 0;
}

Outcome getIdiom(const Context &context, const std::string &name,
                 Idiom &idiom) {
  if (name.empty())
    return UNASSIGNED;

  if (name == "universal") {
    idiom = IDIOM_UNIVERSAL;
    return KEEP;
  }

  switch (context.profile) {
  case image::CAR_MACOS:
    idiom = IDIOM_MAC;
    return name == "mac" ? KEEP : DROP;
  case image::CAR_IOS:
    if (name == "iphone" && context.hasDevice("iphone"))
      idiom = IDIOM_PHONE;
    else if (name == "car" &&
             (context.hasDevice("iphone") || context.hasDevice("car")))
      idiom = IDIOM_CAR;
    else if (name == "ipad" && context.hasDevice("ipad"))
      idiom = IDIOM_PAD;
    else
      return DROP;
    return KEEP;
  case image::CAR_CATALYST:
    if (name == "ipad")
      idiom = IDIOM_PAD;
    else if (name == "mac" && context.hasDevice("mac"))
      idiom = IDIOM_MAC;
    else
      return DROP;
    return KEEP;
  }

  return DROP;
}

// Fills in the attributes of an entry. 'reason' is the message for a value
// that actool does not know.
Outcome classify(Context &context, const CatalogSet &catalogSet,
                 const CatalogEntry &entry, Candidate &candidate) {
  const bool mac = context.isMac();
  const bool image = catalogSet.type == resources::SET_IMAGE;
  candidate.entry = &entry;
  candidate.gamutRank = 0;
  candidate.appearanceRank = 0;

  if (!entry.locale.empty()) {
    context.unsupported(catalogSet,
                        "The set \"" + util::escape(catalogSet.name) +
                            "\" has an entry for the locale \"" +
                            util::escape(entry.locale) +
                            "\", which is not supported yet.");
    return DROP;
  }

  if (!entry.screenWidth.empty())
    return UNASSIGNED;

  if (image) {
    if (entry.scale == 3 && context.profile != image::CAR_IOS)
      return DROP;
    // Without a scale an image is stored as one of scale 1.
    candidate.key[image::CAR_SCALE] =
        static_cast<uint16_t>(entry.scale ? entry.scale : 1);
  }

  const Outcome outcome = getIdiom(context, entry.idiom, candidate.idiom);
  if (outcome != KEEP)
    return outcome;

  if (!entry.subtype.empty()) {
    const Subtype *found = nullptr;
    for (const Subtype &subtype : Subtypes)
      if (entry.subtype == subtype.name)
        found = &subtype;
    if (!found) {
      context.report.add({report::DOCUMENT_WARNINGS,
                          context.catalogs[catalogSet.catalog],
                          Context::getItem(catalogSet),
                          "Unknown subtype value \"" +
                              util::escape(entry.subtype) + "\"",
                          "Unsupported Configuration", ""});
      return UNASSIGNED;
    }
    // A subtype needs an idiom of its own.
    if (mac || candidate.idiom == IDIOM_UNIVERSAL ||
        (image &&
         !(found->scales & 1u << candidate.key[image::CAR_SCALE])))
      return UNASSIGNED;
    // Catalyst has no screens of other sizes.
    if (context.profile == image::CAR_CATALYST &&
        entry.subtype != "mac-catalyst")
      return UNUSED;
    set(candidate.key, image::CAR_SUBTYPE, found->value);
  }

  // macOS has no size, graphics or memory classes.
  if (mac && (!entry.widthClass.empty() || !entry.heightClass.empty() ||
              !entry.graphicsFeatureSet.empty() || !entry.memory.empty()))
    return UNUSED;

  set(candidate.key, image::CAR_WIDTH_CLASS, getSizeClass(entry.widthClass));
  set(candidate.key, image::CAR_HEIGHT_CLASS, getSizeClass(entry.heightClass));

  if (!entry.graphicsFeatureSet.empty()) {
    const uint16_t value = entry.graphicsFeatureSet == "metal1v2"   ? 1
                           : entry.graphicsFeatureSet == "metal2v2" ? 2
                                                                    : 0;
    if (!value) {
      context.warn(catalogSet,
                   "Unknown graphics-feature-set value \"" +
                       util::escape(entry.graphicsFeatureSet) + "\"",
                   "Unsupported Configuration");
      return UNASSIGNED;
    }
    if (context.profile == image::CAR_CATALYST)
      return UNUSED;
    set(candidate.key, image::CAR_GRAPHICS, value);
  }

  if (!entry.memory.empty()) {
    const uint16_t value = entry.memory == "1GB"   ? 1
                           : entry.memory == "2GB" ? 2
                           : entry.memory == "4GB" ? 3
                                                   : 0;
    if (!value) {
      context.warn(catalogSet,
                   "Unknown memory value \"" + util::escape(entry.memory) +
                       "\"",
                   "Unsupported Configuration");
      return UNASSIGNED;
    }
    set(candidate.key, image::CAR_MEMORY, value);
  }

  set(candidate.key, image::CAR_DIRECTION,
      entry.languageDirection == "right-to-left"   ? 4
      : entry.languageDirection == "left-to-right" ? 5
                                                   : 0);

  const bool p3 = entry.displayGamut == "display-P3";
  if (!entry.displayGamut.empty())
    candidate.gamutRank = 1;
  // Catalyst has no gamut; the Display P3 entry is the last choice there.
  if (context.profile == image::CAR_CATALYST)
    candidate.gamutRank += p3;
  else
    set(candidate.key, image::CAR_GAMUT, p3 ? 1 : 0);

  size_t luminosities = 0;
  for (const resources::CatalogAppearance &given : entry.appearances)
    luminosities +=
        given.appearance == "luminosity" && !given.value.empty();
  if (luminosities > 1)
    context.warn(catalogSet,
                 "An entry of \"" + util::escape(catalogSet.name) +
                     "\" has more than one luminosity; the last one is used.",
                 "Ambiguous Content");

  bool weak = false;
  const int appearance = getAppearance(context, entry, weak);
  if (appearance < 0) {
    context.unsupported(catalogSet,
                        "The set \"" + util::escape(catalogSet.name) +
                            "\" has a combination of appearances that the "
                            "platform does not have.");
    return DROP;
  }
  // actool knows the tinted appearance for icons only.
  if (catalogSet.type == resources::SET_COLOR && appearance == 10)
    return UNASSIGNED;
  candidate.appearanceRank = weak;
  set(candidate.key, image::CAR_APPEARANCE,
      static_cast<uint16_t>(appearance));
  return KEEP;
}

bool hasContent(const CatalogSet &catalogSet, const CatalogEntry &entry) {
  return catalogSet.type == resources::SET_COLOR
             ? entry.hasColor
             : entry.fileStatus == resources::ENTRY_FILE_FOUND;
}

// An image without a scale next to images with one.
bool hasAnyScale(const std::vector<Candidate> &candidates) {
  bool any = false, specific = false;
  for (const Candidate &candidate : candidates) {
    any = any || !candidate.entry->scale;
    specific = specific || candidate.entry->scale;
  }
  return any && specific;
}

// Entries of an idiom give way to more specific ones.
void resolveIdioms(const Context &context, std::vector<Candidate> &candidates) {
  std::map<image::CarKey, std::set<Idiom>> specific;
  for (const Candidate &candidate : candidates) {
    image::CarKey key = candidate.key;
    specific[key].insert(candidate.idiom);
  }

  const auto isShadowed = [&](const Candidate &candidate) {
    const std::set<Idiom> &idioms = specific[candidate.key];

    switch (context.profile) {
    case image::CAR_MACOS:
      return candidate.idiom == IDIOM_UNIVERSAL && idioms.count(IDIOM_MAC) != 0;
    case image::CAR_IOS:
      // CarPlay is one of the idioms of the phone.
      return candidate.idiom == IDIOM_UNIVERSAL &&
             (!context.hasDevice("iphone") ||
              (idioms.count(IDIOM_PHONE) && idioms.count(IDIOM_CAR))) &&
             (!context.hasDevice("car") || idioms.count(IDIOM_CAR)) &&
             (!context.hasDevice("ipad") || idioms.count(IDIOM_PAD));
    case image::CAR_CATALYST:
      // The iPad entries are those of the Mac, too, where it has none.
      if (candidate.idiom == IDIOM_PAD) {
        image::CarKey key = candidate.key;
        key.erase(image::CAR_SUBTYPE);
        return !context.hasDevice("ipad") &&
               specific[key].count(IDIOM_MAC) != 0;
      }
      return candidate.idiom == IDIOM_UNIVERSAL &&
             (idioms.count(IDIOM_PAD) ||
              (!context.hasDevice("ipad") && idioms.count(IDIOM_MAC)));
    }

    return false;
  };

  candidates.erase(
      std::remove_if(candidates.begin(), candidates.end(), isShadowed),
      candidates.end());
}

// On Catalyst an iPad entry of the subtype mac-catalyst replaces the plain
// one, and a set with nothing but size classes has nothing. Returns whether the
// latter left out entries.
bool resolveCatalyst(const Context &context,
                     std::vector<Candidate> &candidates) {
  if (context.profile != image::CAR_CATALYST)
    return false;

  std::set<image::CarKey> special;
  bool unclassed = false;
  for (const Candidate &candidate : candidates) {
    unclassed = unclassed || (!candidate.entry->widthClass.size() &&
                              !candidate.entry->heightClass.size());
    if (get(candidate.key, image::CAR_SUBTYPE)) {
      image::CarKey key = candidate.key;
      key.erase(image::CAR_SUBTYPE);
      special.insert(key);
    }
  }

  const bool dropped = !unclassed && !candidates.empty();
  if (!unclassed)
    candidates.clear();

  candidates.erase(
      std::remove_if(candidates.begin(), candidates.end(),
                     [&](const Candidate &candidate) {
                       return candidate.idiom == IDIOM_PAD &&
                              !get(candidate.key, image::CAR_SUBTYPE) &&
                              special.count(candidate.key);
                     }),
      candidates.end());
  return dropped;
}

// Catalyst keeps only the highest memory class of equal entries. Returns
// whether it left out entries.
bool resolveMemory(const Context &context, std::vector<Candidate> &candidates) {
  if (context.profile != image::CAR_CATALYST)
    return false;

  const auto group = [](const Candidate &candidate) {
    image::CarKey key = candidate.key;
    key.erase(image::CAR_MEMORY);
    key[image::CAR_IDIOM] = static_cast<uint16_t>(candidate.idiom);
    return key;
  };

  std::map<image::CarKey, uint16_t> highest;
  for (const Candidate &candidate : candidates) {
    uint16_t &value = highest[group(candidate)];
    value = std::max(value, get(candidate.key, image::CAR_MEMORY));
  }

  const size_t before = candidates.size();
  candidates.erase(
      std::remove_if(candidates.begin(), candidates.end(),
                     [&](const Candidate &candidate) {
                       return get(candidate.key, image::CAR_MEMORY) !=
                              highest[group(candidate)];
                     }),
      candidates.end());
  return candidates.size() != before;
}

// An entry without a direction replaces those with one. Returns whether it
// did.
bool resolveDirections(std::vector<Candidate> &candidates) {
  const auto group = [](const Candidate &candidate) {
    image::CarKey key = candidate.key;
    key.erase(image::CAR_DIRECTION);
    key[image::CAR_IDIOM] = static_cast<uint16_t>(candidate.idiom);
    return key;
  };

  std::set<image::CarKey> plain;
  for (const Candidate &candidate : candidates)
    if (!get(candidate.key, image::CAR_DIRECTION))
      plain.insert(group(candidate));

  const size_t before = candidates.size();
  candidates.erase(
      std::remove_if(candidates.begin(), candidates.end(),
                     [&](const Candidate &candidate) {
                       return get(candidate.key, image::CAR_DIRECTION) &&
                              plain.count(group(candidate));
                     }),
      candidates.end());
  return candidates.size() != before;
}

// Whether 'a' is used instead of 'b', which has the same attributes.
bool isBetter(const CatalogSet &catalogSet, const Candidate &a,
              const Candidate &b) {
  const bool hasA = hasContent(catalogSet, *a.entry);
  const bool hasB = hasContent(catalogSet, *b.entry);
  if (hasA != hasB)
    return hasA;
  // actool keeps the image without a scale over the one of 1x.
  const bool anyA = !a.entry->scale, anyB = !b.entry->scale;
  if (catalogSet.type == resources::SET_IMAGE && anyA != anyB)
    return anyA;
  if (a.appearanceRank != b.appearanceRank)
    return a.appearanceRank < b.appearanceRank;
  if (a.gamutRank != b.gamutRank)
    return a.gamutRank < b.gamutRank;
  // By the bytes of the file names, as actool; else the first.
  return a.entry->filename < b.entry->filename;
}

uint16_t getCarIdiom(const Context &context, Idiom idiom) {
  if (context.isMac())
    return 0;
  switch (idiom) {
  case IDIOM_UNIVERSAL:
    return 0;
  case IDIOM_PHONE:
    return 1;
  case IDIOM_PAD:
    return 2;
  case IDIOM_CAR:
    return 4;
  case IDIOM_MAC:
    return 7;
  }
  return 0;
}

} // unnamed namespace

std::vector<Choice> selectEntries(Context &context,
                                  const CatalogSet &catalogSet,
                                  const std::vector<size_t> &omitted,
                                  unsigned unassignedFiles) {
  std::vector<Candidate> candidates;
  unsigned unassigned = unassignedFiles;
  std::string firstUnassigned;
  bool unused = false;

  const auto addUnassigned = [&](const CatalogEntry &entry) {
    ++unassigned;
    if (firstUnassigned.empty())
      firstUnassigned = entry.filename;
  };

  for (const CatalogEntry &entry : catalogSet.entries) {
    if (std::find(omitted.begin(), omitted.end(), entry.index) !=
        omitted.end())
      continue;

    if (entry.unassigned) {
      addUnassigned(entry);
      continue;
    }

    Candidate candidate;
    switch (classify(context, catalogSet, entry, candidate)) {
    case KEEP:
      candidates.push_back(candidate);
      break;
    case UNASSIGNED:
      addUnassigned(entry);
      break;
    case UNUSED:
      unused = true;
      break;
    case DROP:
      break;
    }
  }

  // actool lets an image entry without a file name take the place of one with
  // the same attributes, as the empty name is the smallest.
  std::set<std::pair<image::CarKey, Idiom>> nameless;
  if (catalogSet.type == resources::SET_IMAGE)
    for (const Candidate &candidate : candidates)
      if (candidate.entry->filename.empty())
        nameless.insert(std::make_pair(candidate.key, candidate.idiom));

  if (catalogSet.type == resources::SET_COLOR &&
      std::any_of(candidates.begin(), candidates.end(),
                  [](const Candidate &candidate) {
                    return !candidate.entry->hasColor;
                  }))
    context.warn(catalogSet,
                 "The color set \"" + util::escape(catalogSet.name) +
                     "\" has an entry without a color, which is left out.",
                 "Missing Content");

  // An entry without content does not hide one for another idiom.
  candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                  [&](const Candidate &candidate) {
                                    return !hasContent(catalogSet,
                                                       *candidate.entry);
                                  }),
                   candidates.end());

  if (catalogSet.type == resources::SET_IMAGE && hasAnyScale(candidates))
    context.report.add(
        {report::DOCUMENT_ERRORS, context.catalogs[catalogSet.catalog],
         Context::getItem(catalogSet),
         "Image set has a child with bitmap content and the \"Any\" scale. "
         "The image set also has children with specific scales and content. "
         "Please remove the content with specific scales or change the content "
         "of the \"Any\" scale to vector content.",
         "Ambiguous Content", ""});

  resolveIdioms(context, candidates);
  unused = resolveCatalyst(context, candidates) || unused;
  unused = resolveMemory(context, candidates) || unused;
  const bool plainDirection = resolveDirections(candidates);
  bool plainGamut = false;

  // One entry for each set of attributes.
  std::map<std::pair<image::CarKey, Idiom>, Candidate> slots;
  for (const Candidate &candidate : candidates) {
    const auto slot = std::make_pair(candidate.key, candidate.idiom);
    const auto found = slots.find(slot);
    if (found == slots.end()) {
      slots.insert(std::make_pair(slot, candidate));
      continue;
    }

    const bool better = isBetter(catalogSet, candidate, found->second);
    const Candidate &loser = better ? found->second : candidate;
    // Conflicts of the gamut get a warning below, and those of the "Any"
    // scale have their own message.
    const Candidate &winner = better ? candidate : found->second;
    if (loser.gamutRank != winner.gamutRank)
      plainGamut = true;
    else if (!loser.entry->scale == !winner.entry->scale)
      addUnassigned(*loser.entry);
    if (better)
      found->second = candidate;
  }

  std::map<image::CarKey, const CatalogEntry *> result;
  for (const auto &slot : slots) {
    if (nameless.count(slot.first)) {
      addUnassigned(*slot.second.entry);
      continue;
    }

    image::CarKey key = slot.second.key;
    set(key, image::CAR_IDIOM, getCarIdiom(context, slot.second.idiom));
    // On macOS the Mac and the universal entry have one key; only one of
    // them is left.
    result[key] = slot.second.entry;
  }

  // Before 10.12 a catalog has an image without a direction, too.
  if (context.isMac() && context.options.targetMajor == 10 &&
      context.options.targetMinor < 12) {
    std::map<image::CarKey, const CatalogEntry *> copies;
    for (const auto &choice : result) {
      image::CarKey key = choice.first;
      const uint16_t direction = get(key, image::CAR_DIRECTION);
      if (!direction)
        continue;
      // The copy is still marked as one with a direction.
      key[image::CAR_DIRECTION] = 0;
      // Left to right comes after right to left in the map and wins.
      copies[key] = choice.second;
    }
    // An entry without a direction is that image already, one for Display P3
    // with the sRGB copy that it gets.
    for (const auto &copy : copies) {
      image::CarKey key = copy.first;
      key.erase(image::CAR_DIRECTION);
      if (result.count(key))
        continue;
      if (!get(key, image::CAR_GAMUT)) {
        set(key, image::CAR_GAMUT, 1);
        if (result.count(key))
          continue;
      }
      result.insert(copy);
    }
  }

  std::vector<Choice> choices;
  for (const auto &choice : result)
    choices.push_back({choice.second, choice.first});
  // The plainer entry gets a file name next to Assets.car first.
  std::stable_sort(choices.begin(), choices.end(),
                   [](const Choice &a, const Choice &b) {
                     return a.key.size() < b.key.size();
                   });

  const std::string type =
      catalogSet.type == resources::SET_COLOR   ? "color set"
      : catalogSet.type == resources::SET_IMAGE ? "image set"
                                                : "data set";

  // actool picks another of these entries from run to run.
  const std::string varying =
      "The " + type + " \"" + util::escape(catalogSet.name) +
      "\" has entries that differ only in ";
  if (plainDirection)
    context.warn(catalogSet,
                 varying + "the language direction; the one without one is "
                           "used.",
                 "Ambiguous Content");
  if (plainGamut)
    context.warn(catalogSet,
                 varying + "the gamut; no gamut is used before sRGB and sRGB "
                           "before Display P3.",
                 "Ambiguous Content");

  if (unused)
    context.warn(catalogSet,
                 "The " + type + " \"" + util::escape(catalogSet.name) +
                     "\" has entries for classes or screens that the platform "
                     "does not have; they are left out.",
                 "Unsupported Configuration");

  if (unassigned)
    context.warn(
        catalogSet,
        "The " + type + " \"" + util::escape(catalogSet.name) + "\" has " +
            (unassigned == 1
                 ? std::string("an unassigned child.")
                 : std::to_string(unassigned) + " unassigned children."),
        "Ambiguous Content",
        catalogSet.type == resources::SET_IMAGE
            ? "/(null)[2d][" + util::escape(firstUnassigned) + "]"
            : std::string());

  if (choices.empty())
    context.warn(catalogSet,
                 "The " + type + " \"" + util::escape(catalogSet.name) +
                     "\" has nothing for this platform and is left out.",
                 "Missing Content");

  return choices;
}

} // namespace compile

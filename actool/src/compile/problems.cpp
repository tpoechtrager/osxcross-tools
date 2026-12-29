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

#include "compile/problems.h"

#include <algorithm>

#include <map>

#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace compile {
namespace {

using resources::CatalogContents;
using resources::CatalogProblem;
using resources::CatalogSet;

// The index of the entry that a key such as "images[2].scale" is of.
bool getEntryIndex(const std::string &key, size_t &index) {
  const size_t open = key.find('['), close = key.find("].");
  if (open == std::string::npos || close == std::string::npos || close < open ||
      key.find('.') < open)
    return false;

  index = 0;
  for (size_t i = open + 1; i < close; ++i) {
    if (key[i] < '0' || key[i] > '9')
      return false;
    index = index * 10 + static_cast<size_t>(key[i] - '0');
  }
  return close > open + 1;
}

struct Handler {
  Context &context;
  const CatalogContents &contents;
  std::vector<SetState> &states;
  // The location of a set, without what follows for a file or an entry.
  std::map<std::string, size_t> sets;

  bool findSet(const std::string &location, size_t &index) const {
    std::string prefix = location;
    for (;;) {
      const auto found = sets.find(prefix);
      if (found != sets.end()) {
        index = found->second;
        return true;
      }
      const size_t slash = prefix.rfind('/');
      if (slash == std::string::npos)
        return false;
      prefix.resize(slash);
    }
  }

  // The catalog that a location is in and the rest of it.
  void split(const std::string &location, std::string &catalog,
             std::string &item) const {
    for (const std::string &path : context.catalogs) {
      if (util::startsWith(location, path + ":./")) {
        catalog = path;
        item = location.substr(path.size() + 1);
        return;
      }
    }
    catalog = location;
    item.clear();
  }

  // A .icon package of the app icon that an app icon set gives, too.
  bool isReplacedIcon(const CatalogSet &set) const {
    if (set.suffix != "icon" || set.name != context.options.appIcon)
      return false;
    for (const CatalogSet &other : contents.sets)
      if (other.type == resources::SET_APP_ICON && other.name == set.name)
        return true;
    return false;
  }

  void add(report::Section section, const CatalogProblem &problem,
           const std::string &text, const char *type) {
    report::Message message = {section, "", "", text, type, ""};
    split(problem.location, message.catalog, message.item);
    context.report.add(message);
  }

  void warn(const CatalogProblem &problem, const std::string &text,
            const char *type) {
    add(report::DOCUMENT_WARNINGS, problem, text, type);
  }

  // Content that is not handled: the set or the entry is left out.
  void refuse(const CatalogProblem &problem, size_t set, bool isSet) {
    std::string text = problem.message;
    if (isSet) {
      text = "The set \"" + util::escape(contents.sets[set].name) + "\": " +
             text;
      size_t entry;
      if (getEntryIndex(problem.key, entry))
        states[set].omittedEntries.push_back(entry);
      else
        states[set].omitted = true;
      context.unsupported(contents.sets[set], text);
    } else if (context.options.skipUnsupported) {
      std::string catalog, item;
      split(problem.location, catalog, item);
      context.leaveOut(catalog, text);
    } else {
      add(report::ERRORS, problem, text, "");
    }
  }

  void handleValue(const CatalogProblem &problem, size_t set, bool isSet) {
    const std::string &key = problem.key;

    // actool ignores the components of another color space and a platform
    // without a name of a system color, and an unknown color space is reported
    // with the color.
    if (util::startsWith(key, "colors[") &&
        (util::endsWith(key, ".color.color-space") ||
         util::endsWith(key, ".color.platform") ||
         util::endsWith(key, ".components.red") ||
         util::endsWith(key, ".components.green") ||
         util::endsWith(key, ".components.blue") ||
         util::endsWith(key, ".components.white")))
      return;

    if (util::startsWith(key, "info.template-rendering-intent, ") ||
        key == "properties.provides-namespace") {
      warn(problem, problem.message, "Unsupported Configuration");
      return;
    }

    size_t entry;
    if (isSet && util::endsWith(key, ".scale") && getEntryIndex(key, entry)) {
      states[set].omittedEntries.push_back(entry);
      warn(problem,
           "Unknown scale value \"" + util::escape(problem.value) + "\"",
           "Unsupported Configuration");
      return;
    }

    refuse(problem, set, isSet);
  }

  void handle(const CatalogProblem &problem) {
    size_t set = 0;
    const bool isSet = findSet(problem.location, set);
    const bool compiled = !isSet || isCompiledSet(context, contents.sets[set]);

    switch (problem.type) {
    case resources::PROBLEM_MISSING_INPUT: {
      // For Apple's actool, a catalog that does not exist is no error: a
      // script of the build may make it later.
      const bool exists = util::pathExists(problem.location);
      context.report.add(
          {exists ? report::ERRORS : report::NOTICES,
           exists ? "" : problem.location, "",
           "Failed to read file attributes for \"" +
               util::escape(problem.location) + "\"",
           "", exists ? "Not a directory" : "No such file or directory"});
      return;
    }

    case resources::PROBLEM_UNSAFE_PATH:
    case resources::PROBLEM_LIMIT:
    case resources::PROBLEM_FILTERED:
      add(report::ERRORS, problem, problem.message, "");
      return;

    case resources::PROBLEM_DAMAGED:
      // Components that are no plain numbers are read with the colors.
      if (util::startsWith(problem.key, "colors[") &&
          problem.key.find(".components.") != std::string::npos)
        return;
      if (util::endsWith(problem.key, ".filename") && problem.value.empty() &&
          isSet) {
        if (compiled)
          warn(problem,
               "The file \"\" for the set \"" +
                   util::escape(contents.sets[set].name) + "\" does not exist.",
               "Missing Content");
        return;
      }
      add(report::ERRORS, problem, problem.message, "");
      return;

    default:
      break;
    }

    if (!compiled)
      return;

    switch (problem.type) {
    case resources::PROBLEM_MISSING_FILE:
      warn(problem, problem.message, "Missing Content");
      break;
    case resources::PROBLEM_DUPLICATE_NAME:
      warn(problem, problem.message, "Conflicting Content");
      break;
    case resources::PROBLEM_UNASSIGNED_CHILD:
      // Those of a set are counted and reported with the selection.
      if (isSet && !problem.key.empty())
        break;
      if (isSet && !problem.value.empty())
        states[set].unassignedFiles =
            static_cast<unsigned>(std::stoul(problem.value));
      else
        warn(problem, problem.message, "Ambiguous Content");
      break;
    case resources::PROBLEM_UNSUPPORTED_TYPE:
      if (isSet && isReplacedIcon(contents.sets[set])) {
        states[set].omitted = true;
        warn(problem,
             "The .icon package \"" +
                 util::escape(contents.sets[set].name) +
                 "\" is not compiled; the app icon set of that name is used.",
             "Unsupported Configuration");
        break;
      }
      refuse(problem, set, isSet);
      break;
    case resources::PROBLEM_UNSUPPORTED_VALUE:
      handleValue(problem, set, isSet);
      break;
    default:
      break;
    }
  }
};

} // unnamed namespace

bool isCompiledSet(const Context &context, const CatalogSet &set) {
  // A stickers icon set is compiled only as the app icon. As an alternate
  // icon, which addStickersIcon() refuses, too.
  if (set.type == resources::SET_STICKERS_ICON)
    return set.name == context.options.appIcon ||
           context.options.includeAllAppIcons ||
           std::find(context.options.alternateAppIcons.begin(),
                     context.options.alternateAppIcons.end(),
                     set.name) != context.options.alternateAppIcons.end();

  if (set.type != resources::SET_APP_ICON ||
      set.name == context.options.appIcon ||
      context.options.includeAllAppIcons)
    return true;
  const std::vector<std::string> &alternates =
      context.options.alternateAppIcons;
  return std::find(alternates.begin(), alternates.end(), set.name) !=
         alternates.end();
}

std::vector<SetState>
handleProblems(Context &context, const CatalogContents &contents) {
  std::vector<SetState> states(contents.sets.size());
  Handler handler = {context, contents, states, {}};

  for (size_t i = 0; i < contents.sets.size(); ++i) {
    const CatalogSet &set = contents.sets[i];
    handler.sets[context.catalogs[set.catalog] + ":./" +
                 util::escape(set.path)] = i;
  }

  for (const CatalogProblem &problem : contents.problems)
    handler.handle(problem);

  return states;
}

} // namespace compile

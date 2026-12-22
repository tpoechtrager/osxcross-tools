/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "settings/table.h"

#include <algorithm>
#include <string>
#include <vector>

namespace settings {
namespace {

bool isNameCharacter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_';
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// The position of the bracket that closes the one before 'start', or npos.
// References nested in the text are skipped.
size_t findClose(const std::string &text, size_t start, char close) {
  int depth = 0;

  for (size_t i = start; i < text.size(); ++i) {
    const char c = text[i];

    if (c == '$' && i + 1 < text.size() &&
        (text[i + 1] == '(' || text[i + 1] == '{')) {
      ++depth;
      ++i;
    } else if ((c == ')' || c == '}') && depth > 0) {
      --depth;
    } else if (c == close) {
      return i;
    }
  }

  return std::string::npos;
}

bool isValidReference(const std::string &name) {
  if (name.empty())
    return false;

  for (char c : name) {
    if (!isNameCharacter(c))
      return false;
  }

  return true;
}

std::string toIdentifier(const std::string &value, bool keepNonASCII) {
  std::string out;

  for (char c : value) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (isNameCharacter(c) || (keepNonASCII && byte >= 0x80))
      out += c;
    else if (byte < 0x80 || byte >= 0xC0)
      // One '_' for each character: "\xc3\xa41" is "_1" (measured with
      // modifiers); continuation bytes of UTF-8 are skipped.
      out += '_';
  }

  if (!out.empty() && isDigit(out[0]))
    out.insert(0, "_");

  return out;
}

std::string toRFC1034Identifier(const std::string &value) {
  std::string out;

  for (size_t i = 0; i < value.size(); ++i) {
    const char c = value[i];
    const unsigned char byte = static_cast<unsigned char>(c);

    if (isNameCharacter(c) && c != '_') {
      out += c;
    } else if (c == '-') {
      out += c;
    } else if (byte >= 0xC0 || byte < 0x80) {
      // One '-' for each character: the first byte of a UTF-8 sequence or
      // an ASCII character; continuation bytes are skipped.
      out += '-';
    }
  }

  return out;
}

std::string quote(const std::string &value) {
  std::string out;

  for (char c : value) {
    if (c == ' ' || c == '\t' || c == '"' || c == '\'' || c == '\\')
      out += '\\';
    out += c;
  }

  return out;
}

// The part after the last slash, empty for a path that ends with one
// ("a/b/" has no file; measured with modifiers).
std::string getFile(const std::string &path) {
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

// The part up to the last slash, with the slash: "a/b/c.tar.gz" has the
// directory "a/b/", "a/b/" itself, and a name without a slash "./".
std::string getDir(const std::string &path) {
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? "./" : path.substr(0, slash + 1);
}

std::string getSuffix(const std::string &path) {
  const std::string file = getFile(path);
  const size_t dot = file.rfind('.');
  return dot == std::string::npos || dot == 0 ? std::string()
                                              : file.substr(dot);
}

std::string getBase(const std::string &path) {
  const std::string file = getFile(path);
  const std::string suffix = getSuffix(path);
  return file.substr(0, file.size() - suffix.size());
}

std::vector<std::string> splitPath(const std::string &path) {
  std::vector<std::string> parts;
  size_t start = 0;

  while (start <= path.size()) {
    size_t end = path.find('/', start);

    if (end == std::string::npos)
      end = path.size();

    if (end > start)
      parts.push_back(path.substr(start, end - start));

    start = end + 1;
  }

  return parts;
}

std::string standardize(const std::string &path) {
  if (path.empty())
    return path;

  const bool absolute = path[0] == '/';
  std::vector<std::string> parts;

  for (const std::string &part : splitPath(path)) {
    if (part == ".")
      continue;

    if (part == ".." && !parts.empty() && parts.back() != "..") {
      parts.pop_back();
      continue;
    }

    // ".." above the root stays at the root.
    if (part == ".." && absolute)
      continue;

    parts.push_back(part);
  }

  std::string out = absolute ? "/" : "";

  for (size_t i = 0; i < parts.size(); ++i)
    out += (i ? "/" : "") + parts[i];

  return out.empty() ? "." : out;
}

std::string relativeTo(const std::string &path, const std::string &dir) {
  const std::vector<std::string> to = splitPath(standardize(path));
  const std::vector<std::string> from = splitPath(standardize(dir));
  size_t common = 0;

  while (common < to.size() && common < from.size() &&
         to[common] == from[common])
    ++common;

  std::string out;

  for (size_t i = common; i < from.size(); ++i)
    out += out.empty() ? ".." : "/..";

  for (size_t i = common; i < to.size(); ++i)
    out += (out.empty() ? "" : "/") + to[i];

  return out.empty() ? "." : out;
}

// Values that refer to a setting that is being expanded are not cached in
// Table::evaluated, and settings that refer to themselves through several
// $(inherited) take exponential time. The limit is not Apple's; Apple's
// xcodebuild takes exponential time for them (33 s for 15 levels of
// "P = $(inherited)$(inherited)$(P)"). References to a setting being
// expanded can make values of megabytes, and the work on them grows with
// their length: a value that a step returns is copied, and each modifier
// passes over its input. Each of these counts one more step for each KiB.
const size_t MaxSteps = 100000;

// Not measured with Apple's xcodebuild; real projects nest a few levels.
// The limit keeps the recursion within the stack.
const size_t MaxDepth = 500;

// An assignment is evaluated again in the same expansion only if its value
// had a cutoff. With references to settings that are being expanded, the
// levels below are evaluated in many contexts, and the values grow with
// each level (Apple's xcodebuild printed 6.4 MB for 12 levels of
// "H1 = ${H1} $H1 $(inherited) x"). The limit is not Apple's. The test
// projects and the 31 xcconfigs measured with Apple's xcodebuild stay
// below it; two settings that refer to each other at 5 levels reach it.
const size_t MaxReevaluations = 50;

} // unnamed namespace

void Table::push(const Assignment &assignment) {
  byName[assignment.name].push_back(assignments.size());
  assignments.push_back(assignment);
  evaluatedIn.push_back(0);
  cache.clear();
  evaluated.clear();
  invalid.clear();
}

void Table::push(const std::string &name, const std::string &value) {
  Assignment assignment;
  assignment.name = name;
  assignment.value = value;
  push(assignment);
}

void Table::remove(const std::string &name) {
  byName.erase(name);
  cache.clear();
  evaluated.clear();
  invalid.clear();
}

void Table::setConditionValues(const ConditionValues &values) {
  conditions = values;
  cache.clear();
  evaluated.clear();
  invalid.clear();
}

std::string Table::get(const std::string &name) const {
  auto cached = cache.find(name);

  if (cached != cache.end())
    return cached->second;

  std::vector<Frame> stack;
  steps = 0;
  ++expansion;
  reevaluations = 0;
  clearRepeated();
  const size_t before = problems;
  const std::string value = evaluate(name, assignments.size(), stack);
  cache[name] = value;

  if (problems != before)
    invalid.insert(name);

  return value;
}

bool Table::isDefined(const std::string &name) const {
  auto it = byName.find(name);

  if (it == byName.end())
    return false;

  for (size_t index : it->second) {
    if (matchConditions(assignments[index].conditions, conditions))
      return true;
  }

  return false;
}

std::string Table::expand(const std::string &text) const {
  std::vector<Frame> stack;
  steps = 0;
  ++expansion;
  reevaluations = 0;
  clearRepeated();
  return expandText(text, std::string(), 0, stack);
}

std::vector<std::string> Table::getNames() const {
  std::vector<std::string> names;

  for (const auto &entry : byName) {
    if (!isDefined(entry.first))
      continue;

    const bool empty = get(entry.first).empty();

    if (invalid.count(entry.first) ||
        (empty && projectStart > 0 && entry.second.back() >= projectStart))
      continue;

    names.push_back(entry.first);
  }

  return names;
}

// A value with a cutoff depends only on the context of the stack (the
// innermost frame of each setting on it), unless the steps ran out or the
// nesting was cut. Its evaluation is repeated for each reference to it, an
// exponential number of times for settings that refer to themselves
// through several $(inherited). The value and the changes of the counters
// are kept and given again in the same context. The steps are those of the
// second evaluation: the first one also filled 'evaluated', so later ones
// take fewer steps. A value is evaluated again if its steps would pass the
// limit or its nesting the depth limit, so that the result is the same as
// without it.
std::string Table::evaluate(const std::string &name, size_t below,
                            std::vector<Frame> &stack) const {
  const std::tuple<size_t, std::string, size_t> key(
      stack.empty() ? 0 : stack.back().context, name, below);
  auto known = repeated.find(key);

  if (known != repeated.end() && known->second.seen == 2 &&
      steps + known->second.steps <= MaxSteps &&
      depth + known->second.nesting < MaxDepth) {
    steps += known->second.steps;
    problems += known->second.problems;
    cutoffs += known->second.cutoffs;
    deepest = std::max(deepest, depth + known->second.nesting);
    return known->second.value;
  }

  const size_t stepsBefore = steps;
  const size_t problemsBefore = problems;
  const size_t cutoffsBefore = cutoffs;
  const size_t tooDeepBefore = tooDeep;
  const size_t deepestBefore = deepest;
  deepest = depth;
  const std::string value = evaluateChain(name, below, stack);
  const size_t nesting = deepest - depth;
  deepest = std::max(deepest, deepestBefore);

  if (cutoffs == cutoffsBefore || steps > MaxSteps ||
      reevaluations > MaxReevaluations || tooDeep != tooDeepBefore)
    return value;

  Repeated &entry = repeated[key];

  if (++entry.seen == 2) {
    entry.value = value;
    entry.steps = steps - stepsBefore;
    entry.problems = problems - problemsBefore;
    entry.cutoffs = cutoffs - cutoffsBefore;
    entry.nesting = nesting;
  }

  return value;
}

std::string Table::evaluateChain(const std::string &name, size_t below,
                                 std::vector<Frame> &stack) const {
  auto it = byName.find(name);

  if (it == byName.end())
    return std::string();

  const std::vector<size_t> &chain = it->second;

  for (size_t i = chain.size(); i-- > 0;) {
    const size_t index = chain[i];

    if (index >= below ||
        !matchConditions(assignments[index].conditions, conditions))
      continue;

    if (++steps > MaxSteps) {
      warn("the value of " + name + " needs too many steps");
      ++problems;
      ++cutoffs;
      return std::string();
    }

    const std::pair<std::string, size_t> key(name, index);
    auto known = evaluated.find(key);

    if (known != evaluated.end()) {
      problems += known->second.problems;

      if (!chargeLength(name, known->second.value.size()))
        return std::string();

      return known->second.value;
    }

    if (evaluatedIn[index] == expansion &&
        ++reevaluations > MaxReevaluations) {
      warn("the value of " + name + " needs too many evaluations");
      ++problems;
      ++cutoffs;
      return std::string();
    }

    evaluatedIn[index] = expansion;
    Frame frame;
    frame.name = name;
    frame.index = index;
    frame.context = pushContext(stack.empty() ? 0 : stack.back().context,
                                name, index);
    const size_t problemsBefore = problems;
    const size_t cutoffsBefore = cutoffs;
    stack.push_back(frame);
    const std::string value =
        expandText(assignments[index].value, name, index, stack);
    stack.pop_back();

    // A value with a reference to a setting that is being expanded, or with
    // a cut nesting, depends on the settings that are being evaluated.
    if (cutoffs == cutoffsBefore) {
      Evaluated &entry = evaluated[key];
      entry.value = value;
      entry.problems = problems - problemsBefore;
    }

    // The work is done; a step after it meets the limit.
    steps += value.size() / 1024;
    return value;
  }

  return std::string();
}

std::string Table::expandText(const std::string &text,
                              const std::string &name, size_t index,
                              std::vector<Frame> &stack) const {
  if (depth >= MaxDepth) {
    ++cutoffs;
    ++tooDeep;
    warn("references are nested too deeply in the value of " + name);
    ++problems;
    return std::string();
  }

  ++depth;
  deepest = std::max(deepest, depth);
  std::string out;
  size_t pos = 0;

  while (pos < text.size()) {
    const size_t dollar = text.find('$', pos);

    if (dollar == std::string::npos || dollar + 1 >= text.size()) {
      out += text.substr(pos);
      break;
    }

    out += text.substr(pos, dollar - pos);
    const char next = text[dollar + 1];

    if (next == '$') {
      // "$$" is a literal dollar sign that starts no reference.
      out += '$';
      pos = dollar + 2;
    } else if (next == '(' || next == '{') {
      const size_t close = findClose(text, dollar + 2,
                                     next == '(' ? ')' : '}');

      // The rest of the text is dropped, as Apple's xcodebuild does for
      // "cost $5 $$ $(" in Info.plist ("cost $5 $ ").
      if (close == std::string::npos) {
        warn("unterminated reference in the value of " + name);
        ++problems;
        break;
      }

      out += expandReference(text.substr(dollar + 2, close - dollar - 2),
                             /*bare=*/false, name, index, stack);
      pos = close + 1;
    } else if (isNameCharacter(next) && !isDigit(next)) {
      size_t end = dollar + 1;

      while (end < text.size() && isNameCharacter(text[end]))
        ++end;

      out += expandReference(text.substr(dollar + 1, end - dollar - 1),
                             /*bare=*/true, name, index, stack);
      pos = end;
    } else {
      out += '$';
      pos = dollar + 1;
    }
  }

  --depth;
  return out;
}

std::string Table::expandReference(const std::string &inner, bool bare,
                                   const std::string &name, size_t index,
                                   std::vector<Frame> &stack) const {
  // References in the name and in the arguments of modifiers are expanded
  // first.
  const size_t tooDeepBefore = tooDeep;
  const std::string expanded = expandText(inner, name, index, stack);

  // Already reported, and a warning for each level would repeat the text.
  if (tooDeep != tooDeepBefore)
    return std::string();

  const size_t colon = expanded.find(':');
  const std::string reference = expanded.substr(0, colon);
  std::string value;

  if (!isValidReference(reference)) {
    warn("invalid reference $(" + inner + ")");
    ++problems;
    return std::string();
  }

  size_t outer = stack.size();

  while (outer > 0 && stack[outer - 1].name != reference)
    --outer;

  if (reference == "inherited") {
    value = name.empty() ? std::string() : evaluate(name, index, stack);
  } else if (outer == 0) {
    value = evaluate(reference, assignments.size(), stack);
  } else {
    // The setting is being expanded: the chain below its innermost
    // assignment on the stack (see table.h).
    const size_t below = stack[outer - 1].index;
    ++cutoffs;

    if (isDefinedBelow(reference, below))
      value = evaluate(reference, below, stack);
    else if (bare)
      return "$" + inner;
  }

  size_t start = colon;

  while (start != std::string::npos) {
    if (!chargeLength(reference == "inherited" ? name : reference,
                      value.size()))
      return std::string();

    const size_t end = expanded.find(':', start + 1);
    const std::string modifier = expanded.substr(
        start + 1, end == std::string::npos ? std::string::npos
                                            : end - start - 1);

    if (!applyModifier(modifier, value))
      warn("unknown modifier '" + modifier + "' in $(" + inner + ")");

    start = end;
  }

  return value;
}

bool Table::isDefinedBelow(const std::string &name, size_t below) const {
  auto it = byName.find(name);

  if (it == byName.end())
    return false;

  for (size_t index : it->second) {
    if (index < below &&
        matchConditions(assignments[index].conditions, conditions))
      return true;
  }

  return false;
}

size_t Table::pushContext(size_t below, const std::string &name,
                          size_t index) const {
  const auto next = nextContext.insert(std::make_pair(
      std::make_pair(below, std::make_pair(name, index)), 0));

  if (!next.second)
    return next.first->second;

  Context context = contextList[below];
  auto slot = std::lower_bound(
      context.begin(), context.end(), name,
      [](const std::pair<std::string, size_t> &item, const std::string &key) {
        return item.first < key;
      });

  if (slot != context.end() && slot->first == name)
    slot->second = index;
  else
    context.insert(slot, std::make_pair(name, index));

  const auto added =
      contexts.insert(std::make_pair(context, contextList.size()));

  if (added.second)
    contextList.push_back(context);

  next.first->second = added.first->second;
  return added.first->second;
}

bool Table::chargeLength(const std::string &name, size_t length) const {
  steps += length / 1024;

  if (steps <= MaxSteps)
    return true;

  warn("the value of " + name + " needs too many steps");
  ++problems;
  ++cutoffs;
  return false;
}

void Table::clearRepeated() const {
  contextList.assign(1, Context());
  contexts.clear();
  contexts[Context()] = 0;
  nextContext.clear();
  repeated.clear();
}

void Table::warn(const std::string &message) const {
  if (std::find(warnings.begin(), warnings.end(), message) == warnings.end())
    warnings.push_back(message);
}

bool applyModifier(const std::string &modifier, std::string &value) {
  if (modifier == "lower") {
    for (char &c : value) {
      if (c >= 'A' && c <= 'Z')
        c = static_cast<char>(c - 'A' + 'a');
    }
  } else if (modifier == "upper") {
    for (char &c : value) {
      if (c >= 'a' && c <= 'z')
        c = static_cast<char>(c - 'a' + 'A');
    }
  } else if (modifier == "identifier") {
    value = toIdentifier(value, /*keepNonASCII=*/false);
  } else if (modifier == "c99extidentifier") {
    value = toIdentifier(value, /*keepNonASCII=*/true);
  } else if (modifier == "rfc1034identifier") {
    value = toRFC1034Identifier(value);
  } else if (modifier == "quote") {
    value = quote(value);
  } else if (modifier == "base") {
    value = getBase(value);
  } else if (modifier == "file") {
    value = getFile(value);
  } else if (modifier == "dir") {
    value = getDir(value);
  } else if (modifier == "suffix") {
    value = getSuffix(value);
  } else if (modifier == "standardizepath") {
    value = standardize(value);
  } else if (modifier.compare(0, 8, "default=") == 0) {
    if (value.empty())
      value = modifier.substr(8);
  } else if (modifier.compare(0, 11, "relativeto=") == 0) {
    // The way from the value to DIR, as Apple's xcodebuild resolves it:
    // $(H5:relativeto=/a/b) with H5 = /a/b/c/d is "../..".
    value = relativeTo(modifier.substr(11), value);
  } else {
    return false;
  }

  return true;
}

std::string joinList(const std::vector<std::string> &items) {
  std::string out;

  for (const std::string &item : items) {
    if (!out.empty())
      out += ' ';

    out += item;
  }

  return out;
}

std::vector<std::string> splitList(const std::string &value) {
  std::vector<std::string> items;
  std::string item;
  bool haveItem = false;

  for (size_t i = 0; i < value.size(); ++i) {
    const char c = value[i];

    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      if (haveItem)
        items.push_back(item);

      item.clear();
      haveItem = false;
    } else if (c == '"' || c == '\'') {
      haveItem = true;

      for (++i; i < value.size() && value[i] != c; ++i) {
        if (value[i] == '\\' && c == '"' && i + 1 < value.size())
          ++i;
        item += value[i];
      }
    } else if (c == '\\' && i + 1 < value.size()) {
      haveItem = true;
      item += value[++i];
    } else {
      haveItem = true;
      item += c;
    }
  }

  if (haveItem)
    items.push_back(item);

  return items;
}

} // namespace settings

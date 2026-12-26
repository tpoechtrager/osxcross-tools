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


#include "settings/table.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace settings {
namespace {

bool isNameCharacter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_';
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// What splitList() treats specially, and in the same order the control
// characters that stand for it in a path.
const char SplitCharacters[] = " \t\n\r\"'\\";
const char Marks[] = "\001\002\003\004\005\006\007";

void markPath(std::string &value) {
  for (char &c : value) {
    const char *found = c ? strchr(SplitCharacters, c) : nullptr;

    if (found)
      c = Marks[found - SplitCharacters];
  }
}

char unmark(char c) {
  return c >= '\001' && c <= '\007' ? SplitCharacters[c - '\001'] : c;
}

bool isPathSetting(const std::string &name) {
  static const char *const Paths[] = {
      "BUILD_DIR",           "BUILD_ROOT",
      "BUILT_PRODUCTS_DIR",  "CONFIGURATION_BUILD_DIR",
      "CONFIGURATION_TEMP_DIR", "DERIVED_FILES_DIR",
      "DERIVED_FILE_DIR",    "DERIVED_SOURCES_DIR",
      "DEVELOPER_DIR",       "DSTROOT",
      "HOME",                "OBJECT_FILE_DIR",
      "OBJROOT",             "PLATFORM_DIR",
      "PROJECT_DIR",         "PROJECT_FILE_PATH",
      "PROJECT_TEMP_DIR",    "SDKROOT",
      "SDK_DIR",             "SHARED_DERIVED_FILE_DIR",
      "SHARED_PRECOMPS_DIR", "SOURCE_ROOT",
      "SRCROOT",             "SYMROOT",
      "TARGET_BUILD_DIR",    "TARGET_TEMP_DIR",
      "TEMP_DIR",            "TOOLCHAIN_DIR",
      "WORKSPACE_DIR"};

  for (const char *path : Paths) {
    if (name == path)
      return true;
  }

  return false;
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
    out[0] = '_';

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

  if (!out.empty() && isDigit(out[0]))
    out[0] = '-';

  return out;
}

std::string quote(const std::string &value) {
  if (value.empty())
    return "\"\"";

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
// directory "a/b/", "a/b/" itself, "a//b" "a/", and a name without a slash
// "./".
std::string getDir(const std::string &path) {
  const size_t slash = path.rfind('/');

  if (slash == std::string::npos)
    return "./";

  const bool extraSlash = slash > 0 && path[slash - 1] == '/';
  return path.substr(0, extraSlash ? slash : slash + 1);
}

std::string getSuffix(const std::string &path) {
  const std::string file = getFile(path);
  const size_t dot = file.rfind('.');
  return dot == std::string::npos ? std::string() : file.substr(dot);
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

// An absolute path is resolved without the file system. A relative one keeps
// its ".." components, and "./" is empty.
std::string standardize(const std::string &path) {
  if (path == ".")
    return path;

  const bool absolute = !path.empty() && path[0] == '/';
  std::vector<std::string> parts;

  for (const std::string &part : splitPath(path)) {
    if (part == ".")
      continue;

    if (part != ".." || !absolute)
      parts.push_back(part);
    else if (!parts.empty())
      parts.pop_back();
  }

  std::string out = absolute ? "/" : "";

  for (size_t i = 0; i < parts.size(); ++i)
    out += (i ? "/" : "") + parts[i];

  return out;
}

// Puts a new name into the directory of a path; an absolute name replaces
// the path.
std::string replaceFile(const std::string &path, const std::string &name) {
  if (!name.empty() && name[0] == '/')
    return name;

  std::string dir = path.find('/') == std::string::npos ? "" : getDir(path);

  if (name.empty() && dir.size() > 1)
    dir.erase(dir.size() - 1);

  return dir + name;
}

std::string replaceDir(const std::string &path, const std::string &dir) {
  const std::string file = getFile(path);

  if (dir.empty() || file.empty())
    return dir + file;

  return dir + (dir[dir.size() - 1] == '/' ? "" : "/") + file;
}

// The dot is there also if the path has no suffix or the new one is empty.
std::string replaceSuffix(const std::string &path, const std::string &suffix) {
  const std::string part = suffix.find('.') == std::string::npos
                               ? suffix
                               : getSuffix(suffix);
  return path.substr(0, path.size() - getSuffix(path).size()) +
         (part.empty() || part[0] != '.' ? "." : "") + part;
}

// The way from dir to path; dir itself if one of them is not absolute.
std::string relativeTo(const std::string &path, const std::string &dir) {
  if (path.empty() || path[0] != '/' || dir.empty() || dir[0] != '/')
    return dir;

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
  listTable.reset();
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

void Table::pushEnvironment(const std::string &name,
                            const std::string &value) {
  listTable.reset();
  environment[name] = assignments.size();
  Assignment assignment;
  assignment.name = name;
  assignment.value = value;
  assignments.push_back(assignment);
  evaluatedIn.push_back(0);
}

void Table::remove(const std::string &name) {
  listTable.reset();
  byName.erase(name);
  cache.clear();
  evaluated.clear();
  invalid.clear();
}

void Table::setConditionValues(const ConditionValues &values) {
  listTable.reset();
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

bool Table::isYes(const std::string &name) const {
  return settings::isYes(get(name));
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

std::string Table::getOrigin(const std::string &name) const {
  auto it = byName.find(name);

  if (it == byName.end())
    return std::string();

  for (auto index = it->second.rbegin(); index != it->second.rend(); ++index) {
    if (matchConditions(assignments[*index].conditions, conditions))
      return assignments[*index].origin;
  }

  return std::string();
}

std::string Table::expand(const std::string &text) const {
  std::vector<Frame> stack;
  steps = 0;
  ++expansion;
  reevaluations = 0;
  clearRepeated();
  return expandValue(text, std::string(), 0, stack);
}

const Table &Table::getListTable() const {
  if (!listTable) {
    std::shared_ptr<Table> table(new Table(*this));
    table->keepPaths = true;
    table->listTable.reset();
    table->cache.clear();
    table->evaluated.clear();
    table->invalid.clear();
    listTable = table;
  }

  return *listTable;
}

std::vector<std::string> Table::getList(const std::string &name) const {
  return splitList(getListTable().get(name));
}

std::vector<std::string> Table::expandList(const std::string &text) const {
  return splitList(getListTable().expand(text));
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

    if (index < below &&
        matchConditions(assignments[index].conditions, conditions))
      return evaluateAssignment(name, index, stack);
  }

  return std::string();
}

std::string Table::evaluateAssignment(const std::string &name, size_t index,
                                      std::vector<Frame> &stack) const {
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

  if (evaluatedIn[index] == expansion && ++reevaluations > MaxReevaluations) {
    warn("the value of " + name + " needs too many evaluations");
    ++problems;
    ++cutoffs;
    return std::string();
  }

  evaluatedIn[index] = expansion;
  Frame frame;
  frame.name = name;
  frame.index = index;
  frame.context =
      pushContext(stack.empty() ? 0 : stack.back().context, name, index);
  const size_t problemsBefore = problems;
  const size_t cutoffsBefore = cutoffs;
  stack.push_back(frame);
  const std::string value =
      expandValue(assignments[index].value, name, index, stack);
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

std::string Table::expandValue(const std::string &text,
                               const std::string &name, size_t index,
                               std::vector<Frame> &stack) const {
  Cursor cursor = {text, 0, name, index, stack};
  std::string out;
  expandText(cursor, /*stop=*/"", out);
  return out;
}

bool Table::expandText(Cursor &cursor, const char *stop,
                       std::string &out) const {
  const std::string &text = cursor.text;

  if (depth >= MaxDepth) {
    ++cutoffs;
    ++tooDeep;
    warn("references are nested too deeply in the value of " + cursor.name);
    ++problems;
    return false;
  }

  ++depth;
  deepest = std::max(deepest, depth);
  bool valid = true;

  while (valid && cursor.pos < text.size()) {
    const char c = text[cursor.pos];

    if (*stop && strchr(stop, c))
      break;

    // Outside of references, the character after a backslash is plain text.
    // Both stay, and a backslash at the end of the value is doubled.
    if (c == '\\' && !*stop) {
      out += c;
      out += cursor.pos + 1 < text.size() ? text[cursor.pos + 1] : c;
      cursor.pos += 2;
    } else if (c == '$') {
      valid = expandDollar(cursor, out);
    } else {
      out += c;
      ++cursor.pos;
    }
  }

  --depth;
  return valid;
}

bool Table::expandDollar(Cursor &cursor, std::string &out) const {
  const std::string &text = cursor.text;
  const char next = cursor.pos + 1 < text.size() ? text[cursor.pos + 1] : 0;

  if (next == '(' || next == '{' || next == '[') {
    cursor.pos += 2;
    return expandReference(cursor, next == '(' ? ')' : next == '{' ? '}' : ']',
                           out);
  }

  // "$$" is a literal dollar sign that starts no reference.
  if (next == '$') {
    out += '$';
    cursor.pos += 2;
    return true;
  }

  ++cursor.pos;

  if (!isNameCharacter(next) || isDigit(next)) {
    out += '$';
    return true;
  }

  // The name of $NAME may have dots, and a $(...) can follow it as its last
  // part: "$A.b" is the setting "A.b", and "$A_$(B)c" the one that
  // $(A_$(B)) stands for, with a "c" after it.
  std::string name;

  while (cursor.pos < text.size() && (isNameCharacter(text[cursor.pos]) ||
                                      text[cursor.pos] == '.'))
    name += text[cursor.pos++];

  if (text.compare(cursor.pos, 2, "$(") == 0) {
    cursor.pos += 2;

    if (!expandReference(cursor, ')', name))
      return false;
  }

  std::string value;
  out += lookUp(name, cursor, value) ? value : "$" + name;
  return true;
}

// The end of the text closes a reference, too.
bool Table::expandReference(Cursor &cursor, char close,
                            std::string &out) const {
  const std::string &text = cursor.text;
  const size_t start = cursor.pos;
  const char stopName[] = {':', close, 0};
  std::string name;
  std::string value;

  if (!expandText(cursor, stopName, name))
    return false;

  lookUp(name, cursor, value);

  // Modifiers but default have no effect on an empty value, but they have on
  // the empty result of one before: $(UNSET:dir) is empty and
  // $(UNSET:default=:dir) is "./".
  bool present = !value.empty();

  while (cursor.pos < text.size() && text[cursor.pos] == ':') {
    ++cursor.pos;
    std::string modifier;

    while (cursor.pos < text.size() && (isNameCharacter(text[cursor.pos]) ||
                                        text[cursor.pos] == '-' ||
                                        text[cursor.pos] == '.'))
      modifier += text[cursor.pos++];

    const bool argument = !modifier.empty() && cursor.pos < text.size() &&
                          text[cursor.pos] == '=';

    if (argument) {
      if (!expandText(cursor, stopName, modifier))
        return false;
    } else {
      // Anything else after the name disables the modifier, as in
      // $(NAME:upper ), and references are not expanded in it. So does the
      // end of the text.
      const size_t end = text.find_first_of(stopName, cursor.pos);

      if (end != cursor.pos)
        modifier.clear();

      cursor.pos = std::min(end, text.size());
    }

    if (!chargeLength(name == "inherited" ? cursor.name : name,
                      value.size())) {
      value.clear();
      continue;
    }

    if (modifier.empty())
      continue;

    present |= modifier.compare(0, 8, "default=") == 0;
    std::string changed = value;

    if (applyModifier(modifier, changed)) {
      if (present)
        value = changed;

      continue;
    }

    warn("unknown modifier '" + modifier + "' in $(" +
         text.substr(start, cursor.pos - start) + ")");

    // An unknown modifier has no effect, but one with an argument is an
    // error that ends the value before the reference.
    if (argument)
      return false;
  }

  if (cursor.pos < text.size())
    ++cursor.pos;

  out += value;
  return true;
}

bool Table::lookUp(const std::string &name, Cursor &cursor,
                   std::string &value) const {
  if (!findValue(name, cursor, value))
    return false;

  if (keepPaths && isPathSetting(name))
    markPath(value);

  return true;
}

bool Table::findValue(const std::string &name, Cursor &cursor,
                      std::string &value) const {
  std::vector<Frame> &stack = cursor.stack;
  size_t outer = stack.size();

  while (outer > 0 && stack[outer - 1].name != name)
    --outer;

  if (outer > 0) {
    // The setting is being expanded: the chain below its innermost
    // assignment on the stack (see table.h).
    const size_t below = stack[outer - 1].index;
    ++cutoffs;

    if (!isDefinedBelow(name, below))
      return false;

    value = evaluate(name, below, stack);
    return true;
  }

  if (isDefined(name)) {
    value = evaluate(name, assignments.size(), stack);
    return true;
  }

  if (name == "inherited" && !cursor.name.empty() &&
      isDefinedBelow(cursor.name, cursor.index)) {
    value = evaluate(cursor.name, cursor.index, stack);
    return true;
  }

  const auto variable = environment.find(name);

  if (variable == environment.end())
    return false;

  value = evaluateAssignment(name, variable->second, stack);
  return true;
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
  const size_t equals = modifier.find('=');
  const std::string name = modifier.substr(0, equals);

  if (equals != std::string::npos) {
    const std::string argument = modifier.substr(equals + 1);

    if (name == "default") {
      if (value.empty())
        value = argument;

      return true;
    }

    std::string (*change)(const std::string &, const std::string &);

    if (name == "base")
      change = [](const std::string &path, const std::string &base) {
        const std::string suffix = getSuffix(path);
        return replaceFile(path, base) + (suffix.empty() ? "." : suffix);
      };
    else if (name == "file")
      change = replaceFile;
    else if (name == "dir")
      change = replaceDir;
    else if (name == "suffix")
      change = replaceSuffix;
    else if (name == "relativeto")
      // The way from the value to DIR, as Apple's xcodebuild resolves it:
      // $(H5:relativeto=/a/b) with H5 = /a/b/c/d is "../..".
      change = [](const std::string &path, const std::string &dir) {
        return relativeTo(dir, path);
      };
    else
      return false;

    value = change(value, argument);
    return true;
  }

  if (name == "lower") {
    for (char &c : value) {
      if (c >= 'A' && c <= 'Z')
        c = static_cast<char>(c - 'A' + 'a');
    }
  } else if (name == "upper") {
    for (char &c : value) {
      if (c >= 'a' && c <= 'z')
        c = static_cast<char>(c - 'a' + 'A');
    }
  } else if (name == "identifier") {
    value = toIdentifier(value, /*keepNonASCII=*/false);
  } else if (name == "c99extidentifier") {
    value = toIdentifier(value, /*keepNonASCII=*/true);
  } else if (name == "rfc1034identifier") {
    value = toRFC1034Identifier(value);
  } else if (name == "quote") {
    value = quote(value);
  } else if (name == "base") {
    value = getBase(value);
  } else if (name == "file") {
    value = getFile(value);
  } else if (name == "dir") {
    value = getDir(value);
  } else if (name == "suffix") {
    value = getSuffix(value);
  } else if (name == "standardizepath") {
    value = standardize(value);
  } else if (name == "not") {
    value = value == "YES" ? "NO" : "YES";
  } else {
    return false;
  }

  return true;
}

bool isYes(const std::string &value) {
  return !value.empty() && strchr("yYtT123456789", value[0]);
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

std::string escapeValue(const std::string &text) {
  std::string out;
  bool escaped = false; // by a backslash, which stays in the value

  for (char c : text) {
    if (c == '$' && !escaped)
      out += '$';

    out += c;
    escaped = c == '\\' && !escaped;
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
        item += unmark(value[i]);
      }
    } else if (c == '\\' && i + 1 < value.size()) {
      haveItem = true;
      item += unmark(value[++i]);
    } else {
      haveItem = true;
      item += unmark(c);
    }
  }

  if (haveItem)
    items.push_back(item);

  return items;
}

std::vector<std::string> expandLists(const Table &table,
                                     const std::string &references) {
  std::vector<std::string> items;

  for (const std::string &reference : splitList(references)) {
    const std::vector<std::string> list = table.expandList(reference);
    items.insert(items.end(), list.begin(), list.end());
  }

  return items;
}

} // namespace settings

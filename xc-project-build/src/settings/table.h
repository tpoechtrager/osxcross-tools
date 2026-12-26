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


#ifndef OSXCROSS_XC_PROJECT_BUILD_SETTINGS_TABLE_H
#define OSXCROSS_XC_PROJECT_BUILD_SETTINGS_TABLE_H

// The build settings of a target in one configuration, and the expansion
// of references to settings in their values.
//
// All assignments of a setting form a chain from the lowest priority
// (defaults) to the highest (the command line). The value of a setting
// comes from the last assignment in the chain whose conditions match;
// $(inherited) in it stands for the value that the chain has below that
// assignment, also if that one comes from the same file or level.
//
// References: $(NAME), ${NAME}, $[NAME] and $NAME; the name may itself contain
// references ($(FLAGS_$(CONFIGURATION))). Modifiers follow the name,
// separated by colons, and are applied from left to right:
// $(PRODUCT_NAME:rfc1034identifier:lower). See applyModifier().
// "$$" is a dollar sign, and "\$" in a value starts no reference (the
// backslash stays). Without an assignment of the setting, its environment
// variable is used; if there is none either, $(NAME) and ${NAME} are empty,
// whatever characters NAME has, and $NAME stays as it is. "http:/$()/x" in
// an .xcconfig file is thus the way to write "http://x".
//
// A reference to a setting that is being expanded, in its own value or
// through other settings, stands for the chain below the assignment of it
// that is expanded last, as $(inherited) in that assignment would: with
// "V = v" and "V = $(V) w", V is "v w". Without a matching assignment
// below, $(NAME) and ${NAME} are empty and $NAME stays as it is ("S = $S s"
// gives "$S s"). Measured with Apple's xcodebuild (Xcode 26.6,
// -showBuildSettings with -xcconfig), also for settings of lower levels and
// for cycles through several settings, which are no error.
//
// Where a value is a list, the items are those of the text that was written:
// a reference to a path setting such as $(SRCROOT) stays one item, or a part
// of one, whatever spaces and quotes the path has (measured with Xcode 27.3,
// for SRCROOT, PROJECT_DIR, SYMROOT and BUILT_PRODUCTS_DIR; the other path
// settings are assumed to be alike). References to other settings are split
// with their values. getList() and expandList() do this.
//
// The end of the value closes an open "$(". A modifier with an argument that
// it does not take ends the value before the reference.

#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "settings/assignment.h"

namespace settings {

class Table {
public:
  Table()
      : keepPaths(false), projectStart(0), problems(0), cutoffs(0),
        depth(0), deepest(0), tooDeep(0), steps(0), expansion(0),
        reevaluations(0) {}

  // Adds an assignment above all that were added before.
  void push(const Assignment &assignment);
  void push(const std::string &name, const std::string &value);

  // An environment variable: only references to it by other settings see it,
  // not get(), isDefined() or getNames().
  void pushEnvironment(const std::string &name, const std::string &value);

  // Removes all assignments of a setting, so that it is not defined.
  void remove(const std::string &name);

  // Marks where the assignments of the project, its .xcconfig files and
  // the command line start. A setting whose last assignment is one of
  // these is not listed by getNames() if its value is empty, as in Apple's
  // -showBuildSettings (measured with $(X:suffix) of a path without a
  // suffix and with INSTALL_PATH = ""); a default with an empty value is
  // listed.
  void markProjectLevels() { projectStart = assignments.size(); }

  // The values for the conditions of assignments.
  void setConditionValues(const ConditionValues &values);
  const ConditionValues &getConditionValues() const { return conditions; }

  // The expanded value; empty if no assignment matches.
  std::string get(const std::string &name) const;
  // True if an assignment of the setting matches the conditions.
  bool isDefined(const std::string &name) const;
  // The origin of the assignment that the value comes from; empty if it has
  // none or no assignment matches.
  std::string getOrigin(const std::string &name) const;
  // The value as a boolean, see isYes().
  bool isYes(const std::string &name) const;
  // Expands the references in text; $(inherited) is empty in it.
  std::string expand(const std::string &text) const;
  // The items of a setting and of an expanded text.
  std::vector<std::string> getList(const std::string &name) const;
  std::vector<std::string> expandList(const std::string &text) const;
  // The settings that have a matching assignment, sorted by name, without
  // the empty ones of markProjectLevels() and those whose expansion met a
  // limit.
  std::vector<std::string> getNames() const;

  // References nested too deeply, too many steps and unknown modifiers
  // found so far, each once.
  const std::vector<std::string> &getWarnings() const { return warnings; }

private:
  struct Frame {
    std::string name;
    size_t index;
    size_t context; // of the stack up to this frame (see contexts)
  };

  struct Evaluated {
    std::string value;
    size_t problems; // found while the value was expanded
  };

  // A value with a cutoff, which depends on the context of the stack, and
  // what its evaluation added to the counters.
  struct Repeated {
    Repeated() : seen(0), steps(0), problems(0), cutoffs(0), nesting(0) {}

    unsigned seen; // evaluations so far; the second one is kept
    std::string value;
    size_t steps;
    size_t problems;
    size_t cutoffs;
    size_t nesting; // the depth that the evaluation added at most
  };

  // The value of the chain of a setting below the assignment at 'below'
  // (an index into assignments, or assignments.size() for the whole
  // chain).
  std::string evaluate(const std::string &name, size_t below,
                       std::vector<Frame> &stack) const;
  // The table that getList() and expandList() use, in which the values of
  // path settings are marked so that splitList() does not split them.
  const Table &getListTable() const;
  // evaluate() without the use of repeated.
  std::string evaluateChain(const std::string &name, size_t below,
                            std::vector<Frame> &stack) const;
  std::string evaluateAssignment(const std::string &name, size_t index,
                                 std::vector<Frame> &stack) const;

  // A text that is being expanded as the value of the assignment at 'index'
  // of 'name'.
  struct Cursor {
    const std::string &text;
    size_t pos;
    const std::string &name;
    size_t index;
    std::vector<Frame> &stack;
  };

  std::string expandValue(const std::string &text, const std::string &name,
                          size_t index, std::vector<Frame> &stack) const;
  // Appends the expanded text up to one of the characters in 'stop' or the
  // end; 'stop' is empty for a whole value. These three return false for an
  // error that ends the value.
  bool expandText(Cursor &cursor, const char *stop, std::string &out) const;
  bool expandDollar(Cursor &cursor, std::string &out) const;
  // The reference whose "$(" or "${" is before the cursor.
  bool expandReference(Cursor &cursor, char close, std::string &out) const;
  // False if there is no value for a reference to 'name'.
  bool lookUp(const std::string &name, Cursor &cursor,
              std::string &value) const;
  // lookUp() without the mark of getListTable().
  bool findValue(const std::string &name, Cursor &cursor,
                 std::string &value) const;
  // True if an assignment of the setting below 'below' matches the
  // conditions.
  bool isDefinedBelow(const std::string &name, size_t below) const;
  // The context after a frame (name, index) is pushed onto the context
  // 'below'.
  size_t pushContext(size_t below, const std::string &name,
                     size_t index) const;
  // Adds the work on a value of 'length' bytes (a copy or a pass of a
  // modifier) to the steps: one step for each KiB. False, with the outcome
  // of the step limit, if the steps pass the limit.
  bool chargeLength(const std::string &name, size_t length) const;
  void clearRepeated() const;
  void warn(const std::string &message) const;

  bool keepPaths; // set in the table of getListTable()
  mutable std::shared_ptr<const Table> listTable;
  std::vector<Assignment> assignments;
  std::map<std::string, std::vector<size_t>> byName;
  std::map<std::string, size_t> environment;
  size_t projectStart;
  ConditionValues conditions;
  mutable std::map<std::string, std::string> cache;
  // Counts the limits met so far; a change while a setting is evaluated
  // makes that setting invalid.
  mutable size_t problems;
  mutable std::set<std::string> invalid;
  mutable std::vector<std::string> warnings;
  // The value of each assignment, by name and index, that was expanded
  // without a cutoff. Without it, settings that refer to the same
  // setting several times take exponential time.
  mutable std::map<std::pair<std::string, size_t>, Evaluated> evaluated;
  // Cycles and references nested too deeply, met so far.
  mutable size_t cutoffs;
  mutable size_t depth;   // of the expansion in progress
  mutable size_t deepest; // the largest depth of the evaluation in progress
  mutable size_t tooDeep; // the times the depth reached its limit
  mutable size_t steps;   // of the expansion in progress
  // The number of the expansion in progress, counted from 1, and the
  // number of the last expansion that evaluated each assignment.
  mutable size_t expansion;
  mutable std::vector<size_t> evaluatedIn;
  // Assignments evaluated again in the expansion in progress.
  mutable size_t reevaluations;
  // The contexts of the stack during an expansion: for each setting on
  // the stack, the index of its innermost frame, sorted by name. That is
  // all that a reference looks at. A context is identified by its index in
  // contextList; the empty stack is 0. 'nextContext' gives the context
  // after a frame (name, index) is pushed onto a context.
  typedef std::vector<std::pair<std::string, size_t>> Context;
  mutable std::vector<Context> contextList;
  mutable std::map<Context, size_t> contexts;
  mutable std::map<std::pair<size_t, std::pair<std::string, size_t>>, size_t>
      nextContext;
  // Values with a cutoff, by the context, the name and 'below', during an
  // expansion.
  mutable std::map<std::tuple<size_t, std::string, size_t>, Repeated>
      repeated;
};

// Applies a modifier to a value:
//
//   lower, upper            ASCII case
//   identifier              every character but A-Z a-z 0-9 _ and a leading
//                           digit become _
//   c99extidentifier        the same, but bytes of non-ASCII characters
//                           are kept
//   rfc1034identifier       every character but A-Z a-z 0-9 - and a leading
//                           digit become -
//   quote                   a backslash before spaces, tabs, quotes and
//                           backslashes; "" for an empty value
//   base, file, dir, suffix the parts of a path: "a/b.c.d" -> "b.c", "b.c.d",
//                           "a/" (with the slash), ".d"; a path that ends
//                           with a slash has no file, and a name without
//                           a slash has the directory "./"
//   base=TEXT, file=TEXT, dir=TEXT, suffix=TEXT
//                           the path with this part replaced
//   standardizepath         removes "." components, double and trailing
//                           slashes, and ".." components of absolute paths
//   default=TEXT            TEXT if the value is empty
//   not                     NO for YES, YES for other values
//   relativeto=DIR          the path from the value to DIR (the value is
//                           the starting point, so "/a/b/c/d" with DIR
//                           /a/b gives "../.."), if both are absolute
//
// False for an unknown modifier or argument, which leaves the value as it
// is.
bool applyModifier(const std::string &modifier, std::string &value);

// A value as a boolean, as Xcode reads it: true if it starts with y, Y, t, T
// or a digit other than 0, so also for "YES_ERROR" and "true".
bool isYes(const std::string &value);

// Joins the elements of a setting that project.pbxproj gives as an array
// with spaces. Quotes and spaces inside an element stay as they are, so
// that an element "b c" becomes two list items, as in Xcode.
std::string joinList(const std::vector<std::string> &items);

// The value of an assignment that expands to text as it is, for paths and
// names that are not written by the project or the user.
std::string escapeValue(const std::string &text);

// Splits a value into the items of a list as Xcode does: at spaces and
// tabs, where quotes group and a backslash escapes the next character. The
// marked characters of Table::getList() become what they stand for.
std::vector<std::string> splitList(const std::string &value);

// The items of references to lists that spaces separate, such as
// "$(LD_FLAGS) $(OTHER_LDFLAGS)". A quote that one list does not close ends
// with that list.
std::vector<std::string> expandLists(const Table &table,
                                     const std::string &references);

} // namespace settings

#endif // OSXCROSS_XC_PROJECT_BUILD_SETTINGS_TABLE_H

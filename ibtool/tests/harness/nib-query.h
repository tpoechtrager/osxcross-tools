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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_QUERY_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_QUERY_H

// Compiling documents in tests and looking into the NIBs.

#include <string>
#include <vector>

#include "common/formats/resources/nib-archive.h"
#include "harness/run.h"

namespace harness {

// The document of tests/data/.
std::string readData(const std::string &name);

// Writes the document to Base.lproj/<name> in the temporary directory and
// compiles it to "out/". Returns the run.
Result compile(const std::string &name, const std::string &document,
               const std::vector<std::string> &options);

// Compiles two iOS storyboards for 17.0 and fails unless every product of the
// one is that of the other.
void checkSameOutput(const std::string &first, const std::string &second);

// The NIB of the last compile().
resources::NibArchive readNib(const std::string &name);

// Each object of NSObjectsKeys as "<class> <title or class name>".
std::vector<std::string> getObjects(const resources::NibArchive &archive);

// The menu item or menu with this title, as the archive has it.
size_t findTitled(const resources::NibArchive &archive,
                  const std::string &className, const std::string &title);

// The value of 'key' as text: a number, the text of a string or the class of
// an object, "nil", or "-" if the object does not have the key.
std::string get(const resources::NibArchive &archive, size_t object,
                const std::string &key);

// Replaces the first 'from' in 'text' by 'to'; fails the test if it is not
// there.
std::string change(std::string text, const std::string &from,
                   const std::string &to);

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_QUERY_H

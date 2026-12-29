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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#include "command/execute.h"

#include <cerrno>
#include <cstring>
#include <ostream>

#include "command/value.h"
#include "common/base/plist/load.h"
#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "output/print.h"

namespace command {

namespace {

const char *const Help =
    "Commands:\n"
    "    Help                        print this text\n"
    "    Exit                        end without saving\n"
    "    Save                        save the changes\n"
    "    Revert                      read the saved file again\n"
    "    Clear [<type>]              remove everything\n"
    "    Print [<entry>]             print an entry, or the whole file\n"
    "    Set <entry> <value>         change the value of an entry\n"
    "    Add <entry> <type> [<value>]\n"
    "                                add an entry\n"
    "    Copy <entry> <new entry>    copy an entry\n"
    "    Delete <entry>              remove an entry\n"
    "    Merge <file> [<entry>]      add the entries of a property list\n"
    "    Import <entry> <file>       set an entry to the content of a file\n"
    "Entries are names separated by colons, array elements by their number\n"
    "from 0: :CFBundleDocumentTypes:0:CFBundleTypeName\n"
    "Types: string array dict bool real integer date data\n";

bool isContainer(const plist::Value &value) {
  return value.isDict() || value.isArray();
}

Status reportUnclosed(std::ostream &out, const char *what,
                      const char *command) {
  out << "Parse Error: Unclosed Quotes\n"
      << what << " Required for " << command << " Command\n";
  return ABORT;
}

// Writes 'data' to 'path', in place if it exists; false with errno.
bool writeFile(const std::string &path, const util::Bytes &data) {
  platform::FileInfo info;
  std::string error;

  if (platform::getFileInfo(path, /*followLinks=*/true, info))
    return platform::overwriteFile(path, data, error);

  if (errno != ENOENT)
    return false;

  // A link to nothing: create its target.
  if (platform::getFileInfo(path, /*followLinks=*/false, info))
    return util::writeFile(path, data);

  util::OutputFile output;
  return output.open(path, /*overwrite=*/false, {}, error) &&
         output.write(data.data(), data.size()) && output.commit(error);
}

// Whether a component of 'path' is a symbolic link. This is a check before the
// file is opened, not a protection against other processes.
bool hasLink(const std::string &name) {
  const std::string path = platform::normalizePath(name);

  for (size_t end = 1; end <= path.size(); ++end) {
    if (end < path.size() && path[end] != '/')
      continue;

    platform::FileInfo info;

    if (platform::getFileInfo(path.substr(0, end), /*followLinks=*/false,
                              info) &&
        info.type == platform::FILE_SYMLINK)
      return true;
  }

  return false;
}

const char *const LinkError = "Too many levels of symbolic links";

} // unnamed namespace

bool Session::readList(const std::string &name, plist::Value &value) {
  util::Bytes data;

  if (!util::readFile(name, data)) {
    err << "Error Opening File: " << name << " [" << strerror(errno) << "]\n";
    return false;
  }

  plist::Loaded loaded;

  if (!plist::load(util::toString(data), /*json=*/false, loaded)) {
    err << loaded.error << "\n";
    return false;
  }

  value = loaded.value;
  return true;
}

bool Session::load() {
  platform::FileInfo info;
  root = plist::makeDict();
  modified = false;

  if (noLinks && hasLink(file)) {
    err << "Error Opening File: " << file << " [" << LinkError << "]\n";
    out << "Error Reading File: " << file << "\n";
    return false;
  }

  // A file that cannot be read is not taken for a missing one, whose content
  // would be lost.
  if (!platform::getFileInfo(file, /*followLinks=*/true, info) &&
      errno == ENOENT) {
    out << "File Doesn't Exist, Will Create: " << file << "\n";
    return true;
  }

  if (readList(file, root))
    return true;

  out << "Error Reading File: " << file << "\n";
  return false;
}

bool Session::save() {
  std::string error;

  if (!plist::check(root, plist::XML_FORMAT, error)) {
    err << "Error Converting Property List: " << file << " [(null)]\n";
    return false;
  }

  if (noLinks && hasLink(file)) {
    err << "Error Opening Destination: " << file << " [" << LinkError << "]\n";
    return false;
  }

  if (!writeFile(file, util::toBytes(plist::writeXML(root)))) {
    err << "Error Opening Destination: " << file << " [" << strerror(errno)
        << "]\n";
    return false;
  }

  modified = false;
  return true;
}

bool Session::readPath(const std::string &line, size_t &pos,
                       const char *command, Path &path) {
  Word word;

  if (!readWord(line, pos, word)) {
    reportUnclosed(out, "Entry", command);
    return false;
  }

  path = makePath(word);
  return true;
}

plist::Value *Session::getEntry(const Path &path, const char *command) {
  plist::Value *entry = find(root, path.keys);

  if (!entry || entry->type == plist::Value::NONE) {
    err << command << ": Entry, \"" << path.text << "\", Does Not Exist\n";
    return nullptr;
  }

  return entry;
}

Status Session::addEntry(const Path &path, const plist::Value &value,
                         const char *command) {
  switch (insert(root, path, value)) {
  case ADDED:
    return DONE;
  case EXISTS:
    err << command << ": \"" << path.text << "\" Entry Already Exists\n";
    break;
  case CANNOT:
    err << command << ": Can't Add Entry, \"" << path.text
        << "\", to Parent\n";
    break;
  }

  return FAILED;
}

Status Session::print(const std::string &line, size_t pos) {
  Word word;

  // Apple's tool crashes on a quote without its end here.
  if (!readWord(line, pos, word)) {
    out << "Parse Error: Unclosed Quotes\n";
    return ABORT;
  }

  const plist::Value *entry = getEntry(makePath(word), "Print");

  if (!entry)
    return FAILED;

  std::string error;

  if (!xml)
    out << output::print(*entry) << "\n";
  else if (plist::check(*entry, plist::XML_FORMAT, error))
    out << plist::writeXML(*entry);

  return DONE;
}

Status Session::set(const std::string &line, size_t pos) {
  Path path;

  if (!readPath(line, pos, "Set", path))
    return ABORT;

  std::string text, error;

  if (!readValue(line, pos, text))
    return reportUnclosed(out, "Value", "Set");

  plist::Value *entry = getEntry(path, "Set");

  if (!entry)
    return FAILED;

  if (isContainer(*entry)) {
    err << "Set: Cannot Perform Set On Containers\n";
    return FAILED;
  }

  if (path.trailing || entry->type == plist::Value::UID) {
    err << "Set: Internal Error Occurred\n";
    return FAILED;
  }

  plist::Value value;

  // A value of the wrong form is only reported.
  if (makeValue(entry->type, text, value, error))
    *entry = value;
  else
    out << error << "\n";

  return DONE;
}

Status Session::add(const std::string &line, size_t pos) {
  Path path;

  if (!readPath(line, pos, "Add", path))
    return ABORT;

  Word typeWord;
  const bool closed = readWord(line, pos, typeWord);
  const plist::Value::Type type = findType(typeWord.text);

  if (!closed || type == plist::Value::NONE) {
    out << "Unrecognized Type: " << typeWord.text << "\n";
    return ABORT;
  }

  // Add "" is refused, unlike a path of colons.
  if (path.text.empty()) {
    out << "Entry Required for Add Command\n";
    return ABORT;
  }

  std::string text, error;

  // Here and for a value of the wrong form, nothing is added and the exit
  // status stays 0.
  if (!readValue(line, pos, text)) {
    out << "Parse Error: Unclosed Quotes\n";
    return DONE;
  }

  plist::Value value;

  if (!makeValue(type, text, value, error)) {
    out << error << "\n";
    return DONE;
  }

  if (root.type == plist::Value::NONE) {
    err << "Add: Entry, \"" << path.text << "\", Incorrectly Specified\n";
    return FAILED;
  }

  return addEntry(path, value, "Add");
}

Status Session::copy(const std::string &line, size_t pos) {
  Path from, to;

  if (!readPath(line, pos, "Copy", from) || !readPath(line, pos, "Copy", to))
    return ABORT;

  const plist::Value *entry = getEntry(from, "Copy");

  if (!entry)
    return FAILED;

  // A copy: adding may move the entry, and it may be copied into itself.
  const plist::Value value = *entry;
  return addEntry(to, value, "Copy");
}

Status Session::remove(const std::string &line, size_t pos) {
  Path path;

  if (!readPath(line, pos, "Delete", path))
    return ABORT;

  if (path.keys.empty()) {
    out << "Working Container has become Invalid.  Setting to :\n";
    return DONE;
  }

  if (!getEntry(path, "Delete"))
    return FAILED;

  erase(root, path);
  return DONE;
}

Status Session::merge(const std::string &line, size_t pos) {
  Word name;
  Path path;

  if (!readWord(line, pos, name))
    return reportUnclosed(out, "Entry", "Merge");

  if (!readPath(line, pos, "Merge", path))
    return ABORT;

  plist::Value *target = find(root, path.keys);

  if (!target) {
    err << "Merge: \"" << path.text << "\" Entry Does Not Exist\n";
    return FAILED;
  }

  if (!isContainer(*target)) {
    err << "Merge: Specified Entry Must Be a Container\n";
    return FAILED;
  }

  plist::Value source;

  if (!readList(name.text, source)) {
    err << "Merge: Error Reading File: " << name.text << "\n";
    return FAILED;
  }

  if (isContainer(source) && source.type != target->type) {
    err << "Merge: Can't Add " << (source.isDict() ? "dict" : "array")
        << " Entries to " << (target->isDict() ? "dict" : "array") << "\n";
    return FAILED;
  }

  // Another kind of value is one entry, with the key "" in a dictionary.
  if (!isContainer(source)) {
    plist::Value list =
        target->isDict() ? plist::makeDict() : plist::makeArray();

    if (list.isDict())
      list.set(std::string(), source);
    else
      list.append(source);

    source = list;
  }

  for (size_t i = 0; i < source.size(); ++i) {
    if (target->isArray()) {
      target->append(source.values[i]);
    } else if ((*target)[source.keys[i].c_str()].type != plist::Value::NONE) {
      out << "Duplicate Entry Was Skipped: " << source.keys[i] << "\n";
    } else {
      target->set(source.keys[i], source.values[i]);
    }
  }

  return DONE;
}

Status Session::importFile(const std::string &line, size_t pos) {
  Path path;
  Word name;

  if (!readPath(line, pos, "Import", path))
    return ABORT;

  if (!readWord(line, pos, name))
    return reportUnclosed(out, "Value", "Import");

  plist::Value *entry = find(root, path.keys);

  if (entry && isContainer(*entry)) {
    err << "Import: Specified Entry Must Not Be a Container\n";
    return FAILED;
  }

  util::Bytes data;

  if (!util::readFile(name.text, data)) {
    err << "Error Opening File: " << name.text << " [" << strerror(errno)
        << "]\nImport: Error Reading File: " << name.text << "\n";
    return FAILED;
  }

  if (!entry) {
    plist::Value value = plist::makeData(util::toString(data));
    return addEntry(path, value, "Import");
  }

  // An entry keeps its type, as with Set.
  plist::Value value;
  std::string error;

  // Other types than data take the content up to the first zero byte.
  std::string text = util::toString(data);

  if (entry->type != plist::Value::DATA)
    text = text.substr(0, text.find('\0'));

  if (makeValue(entry->type, text, value, error))
    *entry = value;
  else
    out << error << "\n";

  return DONE;
}

Status Session::clear(const std::string &line, size_t pos) {
  Word word;

  if (!readWord(line, pos, word))
    return reportUnclosed(out, "Value", "Clear");

  plist::Value::Type type = findType(word.text);

  if (type == plist::Value::NONE) {
    out << "Unrecognized Type: " << word.text << "\n";
    type = plist::Value::DICT;
  }

  out << "Initializing Plist...\n";
  std::string error;

  // There is no date without a value: nothing is left to save.
  // Clear data leaves one zero byte.
  if (!makeValue(type,
                 std::string(type == plist::Value::DATA ? 1 : 0, '\0'), root,
                 error)) {
    out << error << "\n";
    root = plist::Value();
  }

  return DONE;
}

Status Session::run(const std::string &line) {
  size_t pos = 0;
  const Name name = findName(line, pos);

  // Apple's tool saves after these commands, also after one that failed.
  if (name >= CLEAR && name != PRINT && name != UNKNOWN)
    modified = true;

  switch (name) {
  case HELP:
    out << Help;
    return DONE;
  case EXIT:
    return QUIT;
  case SAVE:
    out << "Saving...\n";
    return save() ? DONE : FAILED;
  case REVERT:
    out << "Reverting to last saved state...\n";
    return load() ? DONE : FAILED;
  case CLEAR:
    return clear(line, pos);
  case PRINT:
    return print(line, pos);
  case SET:
    return set(line, pos);
  case ADD:
    return add(line, pos);
  case COPY:
    return copy(line, pos);
  case DELETE:
    return remove(line, pos);
  case MERGE:
    return merge(line, pos);
  case IMPORT:
    return importFile(line, pos);
  case UNKNOWN:
    break;
  }

  out << "Unrecognized Command\n";
  return ABORT;
}

} // namespace command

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
#include "common/formats/extract/tree-writer.h"

#include <algorithm>
#include <cerrno>

#include "common/formats/extract/names.h"

namespace unpack {

namespace {

// The operations that may be queued. A directory is written by one thread, so
// there must be enough operations for several directories.
const size_t MaxQueued = 8192;

// The content of a larger file is written apart from the other names of its
// directory.
const uint64_t MaxInlineSize = 256u << 10;

// The size of the pieces in which content is read and written.
const size_t PieceSize = 1u << 20;

// A sleeping worker is woken when this many tasks wait. Waking one for every
// small file costs more than writing it.
const size_t TasksPerWake = 16;

// What the caller and each worker may have open besides the counted
// descriptors.
const unsigned SpareDescriptors = 96;
const unsigned DescriptorsPerThread = 6;
const unsigned MinDescriptors = 16;

const uint64_t NoNumber = UINT64_MAX;

std::string lastComponent(const std::string &path) {
  return path.substr(path.rfind('/') + 1); // npos + 1 is 0
}

} // unnamed namespace

struct TreeNode {
  TreeNode() : parent(nullptr), first(nullptr), last(nullptr), rests(0),
           ready(false), busy(false) {}

  std::string path;
  TreeNode *parent; // null if the directory above existed before
  // With the mutex:
  TreeWriter::Handle handle; // null if it is not kept open
  TreeOperation *first; // what is to be done in it and did not start
  TreeOperation *last;
  uint64_t rests; // counts the changes between resting and working
  bool ready;     // it was created
  bool busy;      // it has a task, or a worker has it
};

struct TreeOperation {
  enum Kind { NOTE, CREATED, DIRECTORY, FILE, SYMLINK, ATTRIBUTES };

  explicit TreeOperation(Kind kind)
      : kind(kind), number(0), node(nullptr), child(nullptr), bytes(0),
        next(nullptr), made(false), unread(false), done(false) {}

  const Kind kind;
  uint64_t number;
  std::string path;
  Entry entry;
  std::string line;
  TreeNode *node;  // where the name is created; null for the caller's
  TreeNode *child; // DIRECTORY: the new one
  std::shared_ptr<FileContent> content;
  std::unique_ptr<OutputFile> file;
  // Of 'file', while its content is written apart from the node, and for a
  // directory of the caller until the result is taken.
  TreeWriter::Handle parent;
  size_t bytes; // of memory
  TreeOperation *next;

  // The result. 'done' is written and read with the mutex, the others are
  // the worker's before and the caller's after.
  std::string error;
  // What could not be removed, also if the operation was skipped.
  std::string leftover;
  bool made;   // 'path' exists now because of it
  bool unread; // the error is one of 'content'
  bool done;
};

std::unique_ptr<TreeWriter> TreeWriter::create(platform::Directory &root,
                                               unsigned threads,
                                               Progress *progress,
                                               size_t maxQueuedBytes) {
  std::unique_ptr<TreeWriter> writer;
  const unsigned limit = platform::getDescriptorLimit();

  if (threads < 2 || (platform::getUmask() & 0700) != 0 ||
      limit < SpareDescriptors + MinDescriptors + 2 * DescriptorsPerThread)
    return writer;

  threads = std::min(threads, (limit - SpareDescriptors - MinDescriptors) /
                                  DescriptorsPerThread);
  writer.reset(new TreeWriter(root, progress,
                              limit - SpareDescriptors -
                                  threads * DescriptorsPerThread,
                              maxQueuedBytes));

  TreeWriter *const self = writer.get();

  for (unsigned i = 0; i < threads; i++) {
    std::unique_ptr<platform::Thread> thread(new platform::Thread);

    if (!thread->start([self] { self->work(); }))
      break;

    writer->threads.push_back(std::move(thread));
  }

  if (writer->threads.empty())
    writer.reset();

  return writer;
}

TreeWriter::TreeWriter(platform::Directory &root, Progress *progress,
                       unsigned descriptors, size_t maxQueuedBytes)
    : root(root), progress(progress),
      maxNodes(std::min(256u, descriptors / 4)),
      maxFiles(std::min(256u, descriptors / 4)),
      maxHandles(std::min(256u, descriptors / 4)),
      maxQueuedBytes(maxQueuedBytes), nextNumber(1),
      queuedBytes(0), handles(0), files(0), failed(false), idle(0),
      unwoken(0), openFiles(0), openNodes(0), failedNumber(NoNumber),
      written(0), announced(0), awaited(nullptr), waiting(false),
      stopping(false) {}

TreeWriter::~TreeWriter() {
  std::string error;
  settle(error);

  {
    platform::MutexLock lock(mutex);
    stopping = true;
  }

  workReady.notifyAll();

  for (const std::unique_ptr<platform::Thread> &thread : threads)
    thread->join();
}

//
// The calling thread
//

void TreeWriter::note(const std::string &line) {
  if (line.empty() || progress == nullptr)
    return;

  std::unique_ptr<Operation> operation(new Operation(Operation::NOTE));
  operation->line = line;
  add(std::move(operation));
}

void TreeWriter::created(const std::string &path) {
  std::unique_ptr<Operation> operation(new Operation(Operation::CREATED));
  operation->path = path;
  operation->made = true;
  add(std::move(operation));
}

TreeWriter::Node *TreeWriter::addDirectory(const std::string &path) {
  nodes.emplace_back(new Node);
  Node *const node = nodes.back().get();
  node->path = path;
  node->ready = true;
  return node;
}

TreeWriter::Node *TreeWriter::makeDirectory(Node &parent,
                                            const std::string &path,
                                            const std::string &line) {
  std::unique_ptr<Operation> operation(new Operation(Operation::DIRECTORY));
  Node *const node = addDirectory(path);
  node->parent = &parent;
  node->ready = false;
  operation->path = path;
  operation->line = line;
  operation->node = &parent;
  operation->child = node;
  add(std::move(operation));
  return node;
}

void TreeWriter::makeFile(Node &parent, const std::string &path,
                          const Entry &entry,
                          const std::shared_ptr<FileContent> &content,
                          const std::string &line) {
  std::unique_ptr<Operation> operation(new Operation(Operation::FILE));
  operation->path = path;
  operation->entry = entry;
  operation->content = content;
  operation->line = line;
  operation->node = &parent;
  add(std::move(operation));
}

void TreeWriter::makeSymlink(Node &parent, const std::string &path,
                             const Entry &entry, const std::string &line) {
  std::unique_ptr<Operation> operation(new Operation(Operation::SYMLINK));
  operation->path = path;
  operation->entry = entry;
  operation->line = line;
  operation->node = &parent;
  add(std::move(operation));
}

void TreeWriter::setAttributes(Node &node, const Entry &entry) {
  std::unique_ptr<Operation> operation(new Operation(Operation::ATTRIBUTES));
  operation->path = node.path;
  operation->entry = entry;
  operation->node = &node;
  add(std::move(operation));
}

bool TreeWriter::shareDirectory(const platform::Directory &dir,
                                Handle &handle) {
  handle.reset();

  // The queued files hold the others.
  while (handles >= maxHandles)
    drain(queued.size() / 2);

  std::unique_ptr<platform::Directory> copy(new platform::Directory);

  if (!dir.duplicate(*copy))
    return false;

  handles++;
  handle = Handle(copy.release(), [this](platform::Directory *old) {
    handles--;
    delete old;
  });
  return true;
}

void TreeWriter::waitForFile() {
  platform::MutexLock lock(mutex);

  while (openFiles >= maxFiles) {
    wakeOne();
    waiting = true;
    resultReady.wait(mutex);
    waiting = false;
  }
}

void TreeWriter::fillFile(const Handle &parent,
                          std::unique_ptr<OutputFile> file,
                          const std::string &path, const Entry &entry,
                          const std::shared_ptr<FileContent> &content,
                          const std::string &line) {
  std::unique_ptr<Operation> operation(new Operation(Operation::FILE));
  operation->path = path;
  operation->entry = entry;
  operation->content = content;
  operation->line = line;
  operation->parent = parent;
  operation->file = std::move(file);
  operation->made = true;
  add(std::move(operation));
}

void TreeWriter::add(std::unique_ptr<Operation> operation) {
  Operation &added = *operation;
  added.number = nextNumber++;
  added.bytes = sizeof(added) + added.path.size() + added.entry.path.size() +
                added.entry.link.size() + added.line.size() +
                (added.content ? added.content->getMemory() : 0);

  // Below the limit again a quarter is free, so that this thread is not
  // woken for each operation.
  while (!queued.empty() && (queued.size() >= MaxQueued ||
                             queuedBytes + added.bytes > maxQueuedBytes))
    drain(queued.size() * 3 / 4);

  queuedBytes += added.bytes;
  queued.push_back(std::move(operation));
  platform::MutexLock lock(mutex);

  if (added.node != nullptr) {
    Node &node = *added.node;

    if (node.last != nullptr)
      node.last->next = &added;
    else
      node.first = &added;

    node.last = &added;
    schedule(node);
  } else if (added.file) {
    openFiles++;
    push(added.number, nullptr, &added);
  } else {
    added.done = true;
  }
}

void TreeWriter::drain(size_t keep) {
  std::vector<std::unique_ptr<Operation> > results;

  while (queued.size() > keep) {
    uint64_t bytes = 0;

    {
      platform::MutexLock lock(mutex);

      if (!queued.front()->done) {
        wakeOne();
        awaited = queued[queued.size() - keep - 1].get();

        if (awaited->done)
          awaited = queued.front().get();

        waiting = true;
        resultReady.wait(mutex);
        waiting = false;
        awaited = nullptr;
      }

      while (!queued.empty() && queued.front()->done) {
        results.push_back(std::move(queued.front()));
        queued.pop_front();
      }

      bytes = written;
      announced = bytes;
    }

    for (const std::unique_ptr<Operation> &result : results) {
      queuedBytes -= result->bytes;
      complete(*result);
    }

    results.clear();

    if (progress != nullptr)
      progress->update(files, bytes);
  }
}

// Takes the result of the oldest operation.
void TreeWriter::complete(Operation &operation) {
  const bool replaces = operation.file && operation.file->replacing;

  if (!failed && operation.error.empty() && replaces &&
      !operation.file->rename(*operation.parent, operation.entry,
                              operation.error)) {
    operation.file->remove(*operation.parent, &operation.leftover);
    operation.made = false;
    fail(operation.number);
  }

  if (!failed && operation.error.empty()) {
    if (operation.kind == Operation::FILE)
      files++;

    if (progress != nullptr && !operation.line.empty())
      progress->entry(operation.line);

    return;
  }

  // This is the first error, or the operation comes after it.
  if (!failed) {
    failed = true;
    failure = operation.error;

    if (operation.unread)
      unreadable = operation.content;
  } else if (operation.made) {
    std::string path = operation.path;

    // The name that it replaces is still that of the old entry.
    if (replaces)
      path.replace(path.size() - lastComponent(path).size(),
                   std::string::npos, operation.file->name);

    surplus.push_back(std::make_pair(
        path, operation.kind == Operation::DIRECTORY ||
                  operation.kind == Operation::CREATED));
  }

  failure += operation.leftover;
}

bool TreeWriter::hasFailed() const {
  return failedNumber.load() != NoNumber;
}

void TreeWriter::fail(uint64_t number) {
  platform::MutexLock lock(mutex);
  failedNumber = std::min(failedNumber.load(), number);
}

bool TreeWriter::settle(std::string &error) {
  drain(0);

  if (!failed)
    return true;

  undo();
  error = failure;
  return false;
}

uint64_t TreeWriter::getWritten() const {
  platform::MutexLock lock(mutex);
  return written;
}

size_t TreeWriter::getRestingCount() const {
  platform::MutexLock lock(mutex);
  return resting.size();
}

// Removes what was created after the failed operation, the last first. The
// paths are walked again from the root, following no link; only entries that
// this run created are in the list, and none has the name of another.
void TreeWriter::undo() {
  while (!surplus.empty()) {
    const std::pair<std::string, bool> item = surplus.back();
    surplus.pop_back();
    std::vector<std::string> components;
    std::string reason;
    platform::Directory dir;
    splitName(item.first, components, reason);

    if (!openByPath(item.first, components.size() - 1, dir) ||
        !(item.second ? dir.removeDirectory(components.back())
                      : dir.removeFile(components.back())))
      failure += "; cannot remove " + quote(item.first) + ": " +
                 systemError();
  }
}

// Opens the directory of the first 'count' components of 'path'.
bool TreeWriter::openByPath(const std::string &path, size_t count,
                            platform::Directory &result) const {
  std::vector<std::string> components;
  std::string reason;
  platform::Directory next;
  splitName(path, components, reason);

  if (count == 0)
    return root.duplicate(result);

  for (size_t i = 0; i < count; i++) {
    if (!(i == 0 ? root : result).openChild(components[i], next))
      return false;

    result.swap(next);
  }

  return true;
}

//
// With the mutex held
//

void TreeWriter::wakeOne() {
  unwoken = 0;

  if (idle != 0 && !tasks.empty())
    workReady.notifyOne();
}

void TreeWriter::push(uint64_t number, Node *node, Operation *operation) {
  const Task task = {number, node, operation};
  tasks.push_back(task);
  std::push_heap(tasks.begin(), tasks.end());

  if (++unwoken >= TasksPerWake)
    wakeOne();
}

void TreeWriter::schedule(Node &node) {
  if (!node.ready || node.busy || node.first == nullptr)
    return;

  node.busy = true;
  node.rests++;
  push(node.first->number, &node, nullptr);
}

// Keeps a directory open for its next operations, if there is room.
void TreeWriter::keep(Node &node, const Handle &handle) {
  if (node.handle || !handle)
    return;

  while (openNodes >= maxNodes && !resting.empty()) {
    const std::pair<Node *, uint64_t> oldest = resting.front();
    resting.pop_front();

    // It may have worked since, and then rested again or not.
    if (oldest.first->rests == oldest.second && oldest.first->handle) {
      oldest.first->handle.reset();
      openNodes--;
    }
  }

  if (openNodes < maxNodes) {
    node.handle = handle;
    openNodes++;
  }
}

// Tells that the directory has nothing to do now, so that its descriptor can
// be given to another one.
void TreeWriter::rest(Node &node) {
  if (node.busy || !node.handle)
    return;

  resting.push_back(std::make_pair(&node, ++node.rests));

  // Each time a directory rests leaves a record behind. Only the last one of
  // each open directory counts.
  if (resting.size() <= 2 * openNodes + 16)
    return;

  std::deque<std::pair<Node *, uint64_t> > current;

  for (const std::pair<Node *, uint64_t> &record : resting) {
    if (record.first->rests == record.second && record.first->handle)
      current.push_back(record);
  }

  resting.swap(current);
}

void TreeWriter::finished(Operation &operation) {
  if (!operation.error.empty())
    failedNumber = std::min(failedNumber.load(), operation.number);

  operation.done = true;

  if (&operation == awaited)
    resultReady.notifyOne();
}

//
// The workers
//

bool TreeWriter::isSkipped(uint64_t number) const {
  return number > failedNumber.load();
}

void TreeWriter::work() {
  std::vector<uint8_t> buffer;

  for (;;) {
    Task task;

    {
      platform::MutexLock lock(mutex);

      while (tasks.empty() && !stopping) {
        idle++;
        workReady.wait(mutex);
        idle--;
      }

      if (tasks.empty())
        return;

      std::pop_heap(tasks.begin(), tasks.end());
      task = tasks.back();
      tasks.pop_back();

      // Each worker that finds more to do wakes the next.
      wakeOne();
    }

    if (task.node != nullptr)
      runNode(*task.node, buffer);
    else
      runContent(*task.operation, buffer);
  }
}

// Does what is queued for the directory. No other worker has it meanwhile.
void TreeWriter::runNode(Node &node, std::vector<uint8_t> &buffer) {
  Operation *operation;
  Handle dir;

  {
    platform::MutexLock lock(mutex);
    operation = node.first;
    node.first = node.last = nullptr;
    dir = node.handle;
  }

  while (operation != nullptr) {
    // It is the caller's as soon as it is done.
    Operation *const next = operation->next;
    Handle child;

    if (operation->kind == Operation::DIRECTORY)
      child = std::make_shared<platform::Directory>();

    bool done = true;

    if (!isSkipped(operation->number)) {
      if (!dir)
        dir = open(node, operation->error);

      if (dir && operation->kind == Operation::DIRECTORY) {
        if (dir->makeChild(lastComponent(operation->path), *child))
          operation->made = true;
        else
          collision(operation->path, errno, operation->error);
      } else if (dir) {
        done = run(*operation, dir, buffer);
      }
    }

    // The worker that has the content now may have finished the operation, and
    // the caller may have freed it.
    if (!done) {
      operation = next;
      continue;
    }

    platform::MutexLock lock(mutex);

    if (operation->made && operation->kind == Operation::DIRECTORY)
      keep(*operation->child, child);

    if (operation->kind == Operation::DIRECTORY) {
      // Also after a failure, so that what is queued for it is skipped.
      operation->child->ready = true;
      schedule(*operation->child);
      rest(*operation->child);
    }

    finished(*operation);
    operation = next;
  }

  platform::MutexLock lock(mutex);
  node.busy = false;
  keep(node, dir);
  schedule(node);
  rest(node);
}

// Everything but a directory. False if the file waits for its content.
bool TreeWriter::run(Operation &operation, Handle &dir,
                     std::vector<uint8_t> &buffer) {
  const std::string name = lastComponent(operation.path);

  if (operation.kind == Operation::ATTRIBUTES) {
    unpack::setAttributes(*dir, operation.entry, operation.path,
                          operation.error);
    return true;
  }

  if (operation.kind == Operation::SYMLINK) {
    operation.made = writeSymlink(*dir, operation.entry, name, operation.path,
                                  /*replacing=*/false, operation.error);
    return true;
  }

  operation.file.reset(new OutputFile);

  if (!operation.file->create(*dir, name, operation.path, /*replace=*/false,
                              operation.error))
    return true;

  operation.made = true;

  if (operation.entry.size > MaxInlineSize) {
    platform::MutexLock lock(mutex);

    if (openFiles < maxFiles) {
      openFiles++;
      operation.parent = dir;
      push(operation.number, nullptr, &operation);
      return false;
    }
  }

  if (!fill(operation, buffer)) {
    operation.file->remove(*dir, &operation.leftover);
    operation.made = false;
  }

  return true;
}

void TreeWriter::runContent(Operation &operation,
                            std::vector<uint8_t> &buffer) {
  if (!fill(operation, buffer)) {
    operation.file->remove(*operation.parent, &operation.leftover);
    operation.made = false;
  }

  // Closed before the next file may be opened.
  if (operation.node != nullptr)
    operation.parent.reset();

  platform::MutexLock lock(mutex);
  openFiles--;
  finished(operation);

  if (waiting && awaited == nullptr)
    resultReady.notifyOne();
}

// Writes the content of a file that was created, and closes it. False if it
// failed, or without an error if it is skipped.
bool TreeWriter::fill(Operation &operation, std::vector<uint8_t> &buffer) {
  const Entry &entry = operation.entry;
  OutputFile &file = *operation.file;
  uint64_t offset = 0;

  do {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(PieceSize, entry.size - offset));
    std::string reason;

    if (isSkipped(operation.number))
      return false;

    if (buffer.size() < size)
      buffer.resize(size);

    if (size != 0 &&
        !operation.content->read(offset, buffer.data(), size, reason)) {
      operation.error = "cannot read " + quote(entry.path) + ": " + reason;
      operation.unread = true;
      return false;
    }

    if (size != 0 && !file.writer.write(buffer.data(), size)) {
      operation.error = "cannot write " + quote(entry.path) + ": " +
                        systemError();
      return false;
    }

    offset += size;
    platform::MutexLock lock(mutex);
    written += size;

    if (waiting && progress != nullptr && written - announced >= PieceSize) {
      announced = written;
      resultReady.notifyOne();
    }
  } while (offset < entry.size);

  return file.close(entry, operation.error);
}

TreeWriter::Handle TreeWriter::open(Node &node, std::string &error) {
  std::vector<Node *> missing;
  Handle dir;

  {
    platform::MutexLock lock(mutex);
    Node *at = &node;

    for (; at != nullptr && !at->handle; at = at->parent)
      missing.push_back(at);

    if (at != nullptr)
      dir = at->handle;
  }

  while (!missing.empty()) {
    Node &next = *missing.back();
    missing.pop_back();
    const Handle opened = std::make_shared<platform::Directory>();

    if (dir ? !dir->openChild(lastComponent(next.path), *opened)
            : !openByPath(next.path,
                          static_cast<size_t>(std::count(next.path.begin(),
                                                         next.path.end(),
                                                         '/')) + 1,
                          *opened)) {
      error = "cannot open " + quote(next.path) + ": " + systemError();
      return Handle();
    }

    dir = opened;
    platform::MutexLock lock(mutex);
    keep(next, dir);
    rest(next);
  }

  return dir;
}

} // namespace unpack

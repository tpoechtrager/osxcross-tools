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
#ifndef OSXCROSS_COMMON_FORMATS_EXTRACT_TREE_WRITER_H
#define OSXCROSS_COMMON_FORMATS_EXTRACT_TREE_WRITER_H

// Creates files, directories and symbolic links on several threads for
// Extractor, so that the result is the one of a single thread.
//
// One thread, the caller, decides what is created and gives the operations in
// the order of the archive. The names of one directory are created one after
// the other in that order, by whichever thread has the directory, because
// only the file system knows which names collide. Different directories are
// written at the same time. A directory that existed before the run belongs to
// the caller: it creates the names there itself, and only the content of the
// files goes to the workers.
//
// The results are taken in the order of the operations, by the caller only:
// the lines and counts for Progress, the renames that replace entries, and
// the first error. An operation before a failed one is always done. One after
// it is skipped, or undone if it was already done, so that a failure leaves
// what a single thread would have left. Only what this run created is removed.
//
// Each thread holds its own reference to the directory that it works in, so
// no name can go through a descriptor that another thread closed. The
// descriptors, the queued operations and their memory are limited.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/extract/output.h"

namespace unpack {

struct TreeNode;
struct TreeOperation;

class TreeWriter {
public:
  // A directory that this run created. The writer owns it.
  typedef TreeNode Node;
  // An open directory that existed before the run.
  typedef std::shared_ptr<platform::Directory> Handle;

  // The bytes that the queued operations may keep.
  static const size_t DefaultMaxQueuedBytes = 64u << 20;

  // Null if the descriptor limit or the umask does not allow several writers,
  // or if no thread can be started: the umask of the process has to be
  // changed for a moment to create names if it removes owner bits. 'root'
  // must stay open and 'progress' (may be null) valid as long as the writer
  // lives. Tests lower 'maxQueuedBytes'.
  static std::unique_ptr<TreeWriter>
  create(platform::Directory &root, unsigned threads, Progress *progress,
         size_t maxQueuedBytes = DefaultMaxQueuedBytes);

  // Waits for what is queued.
  ~TreeWriter();
  TreeWriter(const TreeWriter &) = delete;
  TreeWriter &operator=(const TreeWriter &) = delete;

  // The calls below are for the thread that created the writer. They return
  // when the operation is queued; hasFailed() tells that one of them failed.
  // 'path' is the path as joinName() gives it. 'line' is what
  // Progress::entry() gets when the operation is done; none if it is empty.

  // A line for something that needed no operation.
  void note(const std::string &line);

  // Tells that the caller created the directory 'path' in one that existed.
  void created(const std::string &path);

  // The node of a directory that the caller created.
  Node *addDirectory(const std::string &path);

  Node *makeDirectory(Node &parent, const std::string &path,
                      const std::string &line);
  void makeFile(Node &parent, const std::string &path, const Entry &entry,
                const std::shared_ptr<FileContent> &content,
                const std::string &line);
  void makeSymlink(Node &parent, const std::string &path, const Entry &entry,
                   const std::string &line);

  // Mode and time of a directory, when nothing is created in it any more.
  void setAttributes(Node &node, const Entry &entry);

  // For a file in a directory that existed: the caller takes a handle, waits
  // for a free descriptor, creates the file and gives it away.
  bool shareDirectory(const platform::Directory &dir, Handle &handle);
  void waitForFile();
  void fillFile(const Handle &parent, std::unique_ptr<OutputFile> file,
                const std::string &path, const Entry &entry,
                const std::shared_ptr<FileContent> &content,
                const std::string &line);

  bool hasFailed() const;

  // Waits until nothing is queued. After a failure it undoes what came after
  // it and returns false with the error, also when it is called again.
  bool settle(std::string &error);

  // The content that could not be read, if that was the error.
  const std::shared_ptr<FileContent> &getUnreadable() const {
    return unreadable;
  }

  // The bytes of file data that were written.
  uint64_t getWritten() const;

  // The records of directories that rest, for tests.
  size_t getRestingCount() const;

private:
  typedef TreeOperation Operation;

  // Either a directory with operations or a file that waits for its content.
  struct Task {
    uint64_t number;
    Node *node;
    Operation *operation;

    bool operator<(const Task &other) const { return number > other.number; }
  };

  TreeWriter(platform::Directory &root, Progress *progress,
             unsigned descriptors, size_t maxQueuedBytes);

  void add(std::unique_ptr<Operation> operation);
  // Takes results until at most 'keep' operations are queued.
  void drain(size_t keep);
  void complete(Operation &operation);
  void fail(uint64_t number);
  void undo();
  bool openByPath(const std::string &path, size_t count,
                  platform::Directory &result) const;

  // With the mutex held:
  void schedule(Node &node);
  void push(uint64_t number, Node *node, Operation *operation);
  void wakeOne();
  void keep(Node &node, const Handle &handle);
  void rest(Node &node);
  void finished(Operation &operation);

  // On the workers:
  void work();
  void runNode(Node &node, std::vector<uint8_t> &buffer);
  bool run(Operation &operation, Handle &dir, std::vector<uint8_t> &buffer);
  void runContent(Operation &operation, std::vector<uint8_t> &buffer);
  bool fill(Operation &operation, std::vector<uint8_t> &buffer);
  Handle open(Node &node, std::string &error);
  bool isSkipped(uint64_t number) const;

  platform::Directory &root;
  Progress *progress;
  // Each is the most descriptors of one kind.
  const size_t maxNodes;   // directories that are kept open between jobs
  const size_t maxFiles;   // files that wait for their content
  const size_t maxHandles; // existing directories that were shared
  const size_t maxQueuedBytes;

  // Of the calling thread:
  std::deque<std::unique_ptr<Operation> > queued; // oldest first
  uint64_t nextNumber;
  size_t queuedBytes;
  size_t handles;
  uint64_t files;
  bool failed;
  std::string failure;
  std::shared_ptr<FileContent> unreadable;
  // What was created after the failed operation, by path.
  std::vector<std::pair<std::string, bool> > surplus;
  std::vector<std::unique_ptr<Node> > nodes;

  mutable platform::Mutex mutex;
  platform::Condition workReady;
  platform::Condition resultReady;
  std::vector<Task> tasks; // a heap, the smallest number first
  size_t idle;             // workers that wait
  size_t unwoken;          // tasks since a worker was last woken
  size_t openFiles;
  std::deque<std::pair<Node *, uint64_t> > resting;
  size_t openNodes;
  // The first operation that failed; written with the mutex.
  std::atomic<uint64_t> failedNumber;
  uint64_t written;
  uint64_t announced; // of 'written', when the caller was last woken
  const Operation *awaited;
  bool waiting;
  bool stopping;
  // Last, so that the workers are joined before the rest is destroyed.
  std::vector<std::unique_ptr<platform::Thread> > threads;
};

} // namespace unpack

#endif // OSXCROSS_COMMON_FORMATS_EXTRACT_TREE_WRITER_H

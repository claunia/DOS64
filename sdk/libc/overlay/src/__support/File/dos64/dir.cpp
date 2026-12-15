// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dir.cpp
 * @brief Directory streams on DOS64: opendir, readdir and closedir over the
 * find syscalls.
 *
 * A directory stream is a DOS64 search for every name in the directory, its
 * handle standing for the stream. The first match, which DOS64_SYS_FIND_FIRST
 * gives with the handle, waits in a small table until the first read.
 */

#include "src/__support/File/dir.h"

#include "hdr/types/struct_dirent.h"
#include "src/__support/CPP/span.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/config.h"
#include "src/string/memory_utils/inline_memcpy.h"

namespace LIBC_NAMESPACE_DECL {

namespace {

constexpr int MAX_STREAMS = 32;
constexpr unsigned ATTRIBUTES = DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN |
                                DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY |
                                DOS64_ATTR_ARCHIVE;

struct Pending {
  int handle = -1;
  bool waiting = false;
  bool done = false;
  dos64_find_data data;
};

Pending pending[MAX_STREAMS];

Pending *find(int handle) {
  for (auto &p : pending)
    if (p.handle == handle)
      return &p;
  return nullptr;
}

size_t length(const char *s) {
  size_t n = 0;
  while (s[n])
    ++n;
  return n;
}

size_t record_size(size_t name_length) {
  size_t size = offsetof(struct dirent, d_name) + name_length + 1;
  return (size + alignof(struct dirent) - 1) & ~(alignof(struct dirent) - 1);
}

} // namespace

ErrorOr<int> platform_opendir(const char *name) {
  Pending *slot = find(-1);
  if (!slot)
    return Error(EMFILE);

  // The pattern: the directory, a separator if it lacks one, then *.
  char pattern[1024];
  size_t n = length(name);
  if (n + 3 > sizeof(pattern))
    return Error(ENAMETOOLONG);
  inline_memcpy(pattern, name, n);
  if (n && pattern[n - 1] != '\\' && pattern[n - 1] != '/' &&
      pattern[n - 1] != ':')
    pattern[n++] = '\\';
  pattern[n++] = '*';
  pattern[n] = '\0';

  long long handle = dos64::syscall(
      DOS64_SYS_FIND_FIRST, reinterpret_cast<unsigned long long>(pattern),
      ATTRIBUTES, reinterpret_cast<unsigned long long>(&slot->data));
  if (handle == -DOS64_E_NO_MORE_FILES || handle == -DOS64_E_FILE_NOT_FOUND) {
    // An empty directory, which has no search to hold: a handle of its own.
    static int empty = -2;
    slot->handle = empty--;
    slot->done = true;
    slot->waiting = false;
    return slot->handle;
  }
  if (handle < 0)
    return Error(dos64::to_errno(handle));

  slot->handle = static_cast<int>(handle);
  slot->waiting = true;
  slot->done = false;
  return slot->handle;
}

int platform_closedir(int fd) {
  Pending *slot = find(fd);
  if (!slot)
    return EBADF;
  if (fd >= 0)
    dos64::syscall(DOS64_SYS_FIND_CLOSE, static_cast<unsigned long long>(fd));
  slot->handle = -1;
  return 0;
}

ErrorOr<size_t> platform_fetch_dirents(int fd, cpp::span<uint8_t> buffer) {
  Pending *slot = find(fd);
  if (!slot)
    return Error(EBADF);

  size_t used = 0;
  while (!slot->done) {
    if (!slot->waiting) {
      long long result = dos64::syscall(
          DOS64_SYS_FIND_NEXT, static_cast<unsigned long long>(fd),
          reinterpret_cast<unsigned long long>(&slot->data));
      if (result < 0) {
        slot->done = true;
        break;
      }
      slot->waiting = true;
    }

    size_t name_length = length(slot->data.name);
    size_t size = record_size(name_length);
    if (used + size > buffer.size())
      break;

    auto *entry = reinterpret_cast<struct dirent *>(buffer.data() + used);
    entry->d_ino = 0;
    entry->d_type = (slot->data.info.attributes & DOS64_ATTR_DIRECTORY) ? 4 : 8;
    inline_memcpy(entry->d_name, slot->data.name, name_length + 1);
    used += size;
    slot->waiting = false;
  }
  return used;
}

int platform_check_dir(int) { return 0; }

size_t platform_dir_reclen(struct dirent *d) {
  return record_size(length(d->d_name));
}

} // namespace LIBC_NAMESPACE_DECL
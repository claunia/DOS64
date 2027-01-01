// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file file.cpp
 * @brief FILE streams on DOS64 handles: opening, reading, writing, seeking and
 * closing.
 */

#include "file.h"

#include "hdr/stdio_macros.h"
#include "hdr/types/off_t.h"
#include "src/__support/CPP/new.h"
#include "src/__support/File/file.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/alloc-checker.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

using dos64::syscall;
using dos64::to_errno;

bool Dos64File::is_device() {
  if (device < 0) {
    long long info = syscall(DOS64_SYS_IOCTL, static_cast<unsigned>(handle),
                             DOS64_IOCTL_GET_INFO);
    device = info >= 0 && (info & DOS64_DEVICE_CHAR) ? 1 : 0;
  }
  return device > 0;
}

static long long write_all(int handle, const char *data, size_t size) {
  long long result = syscall(DOS64_SYS_WRITE, static_cast<unsigned>(handle),
                             reinterpret_cast<unsigned long long>(data), size);
  return result;
}

FileIOResult dos64_file_write(File *f, const void *data, size_t size) {
  auto *file = reinterpret_cast<Dos64File *>(f);
  const char *text = static_cast<const char *>(data);

  if (!file->is_text() && !file->is_device()) {
    long long result = write_all(file->get_handle(), text, size);
    if (result < 0)
      return {0, to_errno(result)};
    return static_cast<size_t>(result);
  }

  // Text mode, or a device: each LF goes out as CR LF.
  size_t done = 0;
  while (done < size) {
    size_t end = done;
    while (end < size && text[end] != '\n')
      ++end;
    if (end > done) {
      long long result = write_all(file->get_handle(), text + done, end - done);
      if (result < 0)
        return {done, to_errno(result)};
    }
    if (end < size) {
      long long result = write_all(file->get_handle(), "\r\n", 2);
      if (result < 0)
        return {end, to_errno(result)};
      ++end;
    }
    done = end;
  }
  return size;
}

FileIOResult dos64_file_read(File *f, void *buffer, size_t size) {
  auto *file = reinterpret_cast<Dos64File *>(f);
  char *text = static_cast<char *>(buffer);
  unsigned handle = static_cast<unsigned>(file->get_handle());

  for (;;) {
    long long result =
        syscall(DOS64_SYS_READ, handle,
                reinterpret_cast<unsigned long long>(buffer), size);
    if (result < 0)
      return {0, to_errno(result)};
    if (result == 0)
      return 0;

    // A device: every CR goes, as lines end in CR LF there.
    if (file->is_device()) {
      size_t kept = 0;
      for (long long i = 0; i < result; ++i)
        if (text[i] != '\r')
          text[kept++] = text[i];
      if (kept > 0)
        return kept;
      continue;
    }

    if (!file->is_text())
      return static_cast<size_t>(result);

    // Text mode: CR LF comes in as LF. A CR that ends what was read is looked
    // past, one byte on, and the file put back when no LF follows it.
    size_t kept = 0;
    for (long long i = 0; i < result; ++i) {
      if (text[i] == '\r' && i + 1 < result && text[i + 1] == '\n')
        continue;
      if (text[i] == '\r' && i + 1 == result) {
        char next;
        long long got = syscall(DOS64_SYS_READ, handle,
                                reinterpret_cast<unsigned long long>(&next), 1);
        if (got == 1 && next == '\n') {
          text[kept++] = '\n';
          continue;
        }
        if (got == 1)
          syscall(DOS64_SYS_SEEK, handle, static_cast<unsigned long long>(-1),
                  static_cast<unsigned>(DOS64_SEEK_CURRENT));
      }
      text[kept++] = text[i];
    }
    return kept;
  }
}

ErrorOr<off_t> dos64_file_seek(File *f, off_t offset, int whence) {
  auto *file = reinterpret_cast<Dos64File *>(f);
  int origin = whence == SEEK_SET   ? DOS64_SEEK_SET
               : whence == SEEK_CUR ? DOS64_SEEK_CURRENT
                                    : DOS64_SEEK_END;
  long long result = syscall(
      DOS64_SYS_SEEK, static_cast<unsigned>(file->get_handle()),
      static_cast<unsigned long long>(offset), static_cast<unsigned>(origin));
  if (result < 0)
    return Error(to_errno(result));
  return static_cast<off_t>(result);
}

ErrorOr<off_t> dos64_file_unread(File *f, size_t count) {
  auto *file = reinterpret_cast<Dos64File *>(f);
  if (!file->is_text() || file->is_device())
    return static_cast<off_t>(count);

  // Text mode: the bytes were read with the CR of each CR LF dropped. Walk
  // back over the file from where the reads left it, a block at a time, and
  // take a CR LF for one byte, as dos64_file_read did.
  unsigned handle = static_cast<unsigned>(file->get_handle());
  long long end = syscall(DOS64_SYS_SEEK, handle, 0ULL,
                          static_cast<unsigned>(DOS64_SEEK_CURRENT));
  if (end < 0)
    return Error(to_errno(end));

  char block[512];
  long long at = end;
  size_t left = count;
  bool after_lf = false; // The byte last walked over was an LF.
  int error = 0;
  while ((left > 0 || after_lf) && at > 0) {
    long long start =
        at > static_cast<long long>(sizeof(block)) ? at - sizeof(block) : 0;
    long long got =
        syscall(DOS64_SYS_SEEK, handle, static_cast<unsigned long long>(start),
                static_cast<unsigned>(DOS64_SEEK_SET));
    if (got >= 0)
      got = syscall(DOS64_SYS_READ, handle,
                    reinterpret_cast<unsigned long long>(block),
                    static_cast<unsigned long long>(at - start));
    if (got != at - start) {
      error = got < 0 ? to_errno(got) : EIO;
      break;
    }
    for (; at > start && (left > 0 || after_lf); --at) {
      char c = block[at - 1 - start];
      if (after_lf) {
        after_lf = false;
        if (c == '\r')
          continue;
      }
      if (left == 0)
        break;
      --left;
      after_lf = c == '\n';
    }
    if (left == 0 && !after_lf)
      break;
  }

  syscall(DOS64_SYS_SEEK, handle, static_cast<unsigned long long>(end),
          static_cast<unsigned>(DOS64_SEEK_SET));
  if (error != 0)
    return Error(error);
  // Bytes before the start of the file count one each, so that a seek there
  // fails as it would.
  return static_cast<off_t>(end - at) + static_cast<off_t>(left);
}

int dos64_file_close(File *f) {
  File::remove_file(f);
  auto *file = reinterpret_cast<Dos64File *>(f);
  long long result =
      syscall(DOS64_SYS_CLOSE, static_cast<unsigned>(file->get_handle()));
  if (result < 0)
    return to_errno(result);
  delete file;
  return 0;
}

/** Whether @p mode asks for a binary stream: "b"; anything else is text. */
static bool binary_mode(const char *mode) {
  for (; *mode; ++mode)
    if (*mode == 'b')
      return true;
  return false;
}

/** The mode without "t", which DOS's C compilers take for text mode. */
static void strip_text(const char *mode, char *out, size_t size) {
  size_t n = 0;
  for (; *mode && n + 1 < size; ++mode)
    if (*mode != 't')
      out[n++] = *mode;
  out[n] = '\0';
}

static ErrorOr<Dos64File *> make_file(int handle, File::ModeFlags modeflags,
                                      bool text) {
  uint8_t *buffer;
  {
    AllocChecker ac;
    buffer = new (ac) uint8_t[File::DEFAULT_BUFFER_SIZE];
    if (!ac)
      return Error(ENOMEM);
  }
  AllocChecker ac;
  auto *file = new (ac) Dos64File(handle, buffer, File::DEFAULT_BUFFER_SIZE,
                                  _IOFBF, true, modeflags, text);
  if (!ac)
    return Error(ENOMEM);
  File::add_file(file);
  return file;
}

ErrorOr<File *> openfile(const char *path, const char *text_mode) {
  using ModeFlags = File::ModeFlags;
  char mode[8];
  strip_text(text_mode, mode, sizeof(mode));
  ModeFlags modeflags = File::mode_flags(mode);
  if (modeflags == 0)
    return Error(EINVAL);

  bool plus = modeflags & ModeFlags(File::OpenMode::PLUS);
  unsigned flags;
  if (modeflags & ModeFlags(File::OpenMode::APPEND))
    flags = DOS64_OPEN_CREATE | DOS64_OPEN_APPEND |
            (plus ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_WRITE);
  else if (modeflags & ModeFlags(File::OpenMode::WRITE))
    flags = DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE |
            (plus ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_WRITE);
  else
    flags = plus ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_READ;

  if (modeflags & ModeFlags(File::CreateType::EXCLUSIVE))
    flags |= DOS64_OPEN_EXCLUSIVE;

  long long handle = syscall(
      DOS64_SYS_OPEN, reinterpret_cast<unsigned long long>(path), flags, 0);
  if (handle < 0)
    return Error(to_errno(handle));

  auto file =
      make_file(static_cast<int>(handle), modeflags, !binary_mode(mode));
  if (!file) {
    syscall(DOS64_SYS_CLOSE, static_cast<unsigned long long>(handle));
    return Error(file.error());
  }
  return file.value();
}

ErrorOr<Dos64File *> create_file_from_handle(int handle,
                                             const char *text_mode) {
  char mode[8];
  strip_text(text_mode, mode, sizeof(mode));
  File::ModeFlags modeflags = File::mode_flags(mode);
  if (modeflags == 0)
    return Error(EINVAL);
  return make_file(handle, modeflags, !binary_mode(mode));
}

int get_fileno(File *f) {
  return reinterpret_cast<Dos64File *>(f)->get_handle();
}

} // namespace LIBC_NAMESPACE_DECL

// exit()'s part that writes what the streams hold (exit.cpp has a weak one that
// does nothing). Here, so that every program with a stream links it.
extern "C" int fflush(::FILE *);
extern "C" void __dos64_flush_streams() { fflush(nullptr); }
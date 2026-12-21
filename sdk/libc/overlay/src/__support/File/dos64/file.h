// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file file.h
 * @brief FILE streams on DOS64 handles.
 */

#ifndef LLVM_LIBC_SRC___SUPPORT_FILE_DOS64_FILE_H
#define LLVM_LIBC_SRC___SUPPORT_FILE_DOS64_FILE_H

#include "hdr/types/off_t.h"
#include "src/__support/File/file.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

FileIOResult dos64_file_write(File *, const void *, size_t);
FileIOResult dos64_file_read(File *, void *, size_t);
ErrorOr<off_t> dos64_file_seek(File *, off_t, int);
ErrorOr<off_t> dos64_file_unread(File *, size_t);
int dos64_file_close(File *);

// A stream on a DOS64 handle. On character devices, such as the console, and
// in text mode, line ends are CR LF outside and LF in the program. A text
// stream's positions are the file's: File asks dos64_file_unread how many
// bytes of the file the bytes still in its buffer took there.
class Dos64File : public File {
  int handle;
  signed char device; // -1 until asked, then 1 for a character device.
  bool text;          // Text mode: LF is CR LF outside, as DOS's C compilers
                      // have it; files opened with "b" are binary.

public:
  constexpr Dos64File(int file_handle, uint8_t *buffer, size_t buffer_size,
                      int buffer_mode, bool owned, File::ModeFlags modeflags,
                      bool text_mode = true)
      : File(&dos64_file_write, &dos64_file_read, &dos64_file_seek,
             &dos64_file_close, buffer, buffer_size, buffer_mode, owned,
             modeflags),
        handle(file_handle), device(-1), text(text_mode) {
    set_platform_unread(&dos64_file_unread);
  }

  int get_handle() const { return handle; }
  bool is_device();
  bool is_text() const { return text; }
  void set_text(bool text_mode) { text = text_mode; }
};

ErrorOr<Dos64File *> create_file_from_handle(int handle, const char *mode);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_FILE_DOS64_FILE_H
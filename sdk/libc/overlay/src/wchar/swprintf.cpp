// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file swprintf.cpp
 * @brief swprintf() on DOS64, over the narrow printf.
 *
 * LLVM libc's swprintf() always failed, and libc++'s std::to_wstring() of a
 * floating-point value, which takes a failure for a buffer too small, doubled
 * its buffer until memory ran out. A wide format means what the narrow one
 * does with the same conversions (%s a narrow string, %ls a wide one), so the
 * format is converted to UTF-8, written with vsnprintf(), and the result
 * converted back to wide characters.
 */

#include "src/wchar/swprintf.h"

#include "hdr/errno_macros.h"
#include "hdr/types/mbstate_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/wchar_t.h"
#include "src/__support/CPP/new.h"
#include "src/__support/alloc-checker.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/stdio/vsnprintf.h"
#include "src/wchar/mbsrtowcs.h"
#include "src/wchar/wcsrtombs.h"

#include <stdarg.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, swprintf,
                   (wchar_t *__restrict buffer, size_t bufsz,
                    const wchar_t *__restrict format, ...)) {
  // The format in UTF-8.
  mbstate_t state = {};
  const wchar_t *wide_format = format;
  size_t format_length = wcsrtombs(nullptr, &wide_format, 0, &state);
  if (format_length == static_cast<size_t>(-1))
    return -1;

  AllocChecker ac;
  char *narrow_format = new (ac) char[format_length + 1];
  if (!ac) {
    libc_errno = ENOMEM;
    return -1;
  }
  state = {};
  wide_format = format;
  wcsrtombs(narrow_format, &wide_format, format_length + 1, &state);

  // What the format writes, in UTF-8.
  va_list args;
  va_start(args, format);
  va_list again;
  va_copy(again, args);
  int length = vsnprintf(nullptr, 0, narrow_format, args);
  va_end(args);

  char *text = nullptr;
  if (length >= 0) {
    text = new (ac) char[static_cast<size_t>(length) + 1];
    if (!ac) {
      libc_errno = ENOMEM;
      length = -1;
    } else {
      vsnprintf(text, static_cast<size_t>(length) + 1, narrow_format, again);
    }
  }
  va_end(again);
  delete[] narrow_format;
  if (length < 0)
    return -1;

  // Back to wide characters; ISO C asks for a negative result, with what fits
  // written and terminated, when they do not all fit.
  state = {};
  const char *from = text;
  size_t wide_length = mbsrtowcs(nullptr, &from, 0, &state);
  if (wide_length == static_cast<size_t>(-1)) {
    delete[] text;
    return -1;
  }

  int result = static_cast<int>(wide_length);
  if (bufsz > 0) {
    size_t room = wide_length < bufsz ? wide_length : bufsz - 1;
    state = {};
    from = text;
    mbsrtowcs(buffer, &from, room, &state);
    buffer[room] = L'\0';
  }
  if (wide_length >= bufsz)
    result = -1;
  delete[] text;
  return result;
}

} // namespace LIBC_NAMESPACE_DECL
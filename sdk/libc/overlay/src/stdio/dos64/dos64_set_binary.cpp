// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_set_binary.cpp
 * @brief Puts a stream in binary or text mode, as MSVC's _setmode() does
 * (D256): a program that writes compressed data to stdout makes it binary, so
 * that its LFs do not become CR LF.
 */

#include "src/stdio/dos64_set_binary.h"

#include "src/__support/File/dos64/file.h"
#include "src/__support/common.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, dos64_set_binary, (::FILE * stream, int binary)) {
  auto *file = reinterpret_cast<Dos64File *>(stream);
  int was = file->is_text() ? 0 : 1;

  // What waits to be written goes in the mode it was written in.
  file->flush();
  file->set_text(!binary);

  return was;
}

} // namespace LIBC_NAMESPACE_DECL
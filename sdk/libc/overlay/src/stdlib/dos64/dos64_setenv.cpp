// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_setenv.cpp
 * @brief Setting and removing environment variables (D114, D122).
 *
 * The variable changes in what getenv() reads and in the environment block of
 * the program's PIB, which EXEC copies for a child when it is given none.
 * Names compare without regard to case, as DOS's do. The new block is the C
 * library's own memory: the first one, the PIB's, holds the strings getenv()
 * gave until now, and is not written over.
 */

#include "src/stdlib/dos64_setenv.h"

#include "config/app.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/stdlib/environ_internal.h"
#include "src/stdlib/free.h"
#include "src/stdlib/malloc.h"

#include <dos64/syscalls.h>

namespace LIBC_NAMESPACE_DECL {

namespace {

char to_upper(char c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }

/// Whether the entry NAME=value is @p name, without regard to case.
bool is_named(const char *entry, cpp::string_view name) {
  for (size_t i = 0; i < name.size(); i++)
    if (entry[i] == '\0' || to_upper(entry[i]) != to_upper(name[i]))
      return false;
  return entry[name.size()] == '=';
}

/// The block the PIB had before the C library first made one, never freed.
char *library_block = nullptr;

/// Writes the environment anew as the PIB's block; false without memory.
bool write_block(internal::EnvironmentManager &env) {
  size_t bytes = 1;
  for (char *entry : env) {
    size_t length = 0;
    while (entry[length])
      length++;
    bytes += length + 1;
  }

  // Room for SET commands of a shell the program runs, as EXEC gives.
  size_t size = bytes + 4096;
  char *block = static_cast<char *>(malloc(size));
  if (!block)
    return false;

  size_t at = 0;
  for (char *entry : env)
    for (size_t i = 0;; i++) {
      block[at++] = entry[i];
      if (!entry[i])
        break;
    }
  block[at] = '\0';

  auto *pib = static_cast<dos64_pib *>(app.pib);
  pib->environment = block;
  pib->environment_size = size;

  free(library_block);
  library_block = block;
  return true;
}

} // namespace

LLVM_LIBC_FUNCTION(int, dos64_setenv, (const char *name, const char *value)) {
  if (!name || !name[0]) {
    libc_errno = EINVAL;
    return -1;
  }
  for (const char *c = name; *c; c++)
    if (*c == '=') {
      libc_errno = EINVAL;
      return -1;
    }

  cpp::string_view wanted(name);
  auto &env = internal::EnvironmentManager::get_instance();

  // Every spelling of the name goes, as DOS's names have no case.
  for (bool removed = true; removed;) {
    removed = false;
    for (char *entry : env)
      if (is_named(entry, wanted)) {
        // unset() frees the entry: the name it is given is a copy.
        char *spelled = static_cast<char *>(malloc(wanted.size() + 1));
        if (!spelled) {
          libc_errno = ENOMEM;
          return -1;
        }
        for (size_t i = 0; i < wanted.size(); i++)
          spelled[i] = entry[i];
        spelled[wanted.size()] = '\0';
        int result = env.unset(cpp::string_view(spelled, wanted.size()));
        free(spelled);
        if (result != 0) {
          libc_errno = ENOMEM;
          return -1;
        }
        removed = true;
        break;
      }
  }

  if (value && env.set(wanted, cpp::string_view(value), true) != 0) {
    libc_errno = ENOMEM;
    return -1;
  }

  if (app.pib && !write_block(env)) {
    libc_errno = ENOMEM;
    return -1;
  }
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL
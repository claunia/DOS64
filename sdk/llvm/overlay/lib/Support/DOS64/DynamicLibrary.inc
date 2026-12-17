// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file DynamicLibrary.inc
 * @brief LLVM's dynamic libraries on DOS64 (D109).
 *
 * DOS64 loads the DLLs a program imports from, but programs cannot load one
 * themselves yet: opening a library fails, and only the symbols LLVM knows
 * are found.
 */

DynamicLibrary::HandleSet::~HandleSet() {}

void *DynamicLibrary::HandleSet::DLOpen(const char *File, std::string *Err) {
  if (Err)
    *Err = "DOS64 cannot load libraries at run time yet";
  return &Invalid;
}

void DynamicLibrary::HandleSet::DLClose(void *Handle) {}

void *DynamicLibrary::HandleSet::DLSym(void *Handle, const char *Symbol) {
  return nullptr;
}

// Must declare the symbols in the global namespace.
static void *DoSearch(const char *SymbolName) {
#define EXPLICIT_SYMBOL(SYM)                                                   \
  if (!strcmp(SymbolName, #SYM))                                               \
  return &SYM
#ifndef stdin
  EXPLICIT_SYMBOL(stdin);
#endif
#ifndef stdout
  EXPLICIT_SYMBOL(stdout);
#endif
#ifndef stderr
  EXPLICIT_SYMBOL(stderr);
#endif
#undef EXPLICIT_SYMBOL
  return nullptr;
}
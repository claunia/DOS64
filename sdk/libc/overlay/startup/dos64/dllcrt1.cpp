// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dllcrt1.cpp
 * @brief dllcrt1 of DOS64 DLLs: the entry point the kernel calls when a program
 * that uses the DLL starts and ends.
 *
 * It runs the DLL's constructors when the program starts, and its destructors
 * when it ends, around DllMain when the DLL has one. The reasons are 1 for the
 * start and 0 for the end.
 */

#include "image.h"

extern "C" {

[[gnu::weak]] int DllMain(void *module, unsigned reason, void *reserved);
void __cxa_finalize(void *);

// The DLL's image, which the compiler names to __cxa_thread_atexit() for
// thread_local objects with destructors.
void *__dso_handle = &__dso_handle;

int dos64_dll_start(void *module, unsigned reason, void *reserved) {
  if (reason == 1)
    dos64_startup::run_constructors(false);

  int result = DllMain ? DllMain(module, reason, reserved) : 1;

  if (reason == 0) {
    __cxa_finalize(nullptr);
    dos64_startup::run_destructors();
  }

  return result;
}

void __main(void) { dos64_startup::run_constructors(false); }

} // extern "C"
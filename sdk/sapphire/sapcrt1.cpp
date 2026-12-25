// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sapcrt1.cpp
 * @brief crt0 of Sapphire .APP programs and .ACC accessories: from the host's thread start to app_main and back
 *        (D343, D403).
 *
 * A .APP is its own format, neither an executable nor a DLL. SAPPHIRE.EXE maps it into its address space with
 * DOS64_SYS_LOAD_MODULE and starts a C11 thread at dos64_sap_start, passing the pipe pair. The constructors run,
 * app_main runs the program's event loop, and when it returns the destructors run before the thread ends.
 *
 * This file is compiled into each .APP/.ACC directly (not installed as a separate object in the sysroot) because
 * it is small and the Sapphire SDK is still evolving. It is C++ because the constructor and destructor lists are
 * a C++ runtime concern.
 */

#include <dos64/syscalls.h>

extern "C" {

typedef void (*dos64_constructor)(void);

// The constructor and destructor lists, which the linker makes from the .CRT$ sections as with MinGW's runtime:
// a -1, the functions, then a 0.
extern dos64_constructor __CTOR_LIST__[];
extern dos64_constructor __DTOR_LIST__[];

// Defined by the .APP's app_entry.c or main.c.
int app_main(void *request, void *response);

void __cxa_finalize(void *);

// The image, which the compiler names to __cxa_thread_atexit() for thread_local objects with destructors.
void *__dso_handle = &__dso_handle;

namespace {
bool constructed;
}

// Runs the constructors once, last first as GCC's .ctors order asks.
void run_constructors() {
  if (constructed)
    return;
  constructed = true;

  dos64_constructor *last = __CTOR_LIST__ + 1;
  while (*last)
    ++last;
  while (last-- > __CTOR_LIST__ + 1)
    (*last)();
}

// Runs the destructors, last first.
void run_destructors() {
  for (dos64_constructor *d = __DTOR_LIST__ + 1; *d; ++d)
    (*d)();
}

// Called by the compiler at the start of main in MinGW mode.
void __main(void) { run_constructors(); }

// The entry point SAPPHIRE.EXE's thread starts at. The host passes the request pipe as the first argument and the
// response pipe as the second; app_main stores them in the globals the Sapphire bindings look for.
int dos64_sap_start(void *request, void *response) {
  run_constructors();
  int result = app_main(request, response);
  __cxa_finalize(nullptr);
  run_destructors();
  return result;
}

} // extern "C"

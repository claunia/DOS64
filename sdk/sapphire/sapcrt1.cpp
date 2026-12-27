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
 * @brief crt0 of Sapphire .APP programs and .ACC accessories: from the host's call to app_main and back
 *        (D343, D403).
 *
 * A .APP is its own format, neither an executable nor a DLL. SAPPHIRE.EXE maps it into its address space with
 * DOS64_SYS_LOAD_MODULE and calls dos64_sap_start on the same thread, passing the sap_host_api function table.
 * The constructors run, app_main runs the program's event loop, and when it returns the destructors run.
 *
 * Before the constructors, dos64_app_init() gives the C library what crt1 gives an executable's: the PIB, the
 * start-up tick, and the environment getenv() reads (D429). A .APP has no crt1, so without this the library's
 * weak app resolved to zero and the first getenv() page-faulted. The function is the C library's own, declared
 * here as the SDK cannot include the library's internal headers.
 *
 * This file is compiled into each .APP/.ACC directly (not installed as a separate object in the sysroot) because
 * it is small and the Sapphire SDK is still evolving. It is C++ because the constructor and destructor lists are
 * a C++ runtime concern.
 */

#include <dos64/syscalls.h>

#include <sapphire/sapphire.h>

extern "C" {

typedef void (*dos64_constructor)(void);

// The constructor and destructor lists, which the linker makes from the .CRT$ sections as with MinGW's runtime:
// a -1, the functions, then a 0.
extern dos64_constructor __CTOR_LIST__[];
extern dos64_constructor __DTOR_LIST__[];

// Defined by the .APP's app_entry.c or main.c.
int app_main(const sap_host_api *api);

void __cxa_finalize(void *);

// The C library's own initialization of what it knows about the program
// (D429), which crt1.cpp declares in src/stdlib/dos64_app_init.h.
extern bool dos64_app_init(void);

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

// The entry point SAPPHIRE.EXE calls. The host passes the sap_host_api function table; app_main takes it from
// there.
int dos64_sap_start(const sap_host_api *api) {
  // Before the constructors: one of them may call getenv() already.
  dos64_app_init();
  run_constructors();
  int result = app_main(api);
  __cxa_finalize(nullptr);
  run_destructors();
  return result;
}

} // extern "C"

// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file image.h
 * @brief What every DOS64 image built with the SDK carries: the program header,
 * the TLS directory, and the constructor lists.
 *
 * Shared by crt1 (programs) and dllcrt1 (DLLs). The linker sorts the .tls$
 * sections, where the compiler puts thread- local variables, between _tls_start
 * in .tls and _tls_end, and the .CRT$XL sections, which hold TLS callbacks,
 * between
 * __xl_a and __xl_z, as with MinGW's runtime. In MinGW mode it also makes
 * __CTOR_LIST__ and __DTOR_LIST__: a -1, the functions, then a 0.
 */

#ifndef LLVM_LIBC_STARTUP_DOS64_IMAGE_H
#define LLVM_LIBC_STARTUP_DOS64_IMAGE_H

#include <dos64/syscalls.h>

extern "C" {

typedef void (*dos64_tls_callback)(void *module, unsigned reason,
                                   void *reserved);
typedef void (*dos64_constructor)(void);

// None of these is inline: an inline variable's section is a COMDAT, which the
// linker's --gc-sections drops when nothing refers to it, as nothing refers to
// the program header or to the end of the TLS callbacks.
[[gnu::section(".dos64"),
  gnu::used]] static const dos64_program_header __dos64_program_header = {
    {'D', 'O', 'S', '6', '4', 'E', 'X', 'E'},
    DOS64_ABI_MAJOR,
    DOS64_ABI_MINOR,
    0,
    {0, 0}};

[[gnu::section(".tls"), gnu::used]] static char _tls_start = 0;
[[gnu::section(".tls$ZZZ"), gnu::used]] static char _tls_end = 0;
[[gnu::section(".CRT$XLA"), gnu::used]] static const dos64_tls_callback __xl_a =
    nullptr;
[[gnu::section(".CRT$XLZ"), gnu::used]] static const dos64_tls_callback __xl_z =
    nullptr;

unsigned _tls_index = 0;

struct dos64_tls_directory {
  unsigned long long start, end, index, callbacks;
  unsigned zero_fill, characteristics;
};

// The linker makes this the image's TLS directory because of its name.
[[gnu::section(".rdata$T"),
  gnu::used]] extern const dos64_tls_directory _tls_used = {
    reinterpret_cast<unsigned long long>(&_tls_start),
    reinterpret_cast<unsigned long long>(&_tls_end),
    reinterpret_cast<unsigned long long>(&_tls_index),
    reinterpret_cast<unsigned long long>(&__xl_a + 1),
    0,
    0};

extern dos64_constructor __CTOR_LIST__[];
extern dos64_constructor __DTOR_LIST__[];

int atexit(void (*function)(void));
}

namespace dos64_startup {

inline bool constructed;

// Runs the destructors, last first.
inline void run_destructors() {
  for (dos64_constructor *d = __DTOR_LIST__ + 1; *d; ++d)
    (*d)();
}

// Runs the constructors once, last first as GCC's .ctors order asks. A
// program leaves its destructors to atexit; a DLL runs them when it detaches.
inline void run_constructors(bool program) {
  if (constructed)
    return;
  constructed = true;

  dos64_constructor *last = __CTOR_LIST__ + 1;
  while (*last)
    ++last;
  while (last-- > __CTOR_LIST__ + 1)
    (*last)();

  if (program)
    atexit(run_destructors);
}

} // namespace dos64_startup

#endif // LLVM_LIBC_STARTUP_DOS64_IMAGE_H
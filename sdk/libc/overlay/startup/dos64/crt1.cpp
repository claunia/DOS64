// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file crt1.cpp
 * @brief crt1 of DOS64 programs: from the kernel's entry to main and exit.
 *
 * The kernel starts the program at dos64_start with its PIB. The arguments are
 * split from the command line: blanks separate them, double quotes group them,
 * and two double quotes inside quotes stand for one; there are no backslash
 * escapes, as backslashes are path separators. The environment comes from the
 * PIB too. main returns into exit(), which runs the atexit handlers and flushes
 * the streams.
 */

#include "config/app.h"
#include "image.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/macros/config.h"
#include "src/stdlib/exit.h"
#include "src/stdlib/malloc.h"

namespace LIBC_NAMESPACE_DECL {
AppProperties app;
} // namespace LIBC_NAMESPACE_DECL

namespace {

bool is_blank(char c) { return c == ' ' || c == '\t'; }

// Splits a command line into `argv` when it is not null, writing the
// arguments into `text`; returns how many there are.
int split(const char *line, char **argv, char *text) {
  int count = 0;

  for (;;) {
    while (is_blank(*line))
      ++line;
    if (!*line)
      return count;

    if (argv)
      argv[count] = text;
    ++count;

    bool quoted = false;
    while (*line && (quoted || !is_blank(*line))) {
      if (*line == '"') {
        if (quoted && line[1] == '"') {
          if (text)
            *text++ = '"';
          line += 2;
          continue;
        }
        quoted = !quoted;
        ++line;
        continue;
      }
      if (text)
        *text++ = *line;
      ++line;
    }
    if (text)
      *text++ = '\0';
  }
}

unsigned long long length(const char *s) {
  unsigned long long n = 0;
  while (s[n])
    ++n;
  return n;
}

} // namespace

extern "C" {

int main(int argc, char **argv, char **envp);

// The program's image, which the compiler names to __cxa_thread_atexit() for
// thread_local objects with destructors.
void *__dso_handle = &__dso_handle;

// Called by the compiler at the start of main in MinGW mode.
void __main(void) { dos64_startup::run_constructors(true); }

[[noreturn]] void dos64_start(dos64_pib *pib) {
  using namespace LIBC_NAMESPACE;

  app.pib = pib;
  app.start_ticks =
      static_cast<unsigned long long>(dos64::syscall(DOS64_SYS_TICKS));

  // The environment: an array of pointers into the PIB's block.
  int variables = 0;
  for (const char *e = pib->environment; e && *e; e += length(e) + 1)
    ++variables;

  auto **envp = static_cast<char **>(
      malloc(sizeof(char *) * static_cast<unsigned>(variables + 1)));
  if (!envp)
    exit(127);

  int at = 0;
  for (char *e = pib->environment; e && *e; e += length(e) + 1)
    envp[at++] = e;
  envp[at] = nullptr;

  // getenv() reads it from here: there is no POSIX environ (D111).
  app.env_ptr = reinterpret_cast<uintptr_t *>(envp);

  // The arguments: the program, then the command line split.
  const char *line = pib->command_line ? pib->command_line : "";
  int argc = 1 + split(line, nullptr, nullptr);
  unsigned long long program = length(pib->program) + 1;

  auto **argv = static_cast<char **>(
      malloc(sizeof(char *) * static_cast<unsigned>(argc + 1) + program +
             length(line) + 1));
  if (!argv)
    exit(127);

  char *text = reinterpret_cast<char *>(argv + argc + 1);
  argv[0] = text;
  for (unsigned long long i = 0; i < program; ++i)
    text[i] = pib->program[i];
  split(line, argv + 1, text + program);
  argv[argc] = nullptr;

  dos64_startup::run_constructors(true);
  exit(main(argc, argv, envp));
}

} // extern "C"
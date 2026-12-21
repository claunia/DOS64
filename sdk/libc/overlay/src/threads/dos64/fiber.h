// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fiber.h
 * @brief The cooperative threads of a DOS64 program, under its C11 thread
 * functions (D084, D113).
 *
 * DOS64 runs one program at a time, on one processor, and its kernel has no
 * threads. A program's threads are fibers: each has its own stack, and one
 * runs until it waits (for a mutex, a condition variable, another thread, a
 * once call, a sleep or a yield), when the next one that can go on runs. Each
 * has its own copy of the program's thread-local storage, which the kernel
 * makes (D276), and its own errno.
 */

#ifndef LLVM_LIBC_SRC_THREADS_DOS64_FIBER_H
#define LLVM_LIBC_SRC_THREADS_DOS64_FIBER_H

#include "hdr/types/clockid_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/struct_timespec.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace fiber {

/// The thread-specific data keys a program may have.
constexpr unsigned KEYS = 128;

/// A deadline that never comes.
constexpr long long NO_DEADLINE = -1;

struct Fiber {
  void *sp;    ///< Its stack pointer while another fiber runs.
  void *stack; ///< Its own stack; null for the program's first thread.
  void *(*start)(void *);
  void *arg;
  void *result;
  const void *waiting; ///< What it waits for while blocked.
  long long deadline;  ///< Milliseconds of the monotonic clock, or NO_DEADLINE.
  bool blocked;
  bool timed_out;
  bool finished;
  bool detached;
  int error; ///< errno while another fiber runs.
  /// Its thread-local storage: the array GS:58h points to while it runs.
  void *storage;
  unsigned id;
  Fiber *next; ///< The ring of every fiber.
  void *specific[KEYS];
};

/// The running fiber.
Fiber *self();

/// Milliseconds of the monotonic clock.
long long now();

/// The monotonic deadline of an absolute time of @p clock.
long long deadline(const timespec *abstime, clockid_t clock);

/// Waits until wake() is called for @p object or @p deadline passes; false
/// when it passed.
bool block(const void *object, long long deadline);

/// Lets one fiber, or all, that wait for @p object go on.
void wake(const void *object, bool all);

/// Lets every other fiber that can go on run first.
void yield();

/// Waits @p milliseconds, while the other fibers run.
void sleep(long long milliseconds);

/// A new fiber, which runs from its next turn; null without memory.
Fiber *create(void *(*start)(void *), void *arg, size_t stack_size,
              bool detached);

/// Ends the running fiber with @p result.
[[noreturn]] void exit(void *result);

/// Waits for @p fiber to end, and frees it.
void join(Fiber *fiber, void **result);

/// Frees @p fiber when it ends, or now if it has ended.
void detach(Fiber *fiber);

int key_create(unsigned *key, void (*destructor)(void *));
int key_delete(unsigned key);

} // namespace fiber
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_THREADS_DOS64_FIBER_H
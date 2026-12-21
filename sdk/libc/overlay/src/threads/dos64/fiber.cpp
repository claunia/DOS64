// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fiber.cpp
 * @brief The cooperative threads of a DOS64 program (D084).
 *
 * The fibers form a ring, the program's first thread among them. A fiber that
 * waits marks what for and hands the processor to the next one in the ring
 * that can go on; when every fiber waits with a deadline, the program sleeps
 * until the nearest, and when every fiber waits without one, they never will
 * go on and the program is aborted.
 *
 * Each fiber has its own copy of the program's thread-local storage (D276):
 * the program's first thread keeps the one the kernel gave the program, and
 * every other gets one from DOS64_SYS_TLS_CREATE. The word at GS:58h, which
 * the compiler's code reads to find a thread-local variable, points to the
 * running fiber's, and each switch puts the next fiber's there.
 */

#include "src/threads/dos64/fiber.h"

#include "hdr/time_macros.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/time/clock_gettime.h"
#include "src/stdlib/abort.h"
#include "src/stdlib/exit.h"
#include "src/stdlib/free.h"
#include "src/stdlib/malloc.h"
#include "src/string/memset.h"

#include <stdint.h>

// The switch from one fiber to another, in the Microsoft x64 ABI: it keeps the
// registers a call must keep (RBX, RBP, RDI, RSI, R12 to R15, XMM6 to XMM15,
// MXCSR's and the x87 control word's settings), stores the stack pointer in
// *save (RCX) and goes on with the fiber whose stack pointer is next (RDX).
// A new fiber's stack holds a frame of this shape whose return address is
// __dos64_fiber_start and whose R12 is the fiber.
extern "C" void __dos64_fiber_switch(void **save, void *next);
extern "C" void __dos64_fiber_start();
extern "C" [[noreturn]] void __dos64_fiber_main(void *fiber);

asm(R"(
  .text
  .globl __dos64_fiber_switch
  .p2align 4
__dos64_fiber_switch:
  pushq %rbx
  pushq %rbp
  pushq %rdi
  pushq %rsi
  pushq %r12
  pushq %r13
  pushq %r14
  pushq %r15
  subq $168, %rsp
  movaps %xmm6, 0(%rsp)
  movaps %xmm7, 16(%rsp)
  movaps %xmm8, 32(%rsp)
  movaps %xmm9, 48(%rsp)
  movaps %xmm10, 64(%rsp)
  movaps %xmm11, 80(%rsp)
  movaps %xmm12, 96(%rsp)
  movaps %xmm13, 112(%rsp)
  movaps %xmm14, 128(%rsp)
  movaps %xmm15, 144(%rsp)
  stmxcsr 160(%rsp)
  fnstcw 164(%rsp)
  movq %rsp, (%rcx)
  movq %rdx, %rsp
  ldmxcsr 160(%rsp)
  fldcw 164(%rsp)
  movaps 0(%rsp), %xmm6
  movaps 16(%rsp), %xmm7
  movaps 32(%rsp), %xmm8
  movaps 48(%rsp), %xmm9
  movaps 64(%rsp), %xmm10
  movaps 80(%rsp), %xmm11
  movaps 96(%rsp), %xmm12
  movaps 112(%rsp), %xmm13
  movaps 128(%rsp), %xmm14
  movaps 144(%rsp), %xmm15
  addq $168, %rsp
  popq %r15
  popq %r14
  popq %r13
  popq %r12
  popq %rsi
  popq %rdi
  popq %rbp
  popq %rbx
  retq

  .globl __dos64_fiber_start
  .p2align 4
__dos64_fiber_start:
  movq %r12, %rcx
  subq $32, %rsp
  callq __dos64_fiber_main
  ud2
)");

namespace LIBC_NAMESPACE_DECL {
namespace fiber {

namespace {

/// The bytes of the frame __dos64_fiber_switch keeps on a stack.
constexpr size_t SWITCH_FRAME = 240;

/// The stack of a new fiber when the program does not say.
constexpr size_t DEFAULT_STACK = 1024 * 1024;
constexpr size_t MINIMUM_STACK = 64 * 1024;

/// How often thread-specific data destructors run when they set values again.
constexpr int DESTRUCTOR_ROUNDS = 4;

Fiber first;
Fiber *current;
unsigned next_id = 2;

bool key_used[KEYS];
void (*key_destructor[KEYS])(void *);

/// What sleeping fibers wait for: nothing ever wakes it.
char sleeping;

/// The thread block's word that points to the running thread's TLS array.
constexpr unsigned TLS_POINTER = 0x58;

void *storage() {
  void *array;
  __asm__ volatile("movq %%gs:%c1, %0" : "=r"(array) : "i"(TLS_POINTER));
  return array;
}

void use_storage(void *array) {
  __asm__ volatile("movq %0, %%gs:%c1"
                   :
                   : "r"(array), "i"(TLS_POINTER)
                   : "memory");
}

Fiber *running() {
  if (!current) {
    first.id = 1;
    first.deadline = NO_DEADLINE;
    first.next = &first;
    first.storage = storage();
    current = &first;
  }
  return current;
}

/// Takes @p fiber out of the ring and frees it; it has ended and is not
/// running.
void release(Fiber *fiber) {
  Fiber *before = fiber;
  while (before->next != fiber)
    before = before->next;
  before->next = fiber->next;
  // Its thread_local objects were destroyed as it ended, and GS:58h points to
  // the running fiber's storage, never to an ended one's.
  dos64::syscall(DOS64_SYS_TLS_FREE,
                 reinterpret_cast<unsigned long long>(fiber->storage));
  LIBC_NAMESPACE::free(fiber->stack);
  LIBC_NAMESPACE::free(fiber);
}

/// Frees the detached fibers that have ended.
void sweep() {
  Fiber *me = running();
  for (Fiber *f = me->next; f != me;) {
    Fiber *after = f->next;
    if (f->finished && f->detached)
      release(f);
    f = after;
  }
}

/// The next fiber that can go on, the running one last; sleeps while all wait
/// for a deadline, and is null when all wait without one.
Fiber *pick() {
  Fiber *me = running();
  for (;;) {
    long long time = now();
    long long soonest = NO_DEADLINE;
    Fiber *f = me->next;
    for (;;) {
      if (!f->finished) {
        if (f->blocked && f->deadline != NO_DEADLINE && f->deadline <= time) {
          f->blocked = false;
          f->timed_out = true;
          f->waiting = nullptr;
        }
        if (!f->blocked)
          return f;
        if (f->deadline != NO_DEADLINE &&
            (soonest == NO_DEADLINE || f->deadline < soonest))
          soonest = f->deadline;
      }
      if (f == me)
        break;
      f = f->next;
    }
    if (soonest == NO_DEADLINE)
      return nullptr;
    dos64::syscall(DOS64_SYS_SLEEP,
                   static_cast<unsigned long long>(soonest - time));
  }
}

/// Runs @p next, and comes back when this fiber's turn comes again.
void switch_to(Fiber *next) {
  Fiber *me = running();
  if (next == me)
    return;
  me->error = libc_errno;
  current = next;
  use_storage(next->storage);
  __dos64_fiber_switch(&me->sp, next->sp);
  libc_errno = me->error;
  sweep();
}

/// Runs the next fiber that can go on, or aborts when none ever will.
void run_next() {
  Fiber *next = pick();
  if (!next)
    LIBC_NAMESPACE::abort();
  switch_to(next);
}

void run_destructors(Fiber *fiber) {
  for (int round = 0; round < DESTRUCTOR_ROUNDS; round++) {
    bool ran = false;
    for (unsigned key = 0; key < KEYS; key++) {
      void *value = fiber->specific[key];
      if (!value || !key_used[key] || !key_destructor[key])
        continue;
      fiber->specific[key] = nullptr;
      key_destructor[key](value);
      ran = true;
    }
    if (!ran)
      break;
  }
}

} // namespace

Fiber *self() { return running(); }

long long now() {
  timespec ts;
  internal::clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<long long>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

long long deadline(const timespec *abstime, clockid_t clock) {
  timespec ts;
  if (!internal::clock_gettime(clock, &ts).has_value())
    return now();
  long long left_ns =
      (static_cast<long long>(abstime->tv_sec) - ts.tv_sec) * 1000000000 +
      (abstime->tv_nsec - ts.tv_nsec);
  if (left_ns <= 0)
    return now();
  // Rounded up, and a millisecond more for now()'s, which is cut short: a
  // wait may end late but never early.
  return now() + (left_ns + 999999) / 1000000 + 1;
}

bool block(const void *object, long long until) {
  Fiber *me = running();
  me->waiting = object;
  me->deadline = until;
  me->timed_out = false;
  me->blocked = true;
  run_next();
  me->deadline = NO_DEADLINE;
  return !me->timed_out;
}

void wake(const void *object, bool all) {
  Fiber *me = running();
  Fiber *f = me->next;
  for (;;) {
    if (f->blocked && f->waiting == object) {
      f->blocked = false;
      f->waiting = nullptr;
      if (!all)
        return;
    }
    if (f == me)
      return;
    f = f->next;
  }
}

void yield() { switch_to(pick()); }

void sleep(long long milliseconds) {
  Fiber *me = running();
  if (milliseconds <= 0) {
    yield();
    return;
  }
  // Alone, the program simply sleeps.
  if (me->next == me) {
    dos64::syscall(DOS64_SYS_SLEEP,
                   static_cast<unsigned long long>(milliseconds));
    return;
  }
  // A millisecond more, as now() is cut short: a sleep may be longer but never
  // shorter.
  block(&sleeping, now() + milliseconds + 1);
}

Fiber *create(void *(*start)(void *), void *arg, size_t stack_size,
              bool detached) {
  Fiber *me = running();
  if (stack_size == 0)
    stack_size = DEFAULT_STACK;
  if (stack_size < MINIMUM_STACK)
    stack_size = MINIMUM_STACK;

  auto *fiber = static_cast<Fiber *>(LIBC_NAMESPACE::malloc(sizeof(Fiber)));
  void *stack = LIBC_NAMESPACE::malloc(stack_size);
  long long tls = dos64::syscall(DOS64_SYS_TLS_CREATE);
  if (!fiber || !stack || tls < 0) {
    LIBC_NAMESPACE::free(fiber);
    LIBC_NAMESPACE::free(stack);
    if (tls >= 0)
      dos64::syscall(DOS64_SYS_TLS_FREE, static_cast<unsigned long long>(tls));
    return nullptr;
  }

  LIBC_NAMESPACE::memset(fiber, 0, sizeof(Fiber));
  fiber->stack = stack;
  fiber->storage = reinterpret_cast<void *>(tls);
  fiber->start = start;
  fiber->arg = arg;
  fiber->deadline = NO_DEADLINE;
  fiber->detached = detached;
  fiber->id = next_id++;

  // The frame __dos64_fiber_switch takes off the stack: default floating
  // point settings, the fiber in R12, and __dos64_fiber_start to return to.
  uintptr_t top = (reinterpret_cast<uintptr_t>(stack) + stack_size) &
                  ~static_cast<uintptr_t>(15);
  auto *frame = reinterpret_cast<uint8_t *>(top - SWITCH_FRAME);
  LIBC_NAMESPACE::memset(frame, 0, SWITCH_FRAME);
  *reinterpret_cast<uint32_t *>(frame + 160) = 0x1F80;
  *reinterpret_cast<uint16_t *>(frame + 164) = 0x037F;
  *reinterpret_cast<uint64_t *>(frame + 192) =
      reinterpret_cast<uint64_t>(fiber);
  *reinterpret_cast<uint64_t *>(frame + 232) =
      reinterpret_cast<uint64_t>(&__dos64_fiber_start);
  fiber->sp = frame;

  // Last in the ring, so it runs after those already waiting their turn.
  Fiber *before = me;
  while (before->next != me)
    before = before->next;
  fiber->next = me;
  before->next = fiber;
  return fiber;
}

void exit(void *result) {
  Fiber *me = running();
  run_destructors(me);

  // When the program's first thread ends, so does the program.
  if (me == &first)
    LIBC_NAMESPACE::exit(0);

  me->result = result;
  me->finished = true;
  wake(me, true);
  run_next();
  __builtin_unreachable();
}

void join(Fiber *fiber, void **result) {
  while (!fiber->finished)
    block(fiber, NO_DEADLINE);
  if (result)
    *result = fiber->result;
  release(fiber);
}

void detach(Fiber *fiber) {
  if (fiber->finished)
    release(fiber);
  else
    fiber->detached = true;
}

int key_create(unsigned *key, void (*destructor)(void *)) {
  for (unsigned k = 0; k < KEYS; k++)
    if (!key_used[k]) {
      key_used[k] = true;
      key_destructor[k] = destructor;
      *key = k;
      return 0;
    }
  return EAGAIN;
}

int key_delete(unsigned key) {
  if (key >= KEYS || !key_used[key])
    return EINVAL;
  key_used[key] = false;
  Fiber *me = running();
  Fiber *f = me;
  do {
    f->specific[key] = nullptr;
    f = f->next;
  } while (f != me);
  return 0;
}

} // namespace fiber
} // namespace LIBC_NAMESPACE_DECL

extern "C" void __dos64_fiber_main(void *argument) {
  auto *fiber = static_cast<LIBC_NAMESPACE::fiber::Fiber *>(argument);
  LIBC_NAMESPACE::fiber::exit(fiber->start(fiber->arg));
}
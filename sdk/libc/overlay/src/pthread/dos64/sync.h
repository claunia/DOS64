// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sync.h
 * @brief Mutexes, condition variables and read-write locks over DOS64's
 * cooperative threads (D084).
 *
 * Only one fiber runs at a time and none is interrupted, so no state needs
 * atomic operations: a fiber that cannot take a lock waits for it with
 * fiber::block(), and the one that lets it go wakes it.
 *
 * A mutex is locked while its futex word is 1; __owner is its fiber's id and
 * __lock_count how many times it holds it. A read-write lock's __state counts
 * its readers, or is -1 while a writer holds it.
 */

#ifndef LLVM_LIBC_SRC_PTHREAD_DOS64_SYNC_H
#define LLVM_LIBC_SRC_PTHREAD_DOS64_SYNC_H

#include "hdr/errno_macros.h"
#include "hdr/time_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"

#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {
namespace fiber {

LIBC_INLINE int mutex_lock(pthread_mutex_t *mutex, long long until) {
  Fiber *me = self();
  if (mutex->__ftxw.__word && mutex->__owner == static_cast<pid_t>(me->id)) {
    if (mutex->__recursive) {
      mutex->__lock_count++;
      return 0;
    }
    if (mutex->__error_checking)
      return EDEADLK;
  }
  while (mutex->__ftxw.__word)
    if (!block(mutex, until))
      return ETIMEDOUT;
  mutex->__ftxw.__word = 1;
  mutex->__owner = static_cast<pid_t>(me->id);
  mutex->__lock_count = 1;
  return 0;
}

LIBC_INLINE int mutex_unlock(pthread_mutex_t *mutex) {
  if (!mutex->__ftxw.__word || mutex->__owner != static_cast<pid_t>(self()->id))
    return EPERM;
  if (--mutex->__lock_count)
    return 0;
  mutex->__ftxw.__word = 0;
  mutex->__owner = 0;
  wake(mutex, false);
  return 0;
}

// A condition variable is only the address its waiters wait for: a
// pthread_cond_t or a cnd_t.
LIBC_INLINE int cond_wait(const void *cond, pthread_mutex_t *mutex,
                          long long until) {
  if (!mutex->__ftxw.__word || mutex->__owner != static_cast<pid_t>(self()->id))
    return EPERM;

  // The mutex is let go entirely, however often it is held, and taken back as
  // it was.
  size_t count = mutex->__lock_count;
  mutex->__lock_count = 1;
  mutex_unlock(mutex);
  bool woken = block(cond, until);
  mutex_lock(mutex, NO_DEADLINE);
  mutex->__lock_count = count;
  return woken ? 0 : ETIMEDOUT;
}

LIBC_INLINE int rwlock_lock(pthread_rwlock_t *lock, bool write, bool wait) {
  for (;;) {
    int state = lock->__raw.__state;
    if (write ? state == 0 : state >= 0) {
      lock->__raw.__state = write ? -1 : state + 1;
      return 0;
    }
    if (!wait)
      return EBUSY;
    block(lock, NO_DEADLINE);
  }
}

LIBC_INLINE int rwlock_unlock(pthread_rwlock_t *lock) {
  int state = lock->__raw.__state;
  if (state == 0)
    return EPERM;
  lock->__raw.__state = state < 0 ? 0 : state - 1;
  if (lock->__raw.__state == 0)
    wake(lock, true);
  return 0;
}

} // namespace fiber
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_PTHREAD_DOS64_SYNC_H
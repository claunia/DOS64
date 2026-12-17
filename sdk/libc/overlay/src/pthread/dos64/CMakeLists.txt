# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# DOS64's pthread functions, over the cooperative threads of fiber.cpp (D084), and LLVM's attribute functions, whose
# sources are in the directory above.

add_object_library(
  fiber
  SRCS
    fiber.cpp
  HDRS
    fiber.h
  DEPENDS
    libc.hdr.time_macros
    libc.hdr.types.clockid_t
    libc.hdr.types.size_t
    libc.hdr.types.struct_timespec
    libc.src.__support.common
    libc.src.__support.libc_errno
    libc.src.__support.time.clock_gettime
    libc.src.stdlib.abort
    libc.src.stdlib.exit
    libc.src.stdlib.free
    libc.src.stdlib.malloc
    libc.src.string.memset
)

add_header_library(
  sync
  HDRS
    sync.h
  DEPENDS
    .fiber
    libc.hdr.errno_macros
    libc.hdr.time_macros
    libc.include.pthread
)

add_entrypoint_object(
  pthread_create
  SRCS
    pthread_create.cpp
  HDRS
    ../pthread_create.h
  DEPENDS
    libc.include.pthread
    .fiber
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_join
  SRCS
    pthread_join.cpp
  HDRS
    ../pthread_join.h
  DEPENDS
    libc.include.pthread
    .fiber
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_detach
  SRCS
    pthread_detach.cpp
  HDRS
    ../pthread_detach.h
  DEPENDS
    libc.include.pthread
    .fiber
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_self
  SRCS
    pthread_self.cpp
  HDRS
    ../pthread_self.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_equal
  SRCS
    pthread_equal.cpp
  HDRS
    ../pthread_equal.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_exit
  SRCS
    pthread_exit.cpp
  HDRS
    ../pthread_exit.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_mutex_init
  SRCS
    pthread_mutex_init.cpp
  HDRS
    ../pthread_mutex_init.h
  DEPENDS
    libc.include.pthread
    .pthread_mutexattr
    libc.src.string.memset
)

add_entrypoint_object(
  pthread_mutex_destroy
  SRCS
    pthread_mutex_destroy.cpp
  HDRS
    ../pthread_mutex_destroy.h
  DEPENDS
    libc.include.pthread
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_mutex_lock
  SRCS
    pthread_mutex_lock.cpp
  HDRS
    ../pthread_mutex_lock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_mutex_trylock
  SRCS
    pthread_mutex_trylock.cpp
  HDRS
    ../pthread_mutex_trylock.h
  DEPENDS
    libc.include.pthread
    .sync
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_mutex_unlock
  SRCS
    pthread_mutex_unlock.cpp
  HDRS
    ../pthread_mutex_unlock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_cond_init
  SRCS
    pthread_cond_init.cpp
  HDRS
    ../pthread_cond_init.h
  DEPENDS
    libc.include.pthread
    libc.src.string.memset
    libc.hdr.time_macros
)

add_entrypoint_object(
  pthread_cond_destroy
  SRCS
    pthread_cond_destroy.cpp
  HDRS
    ../pthread_cond_destroy.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_cond_wait
  SRCS
    pthread_cond_wait.cpp
  HDRS
    ../pthread_cond_wait.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_cond_timedwait
  SRCS
    pthread_cond_timedwait.cpp
  HDRS
    ../pthread_cond_timedwait.h
  DEPENDS
    libc.include.pthread
    .sync
    libc.hdr.time_macros
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_cond_signal
  SRCS
    pthread_cond_signal.cpp
  HDRS
    ../pthread_cond_signal.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_cond_broadcast
  SRCS
    pthread_cond_broadcast.cpp
  HDRS
    ../pthread_cond_broadcast.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_once
  SRCS
    pthread_once.cpp
  HDRS
    ../pthread_once.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_key_create
  SRCS
    pthread_key_create.cpp
  HDRS
    ../pthread_key_create.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_key_delete
  SRCS
    pthread_key_delete.cpp
  HDRS
    ../pthread_key_delete.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_getspecific
  SRCS
    pthread_getspecific.cpp
  HDRS
    ../pthread_getspecific.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_setspecific
  SRCS
    pthread_setspecific.cpp
  HDRS
    ../pthread_setspecific.h
  DEPENDS
    libc.include.pthread
    .fiber
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_rwlock_init
  SRCS
    pthread_rwlock_init.cpp
  HDRS
    ../pthread_rwlock_init.h
  DEPENDS
    libc.include.pthread
    libc.src.string.memset
)

add_entrypoint_object(
  pthread_rwlock_destroy
  SRCS
    pthread_rwlock_destroy.cpp
  HDRS
    ../pthread_rwlock_destroy.h
  DEPENDS
    libc.include.pthread
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_rwlock_rdlock
  SRCS
    pthread_rwlock_rdlock.cpp
  HDRS
    ../pthread_rwlock_rdlock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_rwlock_tryrdlock
  SRCS
    pthread_rwlock_tryrdlock.cpp
  HDRS
    ../pthread_rwlock_tryrdlock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_rwlock_wrlock
  SRCS
    pthread_rwlock_wrlock.cpp
  HDRS
    ../pthread_rwlock_wrlock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_rwlock_trywrlock
  SRCS
    pthread_rwlock_trywrlock.cpp
  HDRS
    ../pthread_rwlock_trywrlock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_rwlock_unlock
  SRCS
    pthread_rwlock_unlock.cpp
  HDRS
    ../pthread_rwlock_unlock.h
  DEPENDS
    libc.include.pthread
    .sync
)

add_entrypoint_object(
  pthread_getunique_np
  SRCS
    pthread_getunique_np.cpp
  HDRS
    ../pthread_getunique_np.h
  DEPENDS
    libc.include.pthread
    .fiber
    libc.hdr.errno_macros
)

add_entrypoint_object(
  pthread_getthreadid_np
  SRCS
    pthread_getthreadid_np.cpp
  HDRS
    ../pthread_getthreadid_np.h
  DEPENDS
    libc.include.pthread
    .fiber
)

add_entrypoint_object(
  pthread_attr_init
  SRCS
    pthread_attr_init.cpp
  HDRS
    ../pthread_attr_init.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  sched_yield
  SRCS
    sched_yield.cpp
  HDRS
    ../../sched/sched_yield.h
  DEPENDS
    libc.include.sched
    .fiber
)

# LLVM's attribute functions.

add_header_library(
  pthread_mutexattr
  HDRS
    ../pthread_mutexattr.h
  DEPENDS
    libc.src.__support.common
    libc.include.pthread
)

add_entrypoint_object(
  pthread_attr_destroy
  SRCS
    ../pthread_attr_destroy.cpp
  HDRS
    ../pthread_attr_destroy.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_attr_getdetachstate
  SRCS
    ../pthread_attr_getdetachstate.cpp
  HDRS
    ../pthread_attr_getdetachstate.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_attr_setdetachstate
  SRCS
    ../pthread_attr_setdetachstate.cpp
  HDRS
    ../pthread_attr_setdetachstate.h
  DEPENDS
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_attr_getstacksize
  SRCS
    ../pthread_attr_getstacksize.cpp
  HDRS
    ../pthread_attr_getstacksize.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_attr_setstacksize
  SRCS
    ../pthread_attr_setstacksize.cpp
  HDRS
    ../pthread_attr_setstacksize.h
  DEPENDS
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_attr_getguardsize
  SRCS
    ../pthread_attr_getguardsize.cpp
  HDRS
    ../pthread_attr_getguardsize.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_condattr_destroy
  SRCS
    ../pthread_condattr_destroy.cpp
  HDRS
    ../pthread_condattr_destroy.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_condattr_getclock
  SRCS
    ../pthread_condattr_getclock.cpp
  HDRS
    ../pthread_condattr_getclock.h
  DEPENDS
    libc.include.pthread
    libc.include.sys_types
)

add_entrypoint_object(
  pthread_condattr_getpshared
  SRCS
    ../pthread_condattr_getpshared.cpp
  HDRS
    ../pthread_condattr_getpshared.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_condattr_init
  SRCS
    ../pthread_condattr_init.cpp
  HDRS
    ../pthread_condattr_init.h
  DEPENDS
    libc.include.pthread
    libc.include.time
)

add_entrypoint_object(
  pthread_condattr_setclock
  SRCS
    ../pthread_condattr_setclock.cpp
  HDRS
    ../pthread_condattr_setclock.h
  DEPENDS
    libc.include.pthread
    libc.include.sys_types
    libc.include.time
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_condattr_setpshared
  SRCS
    ../pthread_condattr_setpshared.cpp
  HDRS
    ../pthread_condattr_setpshared.h
  DEPENDS
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_mutexattr_destroy
  SRCS
    ../pthread_mutexattr_destroy.cpp
  HDRS
    ../pthread_mutexattr_destroy.h
  DEPENDS
    .pthread_mutexattr
    libc.src.errno.errno
    libc.include.pthread
)

add_entrypoint_object(
  pthread_mutexattr_getpshared
  SRCS
    ../pthread_mutexattr_getpshared.cpp
  HDRS
    ../pthread_mutexattr_getpshared.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
)

add_entrypoint_object(
  pthread_mutexattr_getrobust
  SRCS
    ../pthread_mutexattr_getrobust.cpp
  HDRS
    ../pthread_mutexattr_getrobust.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
)

add_entrypoint_object(
  pthread_mutexattr_gettype
  SRCS
    ../pthread_mutexattr_gettype.cpp
  HDRS
    ../pthread_mutexattr_gettype.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
)

add_entrypoint_object(
  pthread_mutexattr_init
  SRCS
    ../pthread_mutexattr_init.cpp
  HDRS
    ../pthread_mutexattr_init.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
)

add_entrypoint_object(
  pthread_mutexattr_setpshared
  SRCS
    ../pthread_mutexattr_setpshared.cpp
  HDRS
    ../pthread_mutexattr_setpshared.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_mutexattr_setrobust
  SRCS
    ../pthread_mutexattr_setrobust.cpp
  HDRS
    ../pthread_mutexattr_setrobust.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_mutexattr_settype
  SRCS
    ../pthread_mutexattr_settype.cpp
  HDRS
    ../pthread_mutexattr_settype.h
  DEPENDS
    .pthread_mutexattr
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_rwlockattr_destroy
  SRCS
    ../pthread_rwlockattr_destroy.cpp
  HDRS
    ../pthread_rwlockattr_destroy.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_rwlockattr_getkind_np
  SRCS
    ../pthread_rwlockattr_getkind_np.cpp
  HDRS
    ../pthread_rwlockattr_getkind_np.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_rwlockattr_getpshared
  SRCS
    ../pthread_rwlockattr_getpshared.cpp
  HDRS
    ../pthread_rwlockattr_getpshared.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_rwlockattr_init
  SRCS
    ../pthread_rwlockattr_init.cpp
  HDRS
    ../pthread_rwlockattr_init.h
  DEPENDS
    libc.include.pthread
)

add_entrypoint_object(
  pthread_rwlockattr_setkind_np
  SRCS
    ../pthread_rwlockattr_setkind_np.cpp
  HDRS
    ../pthread_rwlockattr_setkind_np.h
  DEPENDS
    libc.include.pthread
    libc.src.errno.errno
)

add_entrypoint_object(
  pthread_rwlockattr_setpshared
  SRCS
    ../pthread_rwlockattr_setpshared.cpp
  HDRS
    ../pthread_rwlockattr_setpshared.h
  DEPENDS
    libc.include.pthread
    libc.src.errno.errno
)
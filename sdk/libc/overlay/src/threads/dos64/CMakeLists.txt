# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# DOS64's C11 thread functions, over the cooperative threads of fiber.cpp (D084, D111, D113).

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
    libc.include.threads
)

add_entrypoint_object(
  call_once
  SRCS
    call_once.cpp
  HDRS
    ../call_once.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  cnd_init
  SRCS
    cnd_init.cpp
  HDRS
    ../cnd_init.h
  DEPENDS
    libc.include.threads
    libc.src.string.memset
)

add_entrypoint_object(
  cnd_destroy
  SRCS
    cnd_destroy.cpp
  HDRS
    ../cnd_destroy.h
  DEPENDS
    libc.include.threads
)

add_entrypoint_object(
  cnd_signal
  SRCS
    cnd_signal.cpp
  HDRS
    ../cnd_signal.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  cnd_broadcast
  SRCS
    cnd_broadcast.cpp
  HDRS
    ../cnd_broadcast.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  cnd_wait
  SRCS
    cnd_wait.cpp
  HDRS
    ../cnd_wait.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
    libc.src.threads.dos64.sync
)

add_entrypoint_object(
  cnd_timedwait
  SRCS
    cnd_timedwait.cpp
  HDRS
    ../cnd_timedwait.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
    libc.src.threads.dos64.sync
    libc.hdr.errno_macros
    libc.hdr.time_macros
)

add_entrypoint_object(
  mtx_init
  SRCS
    mtx_init.cpp
  HDRS
    ../mtx_init.h
  DEPENDS
    libc.include.threads
    libc.src.string.memset
)

add_entrypoint_object(
  mtx_destroy
  SRCS
    mtx_destroy.cpp
  HDRS
    ../mtx_destroy.h
  DEPENDS
    libc.include.threads
)

add_entrypoint_object(
  mtx_lock
  SRCS
    mtx_lock.cpp
  HDRS
    ../mtx_lock.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
    libc.src.threads.dos64.sync
)

add_entrypoint_object(
  mtx_timedlock
  SRCS
    mtx_timedlock.cpp
  HDRS
    ../mtx_timedlock.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
    libc.src.threads.dos64.sync
    libc.hdr.errno_macros
    libc.hdr.time_macros
)

add_entrypoint_object(
  mtx_trylock
  SRCS
    mtx_trylock.cpp
  HDRS
    ../mtx_trylock.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
    libc.src.threads.dos64.sync
)

add_entrypoint_object(
  mtx_unlock
  SRCS
    mtx_unlock.cpp
  HDRS
    ../mtx_unlock.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
    libc.src.threads.dos64.sync
)

add_entrypoint_object(
  thrd_create
  SRCS
    thrd_create.cpp
  HDRS
    ../thrd_create.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  thrd_current
  SRCS
    thrd_current.cpp
  HDRS
    ../thrd_current.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  thrd_detach
  SRCS
    thrd_detach.cpp
  HDRS
    ../thrd_detach.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  thrd_equal
  SRCS
    thrd_equal.cpp
  HDRS
    ../thrd_equal.h
  DEPENDS
    libc.include.threads
)

add_entrypoint_object(
  thrd_exit
  SRCS
    thrd_exit.cpp
  HDRS
    ../thrd_exit.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  thrd_join
  SRCS
    thrd_join.cpp
  HDRS
    ../thrd_join.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  thrd_sleep
  SRCS
    thrd_sleep.cpp
  HDRS
    ../thrd_sleep.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  thrd_yield
  SRCS
    thrd_yield.cpp
  HDRS
    ../thrd_yield.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  tss_create
  SRCS
    tss_create.cpp
  HDRS
    ../tss_create.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  tss_delete
  SRCS
    tss_delete.cpp
  HDRS
    ../tss_delete.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  tss_get
  SRCS
    tss_get.cpp
  HDRS
    ../tss_get.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)

add_entrypoint_object(
  tss_set
  SRCS
    tss_set.cpp
  HDRS
    ../tss_set.h
  DEPENDS
    libc.include.threads
    libc.src.threads.dos64.fiber
)
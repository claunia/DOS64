// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
 */
/**
 * @file dos64.h
 * @brief libuv's types and handles' private fields on DOS64.
 *
 * DOS64's libuv (D120) has one thread, and DOS64's EXEC runs a program to its end: a loop has no poller, only the
 * queue of what is ready to be called back. Threads' types are placeholders, as in CMake's bootstrap; networking is
 * left out.
 */

#ifndef UV_DOS64_H
#define UV_DOS64_H

#include <stddef.h>
#include <stdint.h>

#include "uv/threadpool.h"

/* libuv's API counts bytes in ssize_t, as its Windows layer defines it. */
#ifndef _SSIZE_T_DEFINED
typedef intptr_t ssize_t;
#define _SSIZE_T_DEFINED
#endif

/* Networking is left out: its structures are only named, for uv.h's prototypes. */
struct addrinfo;
struct sockaddr;
struct sockaddr_in;
struct sockaddr_in6;
struct sockaddr_storage;

typedef struct uv_buf_t
{
    char  *base;
    size_t len;
} uv_buf_t;

typedef int uv_file;
typedef int uv_os_sock_t;
typedef int uv_os_fd_t;
typedef int uv_pid_t;
typedef int uv_gid_t;
typedef int uv_uid_t;

/* One thread: libuv's thread types are placeholders, as in CMake's bootstrap build. */
#define UV_ONCE_INIT 0
typedef int uv_once_t;
typedef int uv_thread_t;
typedef int uv_mutex_t;
typedef int uv_rwlock_t;
typedef int uv_sem_t;
typedef int uv_cond_t;
typedef int uv_key_t;
typedef int uv_barrier_t;

/* A directory entry, for uv_fs_readdir(), which DOS64 does not give. */
typedef struct
{
    char name[256];
} uv__dirent_t;

#define UV_DIR_PRIVATE_FIELDS void *dir;

#define UV_DYNAMIC /* empty */

typedef struct
{
    void *handle;
    char *errmsg;
} uv_lib_t;

#define UV_LOOP_PRIVATE_FIELDS        \
    unsigned long flags;              \
    struct                            \
    {                                 \
        void        *min;             \
        unsigned int nelts;           \
    } timer_heap;                     \
    uint64_t         timer_counter;   \
    uint64_t         time;            \
    struct uv__queue pending_queue;   \
    struct uv__queue idle_handles;    \
    struct uv__queue prepare_handles; \
    struct uv__queue check_handles;   \
    struct uv__queue async_handles;   \
    struct uv__queue process_handles; \
    struct uv__queue reading_handles; \
    struct uv__queue signal_handles;  \
    uv_handle_t     *closing_handles;

#define UV_REQ_TYPE_PRIVATE /* empty */

/* A request done waits in the loop's pending queue for its callback. */
#define UV_REQ_PRIVATE_FIELDS       \
    struct uv__queue dos64_pending; \
    int              dos64_status;

#define UV_PRIVATE_REQ_TYPES /* empty */

#define UV_WRITE_PRIVATE_FIELDS    /* empty */
#define UV_CONNECT_PRIVATE_FIELDS  /* empty */
#define UV_SHUTDOWN_PRIVATE_FIELDS /* empty */
#define UV_UDP_SEND_PRIVATE_FIELDS /* empty */

#define UV_HANDLE_PRIVATE_FIELDS \
    uv_handle_t *next_closing;   \
    unsigned int flags;

/* A stream is a DOS64 handle: a file, a device, or one end of a pipe (D120). */
#define UV_STREAM_PRIVATE_FIELDS \
    int              fd;         \
    struct uv__queue reading_queue;

#define UV_TCP_PRIVATE_FIELDS  /* empty */
#define UV_UDP_PRIVATE_FIELDS  /* empty */
#define UV_PIPE_PRIVATE_FIELDS /* empty */
#define UV_POLL_PRIVATE_FIELDS /* empty */

#define UV_PREPARE_PRIVATE_FIELDS \
    uv_prepare_cb    prepare_cb;  \
    struct uv__queue queue;

#define UV_CHECK_PRIVATE_FIELDS \
    uv_check_cb      check_cb;  \
    struct uv__queue queue;

#define UV_IDLE_PRIVATE_FIELDS \
    uv_idle_cb       idle_cb;  \
    struct uv__queue queue;

#define UV_ASYNC_PRIVATE_FIELDS \
    uv_async_cb      async_cb;  \
    struct uv__queue queue;     \
    int              pending;

#define UV_TIMER_PRIVATE_FIELDS   \
    uv_timer_cb timer_cb;         \
    union                         \
    {                             \
        void            *heap[3]; \
        struct uv__queue queue;   \
    } node;                       \
    uint64_t timeout;             \
    uint64_t repeat;              \
    uint64_t start_id;

#define UV_GETADDRINFO_PRIVATE_FIELDS /* empty */
#define UV_GETNAMEINFO_PRIVATE_FIELDS /* empty */

/* A process has ended when uv_spawn() returns: its exit is called back from the loop. */
#define UV_PROCESS_PRIVATE_FIELDS \
    struct uv__queue queue;       \
    int64_t          exit_status; \
    int              term_signal; \
    int              ended;

#define UV_FS_PRIVATE_FIELDS   /* empty */
#define UV_WORK_PRIVATE_FIELDS /* empty */

#define UV_TTY_PRIVATE_FIELDS int mode;

#define UV_SIGNAL_PRIVATE_FIELDS     \
    struct uv__queue queue;          \
    unsigned int     caught_signals; \
    unsigned int     dispatched_signals;

#define UV_FS_EVENT_PRIVATE_FIELDS /* empty */

/* uv_fs_open()'s flags are DOS64's. */
#define UV_FS_O_RDONLY      0x0000
#define UV_FS_O_WRONLY      0x0001
#define UV_FS_O_RDWR        0x0002
#define UV_FS_O_CREAT       0x0100
#define UV_FS_O_TRUNC       0x0200
#define UV_FS_O_EXCL        0x0400
#define UV_FS_O_APPEND      0x0800
#define UV_FS_O_DIRECT      0
#define UV_FS_O_DIRECTORY   0
#define UV_FS_O_DSYNC       0
#define UV_FS_O_EXLOCK      0
#define UV_FS_O_NOATIME     0
#define UV_FS_O_NOCTTY      0
#define UV_FS_O_NOFOLLOW    0
#define UV_FS_O_NONBLOCK    0
#define UV_FS_O_SYMLINK     0
#define UV_FS_O_SYNC        0
#define UV_FS_O_FILEMAP     0
#define UV_FS_O_RANDOM      0
#define UV_FS_O_SHORT_LIVED 0
#define UV_FS_O_SEQUENTIAL  0
#define UV_FS_O_TEMPORARY   0

#endif
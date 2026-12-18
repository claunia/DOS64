// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
 */
/**
 * @file core.c
 * @brief libuv's loop on DOS64: one thread, and nothing to poll.
 *
 * What would be polled elsewhere is ready on DOS64 (D120): a process has ended when uv_spawn() returns, a pipe holds
 * all its writer wrote, and a write is done when it returns. A pass of the loop runs the due timers, the requests that
 * are done, the idle and prepare handles, the reads, ended processes, async sends and signals, the check handles and
 * the closed handles. With nothing ready, the loop sleeps until its next timer.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "heap-inl.h"
#include "internal.h"

int uv_loop_init(uv_loop_t *loop)
{
    void                       *saved_data = loop->data;
    uv__loop_internal_fields_t *fields;

    memset(loop, 0, sizeof(*loop));
    loop->data = saved_data;

    fields = uv__calloc(1, sizeof(*fields));

    if(fields == NULL) return UV_ENOMEM;

    loop->internal_fields = fields;

    heap_init((struct heap *)&loop->timer_heap);
    uv__queue_init(&loop->handle_queue);
    uv__queue_init(&loop->pending_queue);
    uv__queue_init(&loop->idle_handles);
    uv__queue_init(&loop->prepare_handles);
    uv__queue_init(&loop->check_handles);
    uv__queue_init(&loop->async_handles);
    uv__queue_init(&loop->process_handles);
    uv__queue_init(&loop->reading_handles);
    uv__queue_init(&loop->signal_handles);

    loop->active_handles    = 0;
    loop->active_reqs.count = 0;
    loop->closing_handles   = NULL;
    loop->stop_flag         = 0;
    uv_update_time(loop);

    return 0;
}

void uv__loop_close(uv_loop_t *loop)
{
    uv__free(loop->internal_fields);
    loop->internal_fields = NULL;
}

int uv__loop_configure(uv_loop_t *loop, uv_loop_option option, va_list ap)
{
    (void)loop;
    (void)option;
    (void)ap;

    return UV_ENOSYS;
}

int uv_loop_fork(uv_loop_t *loop)
{
    (void)loop;

    return UV_ENOSYS;
}

int uv_backend_fd(const uv_loop_t *loop)
{
    (void)loop;

    return -1;
}

int uv_backend_timeout(const uv_loop_t *loop)
{
    if(loop->stop_flag || !uv__queue_empty(&loop->pending_queue) || !uv__queue_empty(&loop->idle_handles) ||
       loop->closing_handles != NULL)
        return 0;

    return uv__next_timeout(loop);
}

uint64_t uv_hrtime(void) { return (uint64_t)dos64_microseconds() * 1000u; }

void uv_update_time(uv_loop_t *loop) { loop->time = uv_hrtime() / 1000000u; }

int uv_loop_alive(const uv_loop_t *loop)
{ return uv__has_active_handles(loop) || uv__has_active_reqs(loop) || loop->closing_handles != NULL; }

int uv_is_active(const uv_handle_t *handle) { return uv__is_active(handle); }

int uv_is_closing(const uv_handle_t *handle) { return uv__is_closing(handle); }

// ----- Requests

void uv__dos64_complete(uv_loop_t *loop, uv_req_t *req)
{ uv__queue_insert_tail(&loop->pending_queue, &req->dos64_pending); }

int uv__dos64_run_pending(uv_loop_t *loop)
{
    struct uv__queue queue;
    int              ran = 0;

    uv__queue_move(&loop->pending_queue, &queue);

    while(!uv__queue_empty(&queue))
    {
        struct uv__queue *q   = uv__queue_head(&queue);
        uv_req_t         *req = uv__queue_data(q, uv_req_t, dos64_pending);

        uv__queue_remove(q);
        uv__req_unregister(loop);

        switch(req->type)
        {
            case UV_WRITE:
            {
                uv_write_t *write = (uv_write_t *)req;

                if(write->cb) write->cb(write, req->dos64_status);
                break;
            }
            case UV_SHUTDOWN:
            {
                uv_shutdown_t *shutdown = (uv_shutdown_t *)req;

                if(shutdown->cb) shutdown->cb(shutdown, req->dos64_status);
                break;
            }
            case UV_FS:
            {
                uv_fs_t *fs = (uv_fs_t *)req;

                if(fs->cb) fs->cb(fs);
                break;
            }
            default:
                break;
        }

        ran++;
    }

    return ran;
}

// ----- Idle, prepare and check handles

#define UV_DOS64_WATCHER(name, type, list)                                 \
    int uv_##name##_init(uv_loop_t *loop, uv_##name##_t *handle)           \
    {                                                                      \
        uv__handle_init(loop, (uv_handle_t *)handle, type);                \
        handle->name##_cb = NULL;                                          \
        return 0;                                                          \
    }                                                                      \
                                                                           \
    int uv_##name##_start(uv_##name##_t *handle, uv_##name##_cb cb)        \
    {                                                                      \
        if(uv__is_active(handle)) return 0;                                \
        if(cb == NULL) return UV_EINVAL;                                   \
        uv__queue_insert_head(&handle->loop->list, &handle->queue);        \
        handle->name##_cb = cb;                                            \
        uv__handle_start(handle);                                          \
        return 0;                                                          \
    }                                                                      \
                                                                           \
    int uv_##name##_stop(uv_##name##_t *handle)                            \
    {                                                                      \
        if(!uv__is_active(handle)) return 0;                               \
        uv__queue_remove(&handle->queue);                                  \
        uv__handle_stop(handle);                                           \
        return 0;                                                          \
    }                                                                      \
                                                                           \
    static int run_##name(uv_loop_t *loop)                                 \
    {                                                                      \
        struct uv__queue queue;                                            \
        int              ran = 0;                                          \
        uv__queue_move(&loop->list, &queue);                               \
        while(!uv__queue_empty(&queue))                                    \
        {                                                                  \
            struct uv__queue *q = uv__queue_head(&queue);                  \
            uv_##name##_t    *h = uv__queue_data(q, uv_##name##_t, queue); \
            uv__queue_remove(q);                                           \
            uv__queue_insert_tail(&loop->list, q);                         \
            h->name##_cb(h);                                               \
            ran++;                                                         \
        }                                                                  \
        return ran;                                                        \
    }

UV_DOS64_WATCHER(idle, UV_IDLE, idle_handles)
UV_DOS64_WATCHER(prepare, UV_PREPARE, prepare_handles)
UV_DOS64_WATCHER(check, UV_CHECK, check_handles)

// ----- Async handles: uv_async_send() sets their flag, the loop calls them back

int uv_async_init(uv_loop_t *loop, uv_async_t *handle, uv_async_cb async_cb)
{
    uv__handle_init(loop, (uv_handle_t *)handle, UV_ASYNC);
    handle->async_cb = async_cb;
    handle->pending  = 0;
    uv__queue_insert_tail(&loop->async_handles, &handle->queue);
    uv__handle_start(handle);

    return 0;
}

void uv__async_notify(uv_async_t *handle) { (void)handle; }

static int run_async(uv_loop_t *loop)
{
    struct uv__queue queue;
    int              ran = 0;

    // A callback may close its handle, or others.
    uv__queue_move(&loop->async_handles, &queue);

    while(!uv__queue_empty(&queue))
    {
        struct uv__queue *q = uv__queue_head(&queue);
        uv_async_t       *h = uv__queue_data(q, uv_async_t, queue);

        uv__queue_remove(q);
        uv__queue_insert_tail(&loop->async_handles, q);

        if(!(h->pending & 1)) continue;

        h->pending &= ~1;

        if(h->async_cb)
        {
            h->async_cb(h);
            ran++;
        }
    }

    return ran;
}

// ----- Closing handles

void uv_close(uv_handle_t *handle, uv_close_cb close_cb)
{
    assert(!uv__is_closing(handle));

    handle->flags |= UV_HANDLE_CLOSING;
    handle->close_cb = close_cb;

    switch(handle->type)
    {
        case UV_NAMED_PIPE:
        case UV_TTY:
        case UV_TCP:
            uv__stream_close((uv_stream_t *)handle);
            break;
        case UV_TIMER:
            uv__timer_close((uv_timer_t *)handle);
            break;
        case UV_IDLE:
            uv_idle_stop((uv_idle_t *)handle);
            break;
        case UV_PREPARE:
            uv_prepare_stop((uv_prepare_t *)handle);
            break;
        case UV_CHECK:
            uv_check_stop((uv_check_t *)handle);
            break;
        case UV_ASYNC:
            uv__queue_remove(&((uv_async_t *)handle)->queue);
            uv__handle_stop(handle);
            break;
        case UV_PROCESS:
            uv__process_close((uv_process_t *)handle);
            break;
        case UV_SIGNAL:
            uv__signal_close((uv_signal_t *)handle);
            break;
        default:
            uv__handle_stop(handle);
            break;
    }

    handle->next_closing          = handle->loop->closing_handles;
    handle->loop->closing_handles = handle;
}

static int run_closing(uv_loop_t *loop)
{
    uv_handle_t *handle = loop->closing_handles;
    int          ran    = 0;

    loop->closing_handles = NULL;

    while(handle)
    {
        uv_handle_t *next = handle->next_closing;

        handle->flags |= UV_HANDLE_CLOSED;
        uv__handle_unref(handle);
        uv__queue_remove(&handle->handle_queue);

        if(handle->close_cb) handle->close_cb(handle);

        handle = next;
        ran++;
    }

    return ran;
}

// ----- The loop

int uv_run(uv_loop_t *loop, uv_run_mode mode)
{
    int alive = uv_loop_alive(loop);

    if(!alive) uv_update_time(loop);

    while(alive && !loop->stop_flag)
    {
        int ran = 0;

        uv_update_time(loop);
        uv__run_timers(loop);

        ran += uv__dos64_run_pending(loop);
        ran += run_idle(loop);
        ran += run_prepare(loop);
        ran += uv__dos64_run_reads(loop);
        ran += uv__dos64_run_processes(loop);
        ran += run_async(loop);
        ran += uv__dos64_run_signals(loop);
        ran += run_check(loop);
        ran += run_closing(loop);

        if(mode == UV_RUN_ONCE)
        {
            uv_update_time(loop);
            uv__run_timers(loop);
        }

        alive = uv_loop_alive(loop);

        if(mode == UV_RUN_ONCE || mode == UV_RUN_NOWAIT) break;

        // Nothing ready: wait for the next timer, or for Ctrl-C when there is none.
        if(alive && !ran && uv__queue_empty(&loop->pending_queue) && uv__queue_empty(&loop->idle_handles))
        {
            int timeout = uv__next_timeout(loop);

            dos64_sleep((uint64_t)(timeout < 0 || timeout > 50 ? 50 : timeout));
        }
    }

    if(loop->stop_flag) loop->stop_flag = 0;

    return alive;
}

// ----- Errors

int uv__dos64_error(int64_t result) { return result < 0 ? UV__ERR(dos64_to_errno(result)) : 0; }

int uv_translate_sys_error(int sys_errno) { return sys_errno <= 0 ? sys_errno : -sys_errno; }

// ----- What one thread needs of libuv's threads

int uv_mutex_init(uv_mutex_t *mutex)
{
    *mutex = 0;
    return 0;
}

int uv_mutex_init_recursive(uv_mutex_t *mutex) { return uv_mutex_init(mutex); }

void uv_mutex_destroy(uv_mutex_t *mutex) { (void)mutex; }

void uv_mutex_lock(uv_mutex_t *mutex) { (void)mutex; }

void uv_mutex_unlock(uv_mutex_t *mutex) { (void)mutex; }

int uv_mutex_trylock(uv_mutex_t *mutex)
{
    (void)mutex;
    return 0;
}

void uv_once(uv_once_t *guard, void (*callback)(void))
{
    if(*guard) return;

    *guard = 1;
    callback();
}

void uv__threadpool_cleanup(void) {}

void uv__process_title_cleanup(void) {}

void uv__signal_cleanup(void) {}

// ----- The system

uv_pid_t uv_os_getpid(void) { return (uv_pid_t)dos64_get_pib()->id; }

uv_pid_t uv_os_getppid(void) { return (uv_pid_t)dos64_get_pib()->parent_id; }

int uv_cpumask_size(void) { return UV_ENOTSUP; }

unsigned int uv_available_parallelism(void) { return 1; }

int uv_gettimeofday(uv_timeval64_t *tv)
{
    if(tv == NULL) return UV_EINVAL;

    tv->tv_sec  = (int64_t)time(NULL);
    tv->tv_usec = (int32_t)(dos64_microseconds() % 1000000);

    return 0;
}

void uv_sleep(unsigned int msec) { dos64_sleep(msec); }

void uv_disable_stdio_inheritance(void) {}

int uv_os_getenv(const char *name, char *buffer, size_t *size)
{
    const char *value = getenv(name);
    size_t      length;

    if(name == NULL || buffer == NULL || size == NULL || *size == 0) return UV_EINVAL;

    if(value == NULL) return UV_ENOENT;

    length = strlen(value);

    if(length >= *size)
    {
        *size = length + 1;
        return UV_ENOBUFS;
    }

    memcpy(buffer, value, length + 1);
    *size = length;

    return 0;
}

int uv_cwd(char *buffer, size_t *size)
{
    int64_t result;

    if(buffer == NULL || size == NULL || *size == 0) return UV_EINVAL;

    result = dos64_getcwd(0, buffer, *size);

    if(result < 0) return uv__dos64_error(result);

    *size = strlen(buffer);

    return 0;
}

int64_t uv__dos64_chdir(const char *path)
{
    int64_t result = dos64_chdir(path);

    if(result >= 0 && path[0] && path[1] == ':')
    {
        int letter = path[0] >= 'a' && path[0] <= 'z' ? path[0] - 'a' : path[0] - 'A';

        result = dos64_set_drive(letter);
    }

    return result < 0 ? result : 0;
}

int uv_chdir(const char *dir) { return uv__dos64_error(uv__dos64_chdir(dir)); }

int uv_exepath(char *buffer, size_t *size)
{
    const char *program = dos64_get_pib()->program;
    size_t      length  = strlen(program);

    if(buffer == NULL || size == NULL || *size == 0) return UV_EINVAL;

    if(length >= *size) length = *size - 1;

    memcpy(buffer, program, length);
    buffer[length] = '\0';
    *size          = length;

    return 0;
}
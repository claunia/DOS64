// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_syscond.c
 * @brief SDL condition variables on DOS64: C11 ones.
 */

#include "SDL_internal.h"

#ifdef SDL_THREAD_DOS64

#include "SDL_mutex.h"
#include "SDL_sysmutex_c.h"
#include "SDL_syssync.h"

struct SDL_cond
{
    cnd_t condition;
};

SDL_cond *SDL_CreateCond(void)
{
    SDL_cond *cond = (SDL_cond *)SDL_calloc(1, sizeof(*cond));

    if (!cond) {
        SDL_OutOfMemory();
    } else if (cnd_init(&cond->condition) != thrd_success) {
        SDL_free(cond);
        cond = NULL;
        SDL_SetError("Couldn't create condition variable");
    }

    return cond;
}

void SDL_DestroyCond(SDL_cond *cond)
{
    if (cond) {
        cnd_destroy(&cond->condition);
        SDL_free(cond);
    }
}

int SDL_CondSignal(SDL_cond *cond)
{
    if (!cond) {
        return SDL_InvalidParamError("cond");
    }

    return cnd_signal(&cond->condition) == thrd_success ? 0 : SDL_SetError("cnd_signal() failed");
}

int SDL_CondBroadcast(SDL_cond *cond)
{
    if (!cond) {
        return SDL_InvalidParamError("cond");
    }

    return cnd_broadcast(&cond->condition) == thrd_success ? 0 : SDL_SetError("cnd_broadcast() failed");
}

int SDL_CondWaitTimeout(SDL_cond *cond, SDL_mutex *mutex, Uint32 ms)
{
    struct timespec deadline;
    int             result;

    if (!cond) {
        return SDL_InvalidParamError("cond");
    }

    if (!mutex) {
        return SDL_InvalidParamError("mutex");
    }

    if (ms == SDL_MUTEX_MAXWAIT) {
        return cnd_wait(&cond->condition, &mutex->mutex) == thrd_success ? 0 : SDL_SetError("cnd_wait() failed");
    }

    deadline = SDL_DOS64_Deadline(ms);
    result   = cnd_timedwait(&cond->condition, &mutex->mutex, &deadline);

    if (result == thrd_timedout) {
        return SDL_MUTEX_TIMEDOUT;
    }

    return result == thrd_success ? 0 : SDL_SetError("cnd_timedwait() failed");
}

int SDL_CondWait(SDL_cond *cond, SDL_mutex *mutex)
{
    return SDL_CondWaitTimeout(cond, mutex, SDL_MUTEX_MAXWAIT);
}

#endif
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
 * @file SDL_syssem.c
 * @brief SDL semaphores on DOS64: a count guarded by a C11 mutex and condition variable.
 */

#include "SDL_internal.h"

#ifdef SDL_THREAD_DOS64

#include <threads.h>

#include "SDL_mutex.h"
#include "SDL_syssync.h"

struct SDL_semaphore
{
    mtx_t  mutex;
    cnd_t  posted;
    Uint32 count;
};

SDL_sem *SDL_CreateSemaphore(Uint32 initial_value)
{
    SDL_sem *sem = (SDL_sem *)SDL_calloc(1, sizeof(*sem));

    if (!sem) {
        SDL_OutOfMemory();
        return NULL;
    }

    if (mtx_init(&sem->mutex, mtx_plain) != thrd_success) {
        SDL_free(sem);
        SDL_SetError("Couldn't create semaphore");
        return NULL;
    }

    if (cnd_init(&sem->posted) != thrd_success) {
        mtx_destroy(&sem->mutex);
        SDL_free(sem);
        SDL_SetError("Couldn't create semaphore");
        return NULL;
    }

    sem->count = initial_value;
    return sem;
}

void SDL_DestroySemaphore(SDL_sem *sem)
{
    if (sem) {
        cnd_destroy(&sem->posted);
        mtx_destroy(&sem->mutex);
        SDL_free(sem);
    }
}

int SDL_SemWaitTimeout(SDL_sem *sem, Uint32 timeout)
{
    struct timespec deadline;
    int             result = 0;

    if (!sem) {
        return SDL_InvalidParamError("sem");
    }

    if (timeout != 0 && timeout != SDL_MUTEX_MAXWAIT) {
        deadline = SDL_DOS64_Deadline(timeout);
    }

    mtx_lock(&sem->mutex);

    while (sem->count == 0 && result == 0) {
        if (timeout == 0) {
            result = SDL_MUTEX_TIMEDOUT;
        } else if (timeout == SDL_MUTEX_MAXWAIT) {
            if (cnd_wait(&sem->posted, &sem->mutex) != thrd_success) {
                result = SDL_SetError("cnd_wait() failed");
            }
        } else if (cnd_timedwait(&sem->posted, &sem->mutex, &deadline) != thrd_success) {
            result = SDL_MUTEX_TIMEDOUT;
        }
    }

    if (sem->count > 0) {
        sem->count--;
        result = 0;
    }

    mtx_unlock(&sem->mutex);

    // A loop that only tries the semaphore still lets the thread that posts it run.
    if (timeout == 0 && result == SDL_MUTEX_TIMEDOUT) {
        thrd_yield();
    }

    return result;
}

int SDL_SemTryWait(SDL_sem *sem)
{
    return SDL_SemWaitTimeout(sem, 0);
}

int SDL_SemWait(SDL_sem *sem)
{
    return SDL_SemWaitTimeout(sem, SDL_MUTEX_MAXWAIT);
}

Uint32 SDL_SemValue(SDL_sem *sem)
{
    if (!sem) {
        SDL_InvalidParamError("sem");
        return 0;
    }

    return sem->count;
}

int SDL_SemPost(SDL_sem *sem)
{
    if (!sem) {
        return SDL_InvalidParamError("sem");
    }

    mtx_lock(&sem->mutex);
    sem->count++;
    cnd_signal(&sem->posted);
    mtx_unlock(&sem->mutex);
    return 0;
}

#endif
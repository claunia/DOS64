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

#include "SDL_syssync.h"

struct SDL_Semaphore
{
    mtx_t  mutex;
    cnd_t  posted;
    Uint32 count;
};

SDL_Semaphore *SDL_CreateSemaphore(Uint32 initial_value)
{
    SDL_Semaphore *sem = (SDL_Semaphore *)SDL_calloc(1, sizeof(*sem));

    if (!sem) {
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

void SDL_DestroySemaphore(SDL_Semaphore *sem)
{
    if (sem) {
        cnd_destroy(&sem->posted);
        mtx_destroy(&sem->mutex);
        SDL_free(sem);
    }
}

bool SDL_WaitSemaphoreTimeoutNS(SDL_Semaphore *sem, Sint64 timeoutNS)
{
    struct timespec deadline;
    bool            taken;

    if (!sem) {
        return true;
    }

    if (timeoutNS > 0) {
        deadline = SDL_DOS64_Deadline(timeoutNS);
    }

    mtx_lock(&sem->mutex);

    while (sem->count == 0 && timeoutNS != 0) {
        if (timeoutNS < 0) {
            if (cnd_wait(&sem->posted, &sem->mutex) != thrd_success) {
                break;
            }
        } else if (cnd_timedwait(&sem->posted, &sem->mutex, &deadline) != thrd_success) {
            break;
        }
    }

    taken = sem->count > 0;

    if (taken) {
        sem->count--;
    }

    mtx_unlock(&sem->mutex);

    // A loop that only tries the semaphore still lets the thread that posts it run.
    if (timeoutNS == 0 && !taken) {
        thrd_yield();
    }

    return taken;
}

Uint32 SDL_GetSemaphoreValue(SDL_Semaphore *sem)
{
    return sem ? sem->count : 0;
}

void SDL_SignalSemaphore(SDL_Semaphore *sem)
{
    if (sem) {
        mtx_lock(&sem->mutex);
        sem->count++;
        cnd_signal(&sem->posted);
        mtx_unlock(&sem->mutex);
    }
}

#endif
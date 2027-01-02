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
 * @file SDL_sysmutex.c
 * @brief SDL mutexes on DOS64: C11 recursive mutexes.
 */

#include "SDL_internal.h"

#ifdef SDL_THREAD_DOS64

#include <threads.h>

#include "SDL_mutex.h"
#include "SDL_sysmutex_c.h"

SDL_mutex *SDL_CreateMutex(void)
{
    SDL_mutex *mutex = (SDL_mutex *)SDL_calloc(1, sizeof(*mutex));

    if (!mutex) {
        SDL_OutOfMemory();
    } else if (mtx_init(&mutex->mutex, mtx_recursive) != thrd_success) {
        SDL_free(mutex);
        mutex = NULL;
        SDL_SetError("Couldn't create mutex");
    }

    return mutex;
}

void SDL_DestroyMutex(SDL_mutex *mutex)
{
    if (mutex) {
        mtx_destroy(&mutex->mutex);
        SDL_free(mutex);
    }
}

int SDL_LockMutex(SDL_mutex *mutex) SDL_NO_THREAD_SAFETY_ANALYSIS
{
    if (mutex && mtx_lock(&mutex->mutex) != thrd_success) {
        return SDL_SetError("Couldn't lock mutex");
    }

    return 0;
}

int SDL_TryLockMutex(SDL_mutex *mutex)
{
    int result;

    if (!mutex) {
        return 0;
    }

    result = mtx_trylock(&mutex->mutex);

    if (result == thrd_busy) {
        return SDL_MUTEX_TIMEDOUT;
    }

    return result == thrd_success ? 0 : SDL_SetError("Couldn't lock mutex");
}

int SDL_UnlockMutex(SDL_mutex *mutex) SDL_NO_THREAD_SAFETY_ANALYSIS
{
    if (mutex && mtx_unlock(&mutex->mutex) != thrd_success) {
        return SDL_SetError("Couldn't unlock mutex");
    }

    return 0;
}

#endif
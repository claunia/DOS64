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

#include "SDL_sysmutex_c.h"

SDL_Mutex *SDL_CreateMutex(void)
{
    SDL_Mutex *mutex = (SDL_Mutex *)SDL_calloc(1, sizeof(*mutex));

    if (mutex && mtx_init(&mutex->mutex, mtx_recursive) != thrd_success) {
        SDL_free(mutex);
        mutex = NULL;
        SDL_SetError("Couldn't create mutex");
    }

    return mutex;
}

void SDL_DestroyMutex(SDL_Mutex *mutex)
{
    if (mutex) {
        mtx_destroy(&mutex->mutex);
        SDL_free(mutex);
    }
}

void SDL_LockMutex(SDL_Mutex *mutex) SDL_NO_THREAD_SAFETY_ANALYSIS
{
    if (mutex) {
        const int result = mtx_lock(&mutex->mutex);

        SDL_assert(result == thrd_success);
        (void)result;
    }
}

bool SDL_TryLockMutex(SDL_Mutex *mutex)
{
    return !mutex || mtx_trylock(&mutex->mutex) == thrd_success;
}

void SDL_UnlockMutex(SDL_Mutex *mutex) SDL_NO_THREAD_SAFETY_ANALYSIS
{
    if (mutex) {
        mtx_unlock(&mutex->mutex);
    }
}

#endif
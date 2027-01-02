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

#include "SDL_sysmutex_c.h"
#include "SDL_syssync.h"

struct SDL_Condition
{
    cnd_t condition;
};

SDL_Condition *SDL_CreateCondition(void)
{
    SDL_Condition *cond = (SDL_Condition *)SDL_calloc(1, sizeof(*cond));

    if (cond && cnd_init(&cond->condition) != thrd_success) {
        SDL_free(cond);
        cond = NULL;
        SDL_SetError("Couldn't create condition variable");
    }

    return cond;
}

void SDL_DestroyCondition(SDL_Condition *cond)
{
    if (cond) {
        cnd_destroy(&cond->condition);
        SDL_free(cond);
    }
}

void SDL_SignalCondition(SDL_Condition *cond)
{
    if (cond) {
        cnd_signal(&cond->condition);
    }
}

void SDL_BroadcastCondition(SDL_Condition *cond)
{
    if (cond) {
        cnd_broadcast(&cond->condition);
    }
}

bool SDL_WaitConditionTimeoutNS(SDL_Condition *cond, SDL_Mutex *mutex, Sint64 timeoutNS)
{
    struct timespec deadline;

    if (!cond || !mutex) {
        return true;
    }

    if (timeoutNS < 0) {
        cnd_wait(&cond->condition, &mutex->mutex);
        return true;
    }

    deadline = SDL_DOS64_Deadline(timeoutNS);
    return cnd_timedwait(&cond->condition, &mutex->mutex, &deadline) != thrd_timedout;
}

#endif
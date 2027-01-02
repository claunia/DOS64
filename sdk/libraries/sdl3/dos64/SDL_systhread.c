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
 * @file SDL_systhread.c
 * @brief SDL threads on DOS64: C11 threads.
 *
 * DOS64's C11 threads are cooperative: a thread runs until it waits. SDL_Delay(), SDL_PumpEvents() and the window's
 * update all let the other threads run, so that a program's loop does not keep the audio callback from running.
 */

#include "SDL_internal.h"

#ifdef SDL_THREAD_DOS64

#include <stdint.h>

#include "thread/SDL_systhread.h"
#include "thread/SDL_thread_c.h"

static int run(void *argument)
{
    SDL_RunThread((SDL_Thread *)argument);
    return 0;
}

bool SDL_SYS_CreateThread(SDL_Thread *thread, SDL_FunctionPointer begin, SDL_FunctionPointer end)
{
    // The two are Windows's, to start and end a thread with.
    (void)begin;
    (void)end;

    if (thrd_create(&thread->handle, run, thread) != thrd_success) {
        return SDL_SetError("Not enough resources to create thread");
    }

    return true;
}

void SDL_SYS_SetupThread(const char *name)
{
    (void)name;
}

SDL_ThreadID SDL_GetCurrentThreadID(void)
{
    // A C11 thread is known by the address of what the C library keeps of it.
    return (SDL_ThreadID)(uintptr_t)thrd_current();
}

bool SDL_SYS_SetThreadPriority(SDL_ThreadPriority priority)
{
    // Every thread runs until it waits: there are no priorities to give.
    (void)priority;
    return true;
}

void SDL_SYS_WaitThread(SDL_Thread *thread)
{
    thrd_join(thread->handle, NULL);
}

void SDL_SYS_DetachThread(SDL_Thread *thread)
{
    thrd_detach(thread->handle);
}

#endif
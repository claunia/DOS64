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
 * @file SDL_syssync.h
 * @brief The deadline of a timed wait.
 */

#include <time.h>

/** The time @p nanoseconds from now, as cnd_timedwait() takes it. */
static inline struct timespec SDL_DOS64_Deadline(Sint64 nanoseconds)
{
    struct timespec deadline;

    timespec_get(&deadline, TIME_UTC);
    deadline.tv_sec += nanoseconds / SDL_NS_PER_SECOND;
    deadline.tv_nsec += (long)(nanoseconds % SDL_NS_PER_SECOND);

    if (deadline.tv_nsec >= SDL_NS_PER_SECOND) {
        deadline.tv_sec++;
        deadline.tv_nsec -= SDL_NS_PER_SECOND;
    }

    return deadline;
}
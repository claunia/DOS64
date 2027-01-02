// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file sdl2test.c
 * @brief SDL 2 on DOS64: its threads, synchronization, clock, files and information about the machine.
 */
#include <stdio.h>
#include <string.h>

#include <SDL2/SDL.h>

#define CHECK(condition)                                                                   \
    do                                                                                     \
    {                                                                                      \
        if(!(condition))                                                                   \
        {                                                                                  \
            printf("sdl2test: line %d failed: %s: %s\n", __LINE__, #condition, SDL_GetError()); \
            return 1;                                                                      \
        }                                                                                  \
    } while(0)

#define WORKERS 4
#define ROUNDS  100

static SDL_mutex *mutex;
static SDL_cond  *started;
static SDL_sem   *finished;
static SDL_TLSID  slot;
static int        waiting, total;
static SDL_bool   go;

/** Waits for the others, then adds to the total, letting another thread run while it holds the mutex. */
static int worker(void *data)
{
    const int number = (int)(intptr_t)data;

    SDL_TLSSet(slot, data, NULL);

    SDL_LockMutex(mutex);
    waiting++;

    while(!go) SDL_CondWait(started, mutex);

    SDL_UnlockMutex(mutex);

    for(int i = 0; i < ROUNDS; i++)
    {
        SDL_LockMutex(mutex);
        const int before = total;
        SDL_Delay(0);
        total = before + 1;
        SDL_UnlockMutex(mutex);
    }

    SDL_SemPost(finished);
    return SDL_TLSGet(slot) == (void *)(intptr_t)number ? number : -1;
}

static Uint32 SDLCALL tick(Uint32 interval, void *count)
{
    ++*(int *)count;
    return interval;
}

static int threads(void)
{
    SDL_Thread *thread[WORKERS];

    mutex    = SDL_CreateMutex();
    started  = SDL_CreateCond();
    finished = SDL_CreateSemaphore(0);
    slot     = SDL_TLSCreate();
    CHECK(mutex && started && finished && slot);

    // Nothing is posted yet: a wait with a time limit comes back when it is up.
    const Uint64 before = SDL_GetTicks64();

    CHECK(SDL_SemTryWait(finished) == SDL_MUTEX_TIMEDOUT);
    CHECK(SDL_SemWaitTimeout(finished, 50) == SDL_MUTEX_TIMEDOUT);
    CHECK(SDL_GetTicks64() - before >= 45);

    CHECK(SDL_LockMutex(mutex) == 0);
    CHECK(SDL_LockMutex(mutex) == 0);  // Recursive, as SDL's mutexes are.
    CHECK(SDL_UnlockMutex(mutex) == 0);
    CHECK(SDL_CondWaitTimeout(started, mutex, 20) == SDL_MUTEX_TIMEDOUT);
    CHECK(SDL_UnlockMutex(mutex) == 0);

    for(int i = 0; i < WORKERS; i++)
    {
        thread[i] = SDL_CreateThread(worker, "worker", (void *)(intptr_t)(i + 1));
        CHECK(thread[i]);
        CHECK(SDL_GetThreadID(thread[i]) != SDL_ThreadID());
    }

    while(waiting < WORKERS) SDL_Delay(1);

    SDL_LockMutex(mutex);
    go = SDL_TRUE;
    SDL_CondBroadcast(started);
    SDL_UnlockMutex(mutex);

    for(int i = 0; i < WORKERS; i++) CHECK(SDL_SemWait(finished) == 0);

    for(int i = 0; i < WORKERS; i++)
    {
        int status = 0;

        SDL_WaitThread(thread[i], &status);
        CHECK(status == i + 1);
    }

    CHECK(total == WORKERS * ROUNDS);

    SDL_DestroySemaphore(finished);
    SDL_DestroyCond(started);
    SDL_DestroyMutex(mutex);
    return 0;
}

static int timers(void)
{
    int count = 0;

    const Uint64 ticks = SDL_GetTicks64(), counter = SDL_GetPerformanceCounter();

    SDL_Delay(100);

    const Uint64 took = SDL_GetTicks64() - ticks;
    const Uint64 us   = (SDL_GetPerformanceCounter() - counter) * 1000000 / SDL_GetPerformanceFrequency();

    CHECK(took >= 95 && took < 1000);
    CHECK(us >= 95000 && us < 1000000);

    const SDL_TimerID timer = SDL_AddTimer(10, tick, &count);

    CHECK(timer);
    SDL_Delay(200);
    CHECK(SDL_RemoveTimer(timer));
    CHECK(count >= 5);
    return 0;
}

static int files(void)
{
    char  name[512], text[16] = {0};
    char *base = SDL_GetBasePath();
    char *pref = SDL_GetPrefPath("SDL2TEST", "Settings");

    CHECK(base && base[strlen(base) - 1] == '\\');
    CHECK(pref && strncmp(pref, base, strlen(base)) == 0);
    CHECK(strcmp(pref + strlen(base), "SDL2TEST\\Settings\\") == 0);

    snprintf(name, sizeof(name), "%sFILE.BIN", pref);

    SDL_RWops *file = SDL_RWFromFile(name, "w+b");

    CHECK(file);
    CHECK(SDL_RWwrite(file, "dos64", 1, 5) == 5);

    // Past 4 GiB a long, which is 32 bits on DOS64, could not say where the file is.
    CHECK(SDL_RWseek(file, 0, RW_SEEK_END) == 5);
    CHECK(SDL_RWseek(file, 1, RW_SEEK_SET) == 1);
    CHECK(SDL_RWread(file, text, 1, 4) == 4 && strcmp(text, "os64") == 0);
    CHECK(SDL_RWsize(file) == 5);
    CHECK(SDL_RWclose(file) == 0);
    CHECK(remove(name) == 0);

    SDL_free(base);
    SDL_free(pref);
    return 0;
}

int main(void)
{
    SDL_version version;

    CHECK(SDL_Init(SDL_INIT_TIMER) == 0);

    SDL_GetVersion(&version);
    CHECK(version.major == SDL_MAJOR_VERSION && version.minor == SDL_MINOR_VERSION);
    CHECK(strcmp(SDL_GetPlatform(), "DOS64") == 0);
    CHECK(SDL_GetCPUCount() >= 1);
    CHECK(SDL_GetSystemRAM() >= 16);

    if(threads() || timers() || files()) return 1;

    SDL_Quit();
    puts("sdl2test: ok");
    return 0;
}
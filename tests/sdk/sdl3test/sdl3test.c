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
 * @file sdl3test.c
 * @brief SDL 3 on DOS64: its threads, synchronization, clock and calendar, files and information about the machine.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <dos64.h>

#define CHECK(condition)                                                                   \
    do                                                                                     \
    {                                                                                      \
        if(!(condition))                                                                   \
        {                                                                                  \
            printf("sdl3test: line %d failed: %s: %s\n", __LINE__, #condition, SDL_GetError()); \
            return 1;                                                                      \
        }                                                                                  \
    } while(0)

#define WORKERS 4
#define ROUNDS  100

static SDL_Mutex     *mutex;
static SDL_Condition *started;
static SDL_Semaphore *finished;
static SDL_RWLock    *lock;
static SDL_TLSID      slot;
static int            waiting, total;
static bool           go;

/** Waits for the others, then adds to the total, letting another thread run while it holds the mutex. */
static int worker(void *data)
{
    const int number = (int)(intptr_t)data;

    SDL_SetTLS(&slot, data, NULL);

    SDL_LockMutex(mutex);
    waiting++;

    while(!go) SDL_WaitCondition(started, mutex);

    SDL_UnlockMutex(mutex);

    for(int i = 0; i < ROUNDS; i++)
    {
        SDL_LockMutex(mutex);
        const int before = total;
        SDL_Delay(0);
        total = before + 1;
        SDL_UnlockMutex(mutex);
    }

    SDL_LockRWLockForReading(lock);
    SDL_UnlockRWLock(lock);

    SDL_SignalSemaphore(finished);
    return SDL_GetTLS(&slot) == (void *)(intptr_t)number ? number : -1;
}

static Uint32 SDLCALL tick(void *count, SDL_TimerID id, Uint32 interval)
{
    (void)id;
    ++*(int *)count;
    return interval;
}

static int threads(void)
{
    SDL_Thread *thread[WORKERS];

    mutex    = SDL_CreateMutex();
    started  = SDL_CreateCondition();
    finished = SDL_CreateSemaphore(0);
    lock     = SDL_CreateRWLock();
    CHECK(mutex && started && finished && lock);

    // Nothing is posted yet: a wait with a time limit comes back when it is up.
    const Uint64 before = SDL_GetTicks();

    CHECK(!SDL_TryWaitSemaphore(finished));
    CHECK(!SDL_WaitSemaphoreTimeout(finished, 50));
    CHECK(SDL_GetTicks() - before >= 45);

    SDL_LockMutex(mutex);
    SDL_LockMutex(mutex);  // Recursive, as SDL's mutexes are.
    SDL_UnlockMutex(mutex);
    CHECK(!SDL_WaitConditionTimeout(started, mutex, 20));
    SDL_UnlockMutex(mutex);

    SDL_LockRWLockForWriting(lock);

    for(int i = 0; i < WORKERS; i++)
    {
        thread[i] = SDL_CreateThread(worker, "worker", (void *)(intptr_t)(i + 1));
        CHECK(thread[i]);
        CHECK(SDL_GetThreadID(thread[i]) != SDL_GetCurrentThreadID());
    }

    while(waiting < WORKERS) SDL_Delay(1);

    SDL_LockMutex(mutex);
    go = true;
    SDL_BroadcastCondition(started);
    SDL_UnlockMutex(mutex);

    // The workers end only once they can read what was locked for writing.
    CHECK(!SDL_WaitSemaphoreTimeout(finished, 100));
    SDL_UnlockRWLock(lock);

    for(int i = 0; i < WORKERS; i++) SDL_WaitSemaphore(finished);

    for(int i = 0; i < WORKERS; i++)
    {
        int status = 0;

        SDL_WaitThread(thread[i], &status);
        CHECK(status == i + 1);
    }

    CHECK(total == WORKERS * ROUNDS);

    SDL_DestroyRWLock(lock);
    SDL_DestroySemaphore(finished);
    SDL_DestroyCondition(started);
    SDL_DestroyMutex(mutex);
    return 0;
}

static int timers(void)
{
    int count = 0;

    const Uint64 ticks = SDL_GetTicks(), counter = SDL_GetPerformanceCounter();

    SDL_Delay(100);

    const Uint64 took = SDL_GetTicks() - ticks;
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

static int calendar(void)
{
    SDL_Time       now = 0, again = 0;
    SDL_DateTime   utc, local;
    SDL_DateFormat date;
    SDL_TimeFormat clock;

    CHECK(SDL_GetCurrentTime(&now) && now > 0);
    CHECK(SDL_TimeToDateTime(now, &utc, false) && utc.utc_offset == 0 && utc.year >= 2026);
    CHECK(SDL_TimeToDateTime(now, &local, true));
    CHECK(SDL_DateTimeToTime(&local, &again) && again == now);
    CHECK(SDL_GetDateTimeLocalePreferences(&date, &clock));
    CHECK(date == SDL_DATE_FORMAT_MMDDYYYY && clock == SDL_TIME_FORMAT_12HR);  // Country 1's.
    return 0;
}

/** Counts the files and directories SDL lists. */
static SDL_EnumerationResult SDLCALL count_entry(void *count, const char *directory, const char *name)
{
    if(directory[strlen(directory) - 1] != '\\' || !*name) return SDL_ENUM_FAILURE;

    ++*(int *)count;
    return SDL_ENUM_CONTINUE;
}

static int files(void)
{
    char         name[512], other[512], deep[512], text[16] = {0};
    const char  *base = SDL_GetBasePath();
    char        *pref = SDL_GetPrefPath("SDL3TEST", "Settings");
    char        *current = SDL_GetCurrentDirectory();
    SDL_PathInfo info;
    int          count = 0, matches = 0;

    CHECK(base && base[strlen(base) - 1] == '\\');
    CHECK(pref && strncmp(pref, base, strlen(base)) == 0);
    CHECK(strcmp(pref + strlen(base), "SDL3TEST\\Settings\\") == 0);
    CHECK(current && current[1] == ':' && current[strlen(current) - 1] == '\\');

    snprintf(name, sizeof(name), "%sFILE.BIN", pref);

    SDL_IOStream *file = SDL_IOFromFile(name, "w+b");

    CHECK(file);
    CHECK(SDL_WriteIO(file, "dos64", 5) == 5);
    CHECK(SDL_FlushIO(file));
    CHECK(SDL_SeekIO(file, 0, SDL_IO_SEEK_END) == 5);
    CHECK(SDL_SeekIO(file, 1, SDL_IO_SEEK_SET) == 1);
    CHECK(SDL_ReadIO(file, text, 4) == 4 && strcmp(text, "os64") == 0);
    CHECK(SDL_GetIOSize(file) == 5);
    CHECK(SDL_CloseIO(file));

    // Its time is the calendar's, to the FAT file system's two seconds.
    SDL_Time now = 0;

    CHECK(SDL_GetCurrentTime(&now));
    CHECK(SDL_GetPathInfo(name, &info) && info.type == SDL_PATHTYPE_FILE && info.size == 5);
    const SDL_Time minute = (SDL_Time)SDL_SECONDS_TO_NS(60);

    CHECK(info.modify_time > now - minute && info.modify_time < now + minute);
    CHECK(SDL_GetPathInfo("C:\\", &info) && info.type == SDL_PATHTYPE_DIRECTORY);

    snprintf(other, sizeof(other), "%sCOPY.BIN", pref);
    CHECK(SDL_CopyFile(name, other));

    // A rename replaces the file that has the new name.
    CHECK(SDL_RenamePath(other, name));
    CHECK(!SDL_GetPathInfo(other, &info));

    // A directory's missing parents are made with it.
    snprintf(deep, sizeof(deep), "%sONE\\TWO", pref);
    CHECK(SDL_CreateDirectory(deep) && SDL_CreateDirectory(deep));
    CHECK(SDL_EnumerateDirectory(pref, count_entry, &count) && count == 2);

    char **found = SDL_GlobDirectory(pref, "*.BIN", SDL_GLOB_CASEINSENSITIVE, &matches);

    CHECK(found && matches == 1 && strcmp(found[0], "FILE.BIN") == 0);
    SDL_free(found);

    CHECK(SDL_RemovePath(deep));
    snprintf(deep, sizeof(deep), "%sONE", pref);
    CHECK(SDL_RemovePath(deep));
    CHECK(SDL_RemovePath(name) && SDL_RemovePath(name));

    SDL_free(current);
    SDL_free(pref);
    return 0;
}

static int machine(void)
{
    int                 seconds = 0, percent = 0, count = 0;
    SDL_Locale        **locales = SDL_GetPreferredLocales(&count);

    CHECK(strcmp(SDL_GetPlatform(), "DOS64") == 0);
    CHECK(SDL_GetNumLogicalCPUCores() >= 1);
    CHECK(SDL_GetSystemRAM() >= 64);
    CHECK(SDL_GetPowerInfo(&seconds, &percent) != SDL_POWERSTATE_ERROR);
    CHECK(locales && count == 1 && strcmp(locales[0]->language, "en") == 0 && strcmp(locales[0]->country, "US") == 0);
    SDL_free(locales);
    return 0;
}

int main(void)
{
    CHECK(SDL_Init(0));

    const int result = threads() || timers() || calendar() || files() || machine();

    SDL_Quit();

    if(!result) puts("sdl3test: ok");

    return result;
}
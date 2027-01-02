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
 * @brief SDL 3 on DOS64: its threads, synchronization, clock and calendar, files, information about the machine, video, audio and joysticks.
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
    SDL_PowerState power = SDL_GetPowerInfo(&seconds, &percent);

    // Unknown is what SDL answers when it has no way to ask.
    CHECK(power != SDL_POWERSTATE_ERROR && power != SDL_POWERSTATE_UNKNOWN);
    CHECK(locales && count == 1 && strcmp(locales[0]->language, "en") == 0 && strcmp(locales[0]->country, "US") == 0);
    SDL_free(locales);
    return 0;
}

/** The screen's pixel @p x across and @p y down a picture of 320 by 200 scaled onto it, as red, green and blue. */
static Uint32 shown(const dos64_video_map *screen, int x, int y)
{
    const int width  = screen->width * 200 <= screen->height * 320 ? screen->width : 320 * screen->height / 200;
    const int height = screen->width * 200 <= screen->height * 320 ? 200 * screen->width / 320 : screen->height;
    const int left = (screen->width - width) / 2 + (int)((x + 0.5) * width / 320);
    const int top  = (screen->height - height) / 2 + (int)((y + 0.5) * height / 200);

    const Uint32 pixel =
        *(const Uint32 *)((const Uint8 *)screen->address + (size_t)top * screen->pitch + (size_t)left * 4);

    return (pixel >> screen->red_shift & 0xFF) << 16 | (pixel >> screen->green_shift & 0xFF) << 8 |
           (pixel >> screen->blue_shift & 0xFF);
}

/** A window on the screen, drawn on through its surface and through a renderer. */
static int pictures(void)
{
    dos64_video_mode       before, now;
    dos64_video_map        screen;
    const SDL_DisplayMode *desktop;
    SDL_Rect               left = {0, 0, 160, 200};
    SDL_Event              event;
    int                    focused = 0, modes = 0, w = 0, h = 0;

    CHECK(dos64_video_get_mode(&before) >= 0);
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    CHECK(strcmp(SDL_GetCurrentVideoDriver(), "dos64") == 0);
    desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    CHECK(desktop && desktop->w >= 640 && desktop->h >= 480);

    SDL_free(SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &modes));
    CHECK(modes > 1);

    SDL_Window *window = SDL_CreateWindow("sdl3test", 320, 200, 0);

    CHECK(window);

    while(SDL_PollEvent(&event))
        if(event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) focused = 1;

    CHECK(focused && SDL_GetKeyboardFocus() == window);

    SDL_Surface *surface = SDL_GetWindowSurface(window);

    CHECK(surface && surface->w == 320 && surface->h == 200);
    CHECK(SDL_FillSurfaceRect(surface, NULL, SDL_MapSurfaceRGB(surface, 0, 200, 0)));
    CHECK(SDL_FillSurfaceRect(surface, &left, SDL_MapSurfaceRGB(surface, 200, 0, 0)));
    CHECK(SDL_UpdateWindowSurface(window));

    CHECK(dos64_video_get_mode(&now) >= 0 && now.number == DOS64_VIDEO_NATIVE);
    CHECK(dos64_video_map_screen(&screen) >= 0);
    CHECK(shown(&screen, 1, 1) == 0xC80000 && shown(&screen, 318, 198) == 0x00C800);

    // A window's new size is its picture's.
    CHECK(SDL_SetWindowSize(window, 160, 100) && SDL_GetWindowSize(window, &w, &h) && w == 160 && h == 100);
    CHECK(SDL_SetWindowSize(window, 320, 200));

    // Full screen at the desktop's size, and back.
    CHECK(SDL_SetWindowFullscreen(window, true));
    CHECK(SDL_GetWindowSize(window, &w, &h) && w == desktop->w && h == desktop->h);
    CHECK(SDL_SetWindowFullscreen(window, false));
    CHECK(SDL_GetWindowSize(window, &w, &h) && w == 320 && h == 200);

    SDL_DestroyWindowSurface(window);

    SDL_Renderer *renderer = SDL_CreateRenderer(window, NULL);

    CHECK(renderer && SDL_SetRenderVSync(renderer, 1));
    CHECK(SDL_SetRenderDrawColor(renderer, 0, 0, 200, 255) && SDL_RenderClear(renderer));

    const SDL_FRect half = {0, 0, 160, 200};

    CHECK(SDL_SetRenderDrawColor(renderer, 200, 200, 0, 255) && SDL_RenderFillRect(renderer, &half));
    CHECK(SDL_RenderPresent(renderer));
    CHECK(dos64_video_map_screen(&screen) >= 0);
    CHECK(shown(&screen, 1, 100) == 0xC8C800 && shown(&screen, 318, 100) == 0x0000C8);

    // Frames are paced at the display's rate, 60 a second here.
    const Uint64 start = SDL_GetTicks();

    for(int i = 0; i < 12; i++) SDL_RenderPresent(renderer);

    CHECK(SDL_GetTicks() - start >= 150);

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    CHECK(dos64_video_get_mode(&now) >= 0 && now.number == before.number);
    return 0;
}

/** Half a second of a 400 Hz square wave on the sound card, and of what its input records; nothing without a card. */
static int sound(void)
{
    const SDL_AudioSpec    wanted = {SDL_AUDIO_S16LE, 2, 48000};
    static Sint16          wave[48000];  // Half a second, stereo.
    dos64_audio_device_info info;

    if(dos64_audio_info(0, &info) < 0) return 0;

    CHECK(SDL_Init(SDL_INIT_AUDIO));
    CHECK(strcmp(SDL_GetCurrentAudioDriver(), "dos64") == 0);

    SDL_AudioStream *output = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &wanted, NULL, NULL);

    CHECK(output);

    for(int i = 0; i < 24000; i++) wave[2 * i] = wave[2 * i + 1] = i / 60 % 2 ? 8000 : -8000;

    CHECK(SDL_PutAudioStreamData(output, wave, sizeof(wave)) && SDL_FlushAudioStream(output));

    const Uint64 start = SDL_GetTicks();

    CHECK(SDL_ResumeAudioStreamDevice(output));

    while(SDL_GetAudioStreamQueued(output) > 0 && SDL_GetTicks() - start < 3000) SDL_Delay(10);

    // The card takes it at its own rate, a little ahead of what it plays.
    CHECK(SDL_GetAudioStreamQueued(output) == 0 && SDL_GetTicks() - start >= 300);
    SDL_DestroyAudioStream(output);
    puts("sdl3test: played");

    if(info.input)
    {
        static Sint16    recorded[8192];
        int              got  = 0;
        SDL_AudioStream *input = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &wanted, NULL, NULL);

        CHECK(input && SDL_ResumeAudioStreamDevice(input));

        const Uint64 since = SDL_GetTicks();

        while(got < (int)sizeof(recorded) && SDL_GetTicks() - since < 3000)
        {
            const int read = SDL_GetAudioStreamData(input, (Uint8 *)recorded + got, (int)sizeof(recorded) - got);

            CHECK(read >= 0);
            got += read;
            SDL_Delay(10);
        }

        CHECK(got == (int)sizeof(recorded));
        SDL_DestroyAudioStream(input);
        puts("sdl3test: recorded");
    }

    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return 0;
}

#ifdef SDL3TEST_GAMEPAD
/*
 * No virtual machine has a gamepad: these take the place of libdos64's calls, and give an Xbox 360 controller that the
 * test plugs in and out.
 */
static int                  gamepads;
static dos64_joystick_state gamepad;

int64_t dos64_joystick_get_info(unsigned index, dos64_joystick_info *info)
{
    static const dos64_joystick_info xbox = {
        sizeof(xbox), 7, 0x045E, 0x028E, DOS64_JOYSTICK_XBOX360, 6, 1, 11,
        {DOS64_JOYSTICK_AXIS_X, DOS64_JOYSTICK_AXIS_Y, DOS64_JOYSTICK_AXIS_RX, DOS64_JOYSTICK_AXIS_RY,
         DOS64_JOYSTICK_AXIS_LEFT_TRIGGER, DOS64_JOYSTICK_AXIS_RIGHT_TRIGGER},
        "Test controller"};

    if(index >= (unsigned)gamepads) return -DOS64_E_NO_MORE_FILES;

    *info = xbox;
    return 0;
}

int64_t dos64_joystick_get_state(unsigned index, dos64_joystick_state *state)
{
    if(index >= (unsigned)gamepads) return -DOS64_E_NO_MORE_FILES;

    *state = gamepad;
    return 0;
}

static int joysticks(void)
{
    int             count = -1;
    SDL_JoystickID *ids;

    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    ids = SDL_GetJoysticks(&count);
    CHECK(ids && count == 0);
    SDL_free(ids);

    gamepads = 1;
    SDL_UpdateJoysticks();
    ids = SDL_GetJoysticks(&count);
    CHECK(ids && count == 1 && SDL_IsGamepad(ids[0]));

    SDL_Gamepad *gamepad_opened = SDL_OpenGamepad(ids[0]);

    SDL_free(ids);
    CHECK(gamepad_opened);
    CHECK(strcmp(SDL_GetGamepadName(gamepad_opened), "Test controller") == 0);

    SDL_Joystick *stick = SDL_GetGamepadJoystick(gamepad_opened);

    CHECK(SDL_GetNumJoystickAxes(stick) == 6 && SDL_GetNumJoystickButtons(stick) == 11 &&
          SDL_GetNumJoystickHats(stick) == 1);
    CHECK(SDL_GetJoystickVendor(stick) == 0x045E && SDL_GetJoystickProduct(stick) == 0x028E);

    gamepad.buttons = 1 << 0 | 1 << 7;  // A and Menu.
    gamepad.hats[0] = 2;                // Right.
    gamepad.axes[0] = -32767;
    gamepad.axes[5] = 32767;
    SDL_UpdateGamepads();

    CHECK(SDL_GetGamepadButton(gamepad_opened, SDL_GAMEPAD_BUTTON_SOUTH));
    CHECK(SDL_GetGamepadButton(gamepad_opened, SDL_GAMEPAD_BUTTON_START));
    CHECK(!SDL_GetGamepadButton(gamepad_opened, SDL_GAMEPAD_BUTTON_EAST));
    CHECK(SDL_GetGamepadButton(gamepad_opened, SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    CHECK(SDL_GetGamepadAxis(gamepad_opened, SDL_GAMEPAD_AXIS_LEFTX) == -32767);
    CHECK(SDL_GetGamepadAxis(gamepad_opened, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) == 32767);

    gamepads = 0;
    SDL_UpdateJoysticks();
    ids = SDL_GetJoysticks(&count);
    CHECK(ids && count == 0 && !SDL_GamepadConnected(gamepad_opened));
    SDL_free(ids);

    SDL_CloseGamepad(gamepad_opened);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    puts("sdl3test: gamepad");
    return 0;
}
#else
static int joysticks(void)
{
    return 0;
}
#endif

/** Writes what the keyboard and the mouse do, until Escape, for a scenario that drives them. */
static int input(void)
{
    SDL_Event event;
    bool      done = false;

    CHECK(SDL_Init(SDL_INIT_VIDEO));

    SDL_Window *window = SDL_CreateWindow("sdl3test", 320, 200, 0);

    CHECK(window && SDL_StartTextInput(window));

    SDL_Surface *surface = SDL_GetWindowSurface(window);

    CHECK(surface && SDL_FillSurfaceRect(surface, NULL, SDL_MapSurfaceRGB(surface, 64, 64, 128)));
    CHECK(SDL_UpdateWindowSurface(window));
    puts("sdl3test: ready");
    fflush(stdout);

    while(!done && SDL_WaitEvent(&event))
    {
        switch(event.type)
        {
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                printf("key %s %s %s%s\n", event.key.down ? "down" : "up", SDL_GetScancodeName(event.key.scancode),
                       SDL_GetKeyName(event.key.key), event.key.repeat ? " repeated" : "");
                done = !event.key.down && event.key.key == SDLK_ESCAPE;
                break;
            case SDL_EVENT_TEXT_INPUT:
                printf("text %s\n", event.text.text);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                printf("motion %d %d by %d %d\n", (int)event.motion.x, (int)event.motion.y, (int)event.motion.xrel,
                       (int)event.motion.yrel);
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                printf("button %d %s\n", event.button.button, event.button.down ? "down" : "up");
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                printf("wheel %d\n", (int)event.wheel.y);
                break;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                puts("close");
                break;
            case SDL_EVENT_QUIT:
                puts("quit");
                done = true;
                break;
            default:
                break;
        }

        fflush(stdout);
    }

    SDL_Quit();
    puts("sdl3test: input done");
    return 0;
}

int main(int argc, char *argv[])
{
    if(argc > 1 && strcmp(argv[1], "input") == 0) return input();

    CHECK(SDL_Init(0));

    const int result = threads() || timers() || calendar() || files() || machine() || pictures() || sound() || joysticks();

    SDL_Quit();

    if(!result) puts("sdl3test: ok");

    return result;
}
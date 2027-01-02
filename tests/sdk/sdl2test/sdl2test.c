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
 * @brief SDL 2 on DOS64: its threads, synchronization, clock, files, information about the machine, video, audio and joysticks.
 */
#include <stdio.h>
#include <string.h>

#include <SDL2/SDL.h>
#include <dos64.h>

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
    dos64_video_mode before, now;
    dos64_video_map  screen;
    SDL_DisplayMode  desktop;
    SDL_Rect         left = {0, 0, 160, 200};
    SDL_Event        event;
    int              focused = 0;

    CHECK(dos64_video_get_mode(&before) >= 0);
    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    CHECK(strcmp(SDL_GetCurrentVideoDriver(), "dos64") == 0);
    CHECK(SDL_GetDesktopDisplayMode(0, &desktop) == 0 && desktop.w >= 640 && desktop.h >= 480);
    CHECK(SDL_GetNumDisplayModes(0) > 1);

    SDL_Window *window =
        SDL_CreateWindow("sdl2test", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 320, 200, 0);

    CHECK(window);

    while(SDL_PollEvent(&event))
        if(event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) focused = 1;

    CHECK(focused && SDL_GetKeyboardFocus() == window);

    SDL_Surface *surface = SDL_GetWindowSurface(window);

    CHECK(surface && surface->w == 320 && surface->h == 200);
    CHECK(SDL_FillRect(surface, NULL, SDL_MapRGB(surface->format, 0, 200, 0)) == 0);
    CHECK(SDL_FillRect(surface, &left, SDL_MapRGB(surface->format, 200, 0, 0)) == 0);
    CHECK(SDL_UpdateWindowSurface(window) == 0);

    CHECK(dos64_video_get_mode(&now) >= 0 && now.number == DOS64_VIDEO_NATIVE);
    CHECK(dos64_video_map_screen(&screen) >= 0);
    CHECK(shown(&screen, 1, 1) == 0xC80000 && shown(&screen, 318, 198) == 0x00C800);

    // Full screen at a size of its own, which is scaled as any window's.
    CHECK(SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN) == 0);
    surface = SDL_GetWindowSurface(window);
    CHECK(surface && surface->w == 320 && surface->h == 200);
    SDL_DestroyWindow(window);

    window = SDL_CreateWindow("sdl2test", 0, 0, 320, 200, 0);
    CHECK(window);

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC);

    CHECK(renderer);
    CHECK(SDL_SetRenderDrawColor(renderer, 0, 0, 200, 255) == 0 && SDL_RenderClear(renderer) == 0);
    CHECK(SDL_SetRenderDrawColor(renderer, 200, 200, 0, 255) == 0 && SDL_RenderFillRect(renderer, &left) == 0);
    SDL_RenderPresent(renderer);
    CHECK(shown(&screen, 1, 100) == 0xC8C800 && shown(&screen, 318, 100) == 0x0000C8);

    // Frames are paced at the display's rate, 60 a second here.
    const Uint64 start = SDL_GetTicks64();

    for(int i = 0; i < 12; i++) SDL_RenderPresent(renderer);

    CHECK(SDL_GetTicks64() - start >= 150);

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);

    CHECK(dos64_video_get_mode(&now) >= 0 && now.number == before.number);
    return 0;
}

static int played, recorded;

static void SDLCALL square_wave(void *userdata, Uint8 *data, int length)
{
    Sint16 *samples = (Sint16 *)data;

    (void)userdata;

    for(int i = 0; i < length / 2; i++) samples[i] = (played / 2 + i / 2) % 120 < 60 ? 4000 : -4000;

    played += length / 2;
}

static void SDLCALL record(void *userdata, Uint8 *data, int length)
{
    (void)userdata;
    (void)data;
    recorded += length;
}

/** Half a second of a 400 Hz square wave on the sound card, and of what its input records; nothing without a card. */
static int sound(void)
{
    SDL_AudioSpec wanted, got;

    CHECK(SDL_Init(SDL_INIT_AUDIO) == 0);
    CHECK(strcmp(SDL_GetCurrentAudioDriver(), "dos64") == 0);

    if(SDL_GetNumAudioDevices(0) == 0)
    {
        puts("sdl2test: no sound card");
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return 0;
    }

    SDL_zero(wanted);
    wanted.freq     = 48000;
    wanted.format   = AUDIO_S16SYS;
    wanted.channels = 2;
    wanted.samples  = 1024;
    wanted.callback = square_wave;

    const SDL_AudioDeviceID output = SDL_OpenAudioDevice(NULL, 0, &wanted, &got, 0);

    CHECK(output);
    SDL_PauseAudioDevice(output, 0);

    Uint64 before = SDL_GetTicks64();

    SDL_Delay(500);

    const Uint64 took = SDL_GetTicks64() - before;

    // The card takes samples at its rate: a second's are 96000, and the stream holds two periods more.
    CHECK(took < 1000 && played >= 96000 * 4 / 10 && played <= (int)(96 * took) + 8192);
    SDL_CloseAudioDevice(output);

    if(SDL_GetNumAudioDevices(1) > 0)
    {
        wanted.channels = 1;
        wanted.callback = record;

        const SDL_AudioDeviceID input = SDL_OpenAudioDevice(NULL, 1, &wanted, &got, 0);

        CHECK(input);
        SDL_PauseAudioDevice(input, 0);
        SDL_Delay(500);
        SDL_CloseAudioDevice(input);
        CHECK(recorded >= 48000 * 2 * 3 / 10);
        puts("sdl2test: recorded");
    }

    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    puts("sdl2test: played");
    return 0;
}

#ifdef SDL2TEST_GAMEPAD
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
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    CHECK(SDL_NumJoysticks() == 0);

    gamepads = 1;
    SDL_JoystickUpdate();
    CHECK(SDL_NumJoysticks() == 1 && SDL_IsGameController(0));

    SDL_GameController *controller = SDL_GameControllerOpen(0);

    CHECK(controller);
    CHECK(strcmp(SDL_GameControllerName(controller), "Test controller") == 0);

    SDL_Joystick *stick = SDL_GameControllerGetJoystick(controller);

    CHECK(SDL_JoystickNumAxes(stick) == 6 && SDL_JoystickNumButtons(stick) == 11 && SDL_JoystickNumHats(stick) == 1);
    CHECK(SDL_JoystickGetVendor(stick) == 0x045E && SDL_JoystickGetProduct(stick) == 0x028E);

    gamepad.buttons = 1 << 0 | 1 << 7;  // A and Menu.
    gamepad.hats[0] = 2;                // Right.
    gamepad.axes[0] = -32767;
    gamepad.axes[5] = 32767;
    SDL_GameControllerUpdate();

    CHECK(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_A));
    CHECK(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_START));
    CHECK(!SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_B));
    CHECK(SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT));
    CHECK(SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX) == -32767);
    CHECK(SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) == 32767);

    gamepads = 0;
    SDL_JoystickUpdate();
    CHECK(SDL_NumJoysticks() == 0 && !SDL_GameControllerGetAttached(controller));

    SDL_GameControllerClose(controller);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    puts("sdl2test: gamepad");
    return 0;
}
#else
/** No gamepad is plugged in: SDL's joysticks start, and there is none. */
static int joysticks(void)
{
    CHECK(SDL_Init(SDL_INIT_GAMECONTROLLER) == 0);
    CHECK(SDL_NumJoysticks() >= 0);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    return 0;
}
#endif

/** Logs the events of a window until Escape or a request to end, for a person or a scenario to check. */
static int input(void)
{
    SDL_Event event;
    SDL_bool  done = SDL_FALSE;

    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);

    SDL_Window *window = SDL_CreateWindow("sdl2test", 0, 0, 320, 200, 0);

    CHECK(window);
    CHECK(SDL_FillRect(SDL_GetWindowSurface(window), NULL, 0x404080) == 0 && SDL_UpdateWindowSurface(window) == 0);
    puts("sdl2test: ready");
    fflush(stdout);

    while(!done && SDL_WaitEvent(&event))
    {
        switch(event.type)
        {
            case SDL_KEYDOWN:
            case SDL_KEYUP:
                printf("key %s %s %s%s\n", event.type == SDL_KEYDOWN ? "down" : "up",
                       SDL_GetScancodeName(event.key.keysym.scancode), SDL_GetKeyName(event.key.keysym.sym),
                       event.key.repeat ? " repeated" : "");
                done = event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_ESCAPE;
                break;
            case SDL_TEXTINPUT:
                printf("text %s\n", event.text.text);
                break;
            case SDL_MOUSEMOTION:
                printf("motion %d %d by %d %d\n", event.motion.x, event.motion.y, event.motion.xrel,
                       event.motion.yrel);
                break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
                printf("button %d %s\n", event.button.button, event.type == SDL_MOUSEBUTTONDOWN ? "down" : "up");
                break;
            case SDL_MOUSEWHEEL:
                printf("wheel %d\n", event.wheel.y);
                break;
            case SDL_QUIT:
                puts("quit");
                done = SDL_TRUE;
                break;
            default:
                break;
        }

        fflush(stdout);
    }

    SDL_Quit();
    puts("sdl2test: input done");
    return 0;
}

int main(int argc, char *argv[])
{
    SDL_version version;

    if(argc > 1 && strcmp(argv[1], "input") == 0) return input();

    CHECK(SDL_Init(SDL_INIT_TIMER) == 0);

    SDL_GetVersion(&version);
    CHECK(version.major == SDL_MAJOR_VERSION && version.minor == SDL_MINOR_VERSION);
    CHECK(strcmp(SDL_GetPlatform(), "DOS64") == 0);
    CHECK(SDL_GetCPUCount() >= 1);
    CHECK(SDL_GetSystemRAM() >= 16);

    if(threads() || timers() || files() || pictures() || sound() || joysticks()) return 1;

    SDL_Quit();
    puts("sdl2test: ok");
    return 0;
}
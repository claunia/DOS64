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
 * @file SDL_dos64video.c
 * @brief SDL's video on DOS64: the display itself.
 *
 * DOS64 has no windows: one window at a time, the last shown or raised, is on the screen, scaled with its shape kept.
 * The display keeps the resolution chosen at start-up, so every display mode is a size that is scaled onto it. SDL's
 * software renderer draws, and there is no OpenGL.
 */

#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_DOS64

#include <stdlib.h>

#include <dos64.h>

#include "SDL_dos64video.h"
#include "events/SDL_keyboard_c.h"
#include "events/SDL_mouse_c.h"
#include "events/SDL_windowevents_c.h"

struct SDL_WindowData
{
    SDL_Surface *surface;  // The window's framebuffer.
};

static struct
{
    unsigned        text_mode;  // The mode to give back.
    bool            native;     // The display itself is set.
    dos64_video_map screen;
    SDL_PixelFormat format;     // Of the screen's pixels, and so of a window's framebuffer.
    SDL_Window     *window;     // The window on the screen.
    SDL_Rect        picture;    // Where its framebuffer is shown, scaled with its shape kept.
    int             width, height;  // Of the framebuffer the picture shows.
    int            *columns;    // The framebuffer's column each column of the picture shows.
    Uint32         *line;       // One row of the screen.
} video;

SDL_Window *SDL_DOS64_Window(void)
{
    return video.window;
}

void SDL_DOS64_ScreenSize(int *width, int *height)
{
    *width  = video.screen.width;
    *height = video.screen.height;
}

void SDL_DOS64_ToWindow(int x, int y, int *window_x, int *window_y)
{
    *window_x = x;
    *window_y = y;

    if (video.width && video.picture.w && video.picture.h) {
        const int across = SDL_clamp(x - video.picture.x, 0, video.picture.w - 1);
        const int down   = SDL_clamp(y - video.picture.y, 0, video.picture.h - 1);

        *window_x = (int)((Sint64)across * video.width / video.picture.w);
        *window_y = (int)((Sint64)down * video.height / video.picture.h);
    }
}

void SDL_DOS64_ToScreen(int window_x, int window_y, int *x, int *y)
{
    *x = window_x;
    *y = window_y;

    // The middle of the pixels that show it.
    if (video.width && video.height) {
        *x = video.picture.x + (int)(((Sint64)window_x * 2 + 1) * video.picture.w / (video.width * 2));
        *y = video.picture.y + (int)(((Sint64)window_y * 2 + 1) * video.picture.h / (video.height * 2));
    }
}

static void restore_text(void)
{
    if (video.native) {
        dos64_video_set_mode(video.text_mode, 0);
        video.native = false;
    }
}

static void clear_screen(void)
{
    int y;

    for (y = 0; y < video.screen.height; y++) {
        SDL_memset((Uint8 *)video.screen.address + (size_t)y * video.screen.pitch, 0, (size_t)video.screen.width * 4);
    }

    dos64_video_present(NULL);
}

/* Sets the display itself, once there is something to show on it. */
static bool show_screen(void)
{
    static bool at_exit = false;

    if (video.native) {
        return true;
    }

    if (dos64_video_set_mode(DOS64_VIDEO_NATIVE, 0) < 0) {
        return SDL_SetError("Couldn't set the display's mode");
    }

    video.native = true;
    video.width  = 0;  // The picture is laid out again.

    // Leaving the display's mode takes the screen's mapping away: it is mapped again each time.
    if (dos64_video_map_screen(&video.screen) < 0) {
        restore_text();
        return SDL_SetError("Couldn't map the screen");
    }

    // A program that ends without SDL_Quit() gets its text screen back too.
    if (!at_exit) {
        at_exit = true;
        atexit(restore_text);
    }

    clear_screen();
    return true;
}

/* Fits a framebuffer of @p width by @p height onto the screen. */
static void lay_out(int width, int height)
{
    int x;

    video.width  = width;
    video.height = height;

    if ((Sint64)video.screen.width * height <= (Sint64)video.screen.height * width) {
        video.picture.w = video.screen.width;
        video.picture.h = SDL_max((int)((Sint64)height * video.screen.width / width), 1);
    } else {
        video.picture.h = video.screen.height;
        video.picture.w = SDL_max((int)((Sint64)width * video.screen.height / height), 1);
    }

    video.picture.x = (video.screen.width - video.picture.w) / 2;
    video.picture.y = (video.screen.height - video.picture.h) / 2;

    for (x = 0; x < video.picture.w; x++) {
        video.columns[x] = (int)((Sint64)x * width / video.picture.w);
    }

    clear_screen();
}

/* Draws the cursor, whose top left corner is at @p left and @p top of the window, over the line of row @p row. */
static void draw_cursor(const SDL_Surface *cursor, int left, int top, int row)
{
    const Uint32 *pixels;
    int           x;

    if (row < top || row >= top + cursor->h) {
        return;
    }

    pixels = (const Uint32 *)((const Uint8 *)cursor->pixels + (size_t)(row - top) * cursor->pitch);

    for (x = 0; x < video.picture.w; x++) {
        const int column = video.columns[x] - left;

        if (column >= 0 && column < cursor->w && pixels[column] >> 24) {
            const Uint32 pixel = pixels[column], alpha = pixel >> 24, below = video.line[x];
            const Uint32 red   = (((pixel >> 16) & 0xFF) * alpha +
                                ((below >> video.screen.red_shift) & 0xFF) * (255 - alpha)) / 255;
            const Uint32 green = (((pixel >> 8) & 0xFF) * alpha +
                                  ((below >> video.screen.green_shift) & 0xFF) * (255 - alpha)) / 255;
            const Uint32 blue = ((pixel & 0xFF) * alpha +
                                 ((below >> video.screen.blue_shift) & 0xFF) * (255 - alpha)) / 255;

            video.line[x] = red << video.screen.red_shift | green << video.screen.green_shift |
                            blue << video.screen.blue_shift;
        }
    }
}

/* Shows rows @p top to @p bottom, not included, of the picture. */
static void present(int top, int bottom)
{
    SDL_Surface *surface, *cursor;
    dos64_rect   area;
    int          x, y, source = -1, cursor_x = 0, cursor_y = 0;

    if (!video.window) {
        return;
    }

    surface = video.window->internal->surface;

    if (!surface || !show_screen()) {
        return;
    }

    if (surface->w != video.width || surface->h != video.height) {
        lay_out(surface->w, surface->h);
        top    = 0;
        bottom = video.picture.h;
    }

    top    = SDL_max(top, 0);
    bottom = SDL_min(bottom, video.picture.h);

    if (top >= bottom) {
        return;
    }

    cursor = SDL_DOS64_Cursor(&cursor_x, &cursor_y);

    for (y = top; y < bottom; y++) {
        const int row = (int)((Sint64)y * video.height / video.picture.h);

        if (row != source) {
            const Uint32 *pixels = (const Uint32 *)((const Uint8 *)surface->pixels + (size_t)row * surface->pitch);

            source = row;

            for (x = 0; x < video.picture.w; x++) {
                video.line[x] = pixels[video.columns[x]];
            }

            if (cursor) {
                draw_cursor(cursor, cursor_x, cursor_y, row);
            }
        }

        SDL_memcpy((Uint8 *)video.screen.address + (size_t)(video.picture.y + y) * video.screen.pitch +
                       (size_t)video.picture.x * 4,
                   video.line, (size_t)video.picture.w * 4);
    }

    area.top    = (uint16_t)(video.picture.y + top);
    area.left   = (uint16_t)video.picture.x;
    area.bottom = (uint16_t)(video.picture.y + bottom - 1);
    area.right  = (uint16_t)(video.picture.x + video.picture.w - 1);
    dos64_video_present(&area);
}

void SDL_DOS64_Redraw(int top, int bottom)
{
    if (video.native && video.window && video.height) {
        top = SDL_clamp(top, 0, video.height);
        bottom = SDL_clamp(bottom, 0, video.height);
        present((int)((Sint64)top * video.picture.h / video.height),
                (int)(((Sint64)bottom * video.picture.h + video.height - 1) / video.height));
    }
}

static bool DOS64_VideoInit(SDL_VideoDevice *_this)
{
    // The sizes programs ask of a display, which are scaled onto it: its own resolution does not change.
    static const struct
    {
        int w, h;
    } sizes[] = { { 320, 200 },  { 320, 240 },  { 640, 400 },  { 640, 480 },   { 800, 600 },
                  { 1024, 768 }, { 1280, 720 }, { 1280, 960 }, { 1280, 1024 }, { 1600, 900 } };
    dos64_video_mode  mode;
    SDL_DisplayMode   display_mode;
    SDL_VideoDisplay *display;
    int64_t           refresh;
    size_t            i;

    if (dos64_video_get_mode(&mode) < 0) {
        return SDL_SetError("Couldn't tell the video mode");
    }

    video.text_mode = mode.number;

    // The screen's size and pixels, which only its mapping tells.
    if (dos64_video_set_mode(DOS64_VIDEO_NATIVE, 0) < 0) {
        return SDL_SetError("Couldn't set the display's mode");
    }

    if (dos64_video_map_screen(&video.screen) < 0 || video.screen.bits_per_pixel != 32) {
        dos64_video_set_mode(video.text_mode, 0);
        return SDL_SetError("Couldn't map the screen");
    }

    dos64_video_set_mode(video.text_mode, 0);

    video.format = SDL_GetPixelFormatForMasks(32, 0xFFu << video.screen.red_shift, 0xFFu << video.screen.green_shift,
                                              0xFFu << video.screen.blue_shift, 0);

    if (video.format == SDL_PIXELFORMAT_UNKNOWN) {
        return SDL_SetError("The screen's pixel format is not known to SDL");
    }

    video.columns = (int *)SDL_malloc(sizeof(int) * video.screen.width);
    video.line    = (Uint32 *)SDL_malloc(sizeof(Uint32) * video.screen.width);

    if (!video.columns || !video.line) {
        return false;
    }

    refresh = dos64_video_refresh_rate(NULL);

    SDL_zero(display_mode);
    display_mode.format       = video.format;
    display_mode.w            = video.screen.width;
    display_mode.h            = video.screen.height;
    display_mode.refresh_rate = refresh > 0 ? (float)refresh / 1000.0f : 0.0f;

    display = SDL_GetVideoDisplay(SDL_AddBasicVideoDisplay(&display_mode));

    if (!display) {
        return false;
    }

    SDL_AddFullscreenDisplayMode(display, &display_mode);

    for (i = 0; i < SDL_arraysize(sizes); i++) {
        if (sizes[i].w <= video.screen.width && sizes[i].h <= video.screen.height) {
            display_mode.w = sizes[i].w;
            display_mode.h = sizes[i].h;
            SDL_AddFullscreenDisplayMode(display, &display_mode);
        }
    }

    SDL_DOS64_InitMouse();
    return true;
}

static bool DOS64_SetDisplayMode(SDL_VideoDevice *_this, SDL_VideoDisplay *display, SDL_DisplayMode *mode)
{
    // A window of any size is scaled onto the screen.
    (void)_this;
    (void)display;
    (void)mode;
    return true;
}

static void DOS64_VideoQuit(SDL_VideoDevice *_this)
{
    (void)_this;
    SDL_DOS64_StopInput();
    restore_text();
    SDL_free(video.columns);
    SDL_free(video.line);
    SDL_zero(video);
}

/* Puts @p window on the screen, with the keyboard's and the mouse's attention. */
static void put_on_screen(SDL_Window *window)
{
    SDL_Window *before = video.window;

    video.window = window;

    if (window) {
        SDL_DOS64_StartInput();
        video.width = 0;
        SDL_SetKeyboardFocus(window);
        SDL_SetMouseFocus(window);
        present(0, video.screen.height);
    } else {
        SDL_SetKeyboardFocus(NULL);
        SDL_SetMouseFocus(NULL);

        if (before && video.native) {
            clear_screen();
        }
    }
}

static void DOS64_ShowWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    (void)_this;
    put_on_screen(window);
}

static void DOS64_HideWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    SDL_Window *other;

    if (window != video.window) {
        return;
    }

    for (other = _this->windows; other; other = other->next) {
        if (other != window && !(other->flags & SDL_WINDOW_HIDDEN)) {
            break;
        }
    }

    put_on_screen(other);
}

static bool DOS64_CreateSDLWindow(SDL_VideoDevice *_this, SDL_Window *window, SDL_PropertiesID properties)
{
    (void)_this;
    (void)properties;
    window->internal = (SDL_WindowData *)SDL_calloc(1, sizeof(*window->internal));
    return window->internal != NULL;
}

static void DOS64_DestroyWindow(SDL_VideoDevice *_this, SDL_Window *window)
{
    DOS64_HideWindow(_this, window);
    SDL_free(window->internal);
    window->internal = NULL;
}

/* A window is where and as large as it asks: it is only a picture that is scaled. */
static bool DOS64_SetWindowPosition(SDL_VideoDevice *_this, SDL_Window *window)
{
    (void)_this;
    SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_MOVED, window->pending.x, window->pending.y);
    return true;
}

static void DOS64_SetWindowSize(SDL_VideoDevice *_this, SDL_Window *window)
{
    (void)_this;
    SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_RESIZED, window->pending.w, window->pending.h);
}

static void DOS64_DestroyWindowFramebuffer(SDL_VideoDevice *_this, SDL_Window *window)
{
    (void)_this;

    if (window->internal) {
        SDL_DestroySurface(window->internal->surface);
        window->internal->surface = NULL;
    }
}

static bool DOS64_CreateWindowFramebuffer(SDL_VideoDevice *_this, SDL_Window *window, SDL_PixelFormat *format,
                                          void **pixels, int *pitch)
{
    SDL_Surface *surface;
    int          w, h;

    DOS64_DestroyWindowFramebuffer(_this, window);
    SDL_GetWindowSizeInPixels(window, &w, &h);
    surface = SDL_CreateSurface(w, h, video.format);

    if (!surface) {
        return false;
    }

    window->internal->surface = surface;
    *format                   = video.format;
    *pixels                   = surface->pixels;
    *pitch                    = surface->pitch;
    return true;
}

static bool DOS64_UpdateWindowFramebuffer(SDL_VideoDevice *_this, SDL_Window *window, const SDL_Rect *rects,
                                          int numrects)
{
    int top = 0, bottom = video.screen.height, i;

    (void)_this;

    if (window == video.window) {
        // Only the rows that changed, when the picture is already laid out.
        if (video.width == window->w && video.height == window->h && numrects > 0) {
            int first = video.height, last = 0;

            for (i = 0; i < numrects; i++) {
                first = SDL_min(first, rects[i].y);
                last  = SDL_max(last, rects[i].y + rects[i].h);
            }

            top    = (int)((Sint64)SDL_max(first, 0) * video.picture.h / video.height);
            bottom = (int)(((Sint64)last * video.picture.h + video.height - 1) / video.height);
        }

        present(top, bottom);
    }

    // The other threads run, as they would while a program waited for the display.
    SDL_Delay(0);
    return true;
}

/* The other threads run while a program's loop looks for events. */
static void DOS64_PumpEvents(SDL_VideoDevice *_this)
{
    (void)_this;
    SDL_DOS64_PumpInput();
    SDL_Delay(0);
}

static void DOS64_DeleteDevice(SDL_VideoDevice *device)
{
    SDL_free(device);
}

static SDL_VideoDevice *DOS64_CreateDevice(void)
{
    SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(*device));

    if (!device) {
        return NULL;
    }

    device->VideoInit                = DOS64_VideoInit;
    device->VideoQuit                = DOS64_VideoQuit;
    device->SetDisplayMode           = DOS64_SetDisplayMode;
    device->PumpEvents               = DOS64_PumpEvents;
    device->CreateSDLWindow          = DOS64_CreateSDLWindow;
    device->ShowWindow               = DOS64_ShowWindow;
    device->RaiseWindow              = DOS64_ShowWindow;
    device->HideWindow               = DOS64_HideWindow;
    device->SetWindowPosition        = DOS64_SetWindowPosition;
    device->SetWindowSize            = DOS64_SetWindowSize;
    device->DestroyWindow            = DOS64_DestroyWindow;
    device->CreateWindowFramebuffer  = DOS64_CreateWindowFramebuffer;
    device->UpdateWindowFramebuffer  = DOS64_UpdateWindowFramebuffer;
    device->DestroyWindowFramebuffer = DOS64_DestroyWindowFramebuffer;
    device->free                     = DOS64_DeleteDevice;
    return device;
}

VideoBootStrap DOS64_bootstrap = { "dos64", "SDL DOS64 video driver", DOS64_CreateDevice, NULL, false };

#endif
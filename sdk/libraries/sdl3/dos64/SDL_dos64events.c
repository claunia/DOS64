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
 * @file SDL_dos64events.c
 * @brief SDL's keyboard and mouse on DOS64.
 *
 * The keyboard is read as its presses and releases (dos64_keyboard_keys), which also carry the UTF-8 of what they type.
 * The mouse moves over the screen's pixels, and DOS64 draws no cursor over the display itself: the video driver draws
 * SDL's.
 */
#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_DOS64

#include <stdlib.h>

#include <dos64.h>

#include "SDL_dos64video.h"
#include "events/SDL_events_c.h"
#include "events/SDL_keyboard_c.h"
#include "events/SDL_mouse_c.h"
#include "events/SDL_windowevents_c.h"
#include "events/default_cursor.h"

// The scan codes of set 1 without a prefix.
static const SDL_Scancode plain_keys[] = {
    SDL_SCANCODE_UNKNOWN,     SDL_SCANCODE_ESCAPE,        SDL_SCANCODE_1,             SDL_SCANCODE_2,
    SDL_SCANCODE_3,           SDL_SCANCODE_4,             SDL_SCANCODE_5,             SDL_SCANCODE_6,
    SDL_SCANCODE_7,           SDL_SCANCODE_8,             SDL_SCANCODE_9,             SDL_SCANCODE_0,
    SDL_SCANCODE_MINUS,       SDL_SCANCODE_EQUALS,        SDL_SCANCODE_BACKSPACE,     SDL_SCANCODE_TAB,
    SDL_SCANCODE_Q,           SDL_SCANCODE_W,             SDL_SCANCODE_E,             SDL_SCANCODE_R,
    SDL_SCANCODE_T,           SDL_SCANCODE_Y,             SDL_SCANCODE_U,             SDL_SCANCODE_I,
    SDL_SCANCODE_O,           SDL_SCANCODE_P,             SDL_SCANCODE_LEFTBRACKET,   SDL_SCANCODE_RIGHTBRACKET,
    SDL_SCANCODE_RETURN,      SDL_SCANCODE_LCTRL,         SDL_SCANCODE_A,             SDL_SCANCODE_S,
    SDL_SCANCODE_D,           SDL_SCANCODE_F,             SDL_SCANCODE_G,             SDL_SCANCODE_H,
    SDL_SCANCODE_J,           SDL_SCANCODE_K,             SDL_SCANCODE_L,             SDL_SCANCODE_SEMICOLON,
    SDL_SCANCODE_APOSTROPHE,  SDL_SCANCODE_GRAVE,         SDL_SCANCODE_LSHIFT,        SDL_SCANCODE_BACKSLASH,
    SDL_SCANCODE_Z,           SDL_SCANCODE_X,             SDL_SCANCODE_C,             SDL_SCANCODE_V,
    SDL_SCANCODE_B,           SDL_SCANCODE_N,             SDL_SCANCODE_M,             SDL_SCANCODE_COMMA,
    SDL_SCANCODE_PERIOD,      SDL_SCANCODE_SLASH,         SDL_SCANCODE_RSHIFT,        SDL_SCANCODE_KP_MULTIPLY,
    SDL_SCANCODE_LALT,        SDL_SCANCODE_SPACE,         SDL_SCANCODE_CAPSLOCK,      SDL_SCANCODE_F1,
    SDL_SCANCODE_F2,          SDL_SCANCODE_F3,            SDL_SCANCODE_F4,            SDL_SCANCODE_F5,
    SDL_SCANCODE_F6,          SDL_SCANCODE_F7,            SDL_SCANCODE_F8,            SDL_SCANCODE_F9,
    SDL_SCANCODE_F10,         SDL_SCANCODE_NUMLOCKCLEAR,  SDL_SCANCODE_SCROLLLOCK,    SDL_SCANCODE_KP_7,
    SDL_SCANCODE_KP_8,        SDL_SCANCODE_KP_9,          SDL_SCANCODE_KP_MINUS,      SDL_SCANCODE_KP_4,
    SDL_SCANCODE_KP_5,        SDL_SCANCODE_KP_6,          SDL_SCANCODE_KP_PLUS,       SDL_SCANCODE_KP_1,
    SDL_SCANCODE_KP_2,        SDL_SCANCODE_KP_3,          SDL_SCANCODE_KP_0,          SDL_SCANCODE_KP_PERIOD,
    SDL_SCANCODE_SYSREQ,      SDL_SCANCODE_UNKNOWN,       SDL_SCANCODE_NONUSBACKSLASH, SDL_SCANCODE_F11,
    SDL_SCANCODE_F12,
};

// The scan codes that follow an E0 prefix.
static const struct
{
    Uint8        code;
    SDL_Scancode scancode;
} prefixed_keys[] = {
    { 0x1C, SDL_SCANCODE_KP_ENTER }, { 0x1D, SDL_SCANCODE_RCTRL },       { 0x35, SDL_SCANCODE_KP_DIVIDE },
    { 0x37, SDL_SCANCODE_PRINTSCREEN }, { 0x38, SDL_SCANCODE_RALT },     { 0x46, SDL_SCANCODE_PAUSE },
    { 0x47, SDL_SCANCODE_HOME },     { 0x48, SDL_SCANCODE_UP },          { 0x49, SDL_SCANCODE_PAGEUP },
    { 0x4B, SDL_SCANCODE_LEFT },     { 0x4D, SDL_SCANCODE_RIGHT },       { 0x4F, SDL_SCANCODE_END },
    { 0x50, SDL_SCANCODE_DOWN },     { 0x51, SDL_SCANCODE_PAGEDOWN },    { 0x52, SDL_SCANCODE_INSERT },
    { 0x53, SDL_SCANCODE_DELETE },   { 0x5B, SDL_SCANCODE_LGUI },        { 0x5C, SDL_SCANCODE_RGUI },
    { 0x5D, SDL_SCANCODE_APPLICATION },
};

struct SDL_CursorData
{
    SDL_Surface *image;  // ARGB8888.
    int          hot_x, hot_y;
};

static bool        keyboard_taken = false;
static SDL_Keymap *keymap         = NULL;  // The keys learned of the layout.
static bool   mouse_present  = false;
static SDL_Cursor *shown_cursor  = NULL;
static SDL_Rect   drawn;          // Where the cursor was last drawn, in the window.
static char       typed[8];       // A character's UTF-8 bytes, which come one key event each.
static int        typed_length = 0;

static volatile bool broken = false;  // Ctrl+Break was pressed.
static int64_t       previous_break_handler = 0;

/* DOS64 takes Ctrl+Break for itself and would end the program, leaving the screen as it is: the program is asked to
 * end instead, as SDL's signal handlers ask it elsewhere. */
static int on_break(void)
{
    broken = true;
    return 1;
}

static SDL_Scancode scancode_of(Uint8 key)
{
    const Uint8 code = key & 0x7F;
    size_t      i;

    if (!(key & 0x80)) {
        return code < SDL_arraysize(plain_keys) ? plain_keys[code] : SDL_SCANCODE_UNKNOWN;
    }

    for (i = 0; i < SDL_arraysize(prefixed_keys); i++) {
        if (prefixed_keys[i].code == code) {
            return prefixed_keys[i].scancode;
        }
    }

    return SDL_SCANCODE_UNKNOWN;
}

/* The byte of text a key event gives, 0 for none. */
static Uint8 text_byte(const dos64_key_event *event)
{
    const Uint8 byte = (Uint8)event->word;

    if ((event->flags & DOS64_KEY_EVENT_RELEASED) || byte < 0x20 || byte == 0x7F) {
        return 0;
    }

    // The keys of the middle of the keyboard give E0, which is no character.
    if (!(event->flags & DOS64_KEY_EVENT_CHARACTER) && byte == 0xE0 && (event->word >> 8) > 53 &&
        (event->word >> 8) != 86) {
        return 0;
    }

    return byte;
}

static int utf8_length(Uint8 first)
{
    return first < 0x80 ? 1 : first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 0;
}

/* Adds a byte of UTF-8, and sends the character it completes. */
static void type_byte(Uint8 byte)
{
    if ((byte & 0xC0) != 0x80) {
        typed_length = 0;
    }

    if (typed_length < (int)sizeof(typed) - 1) {
        typed[typed_length++] = (char)byte;
    }

    if (typed_length == utf8_length((Uint8)typed[0])) {
        typed[typed_length] = '\0';
        SDL_SendKeyboardText(typed);
        typed_length = 0;
    }
}

/*
 * DOS64 does not say what its keyboard layout puts on a key, but each key pressed alone types it: SDL's keymap learns
 * it from that, so that the key's code is the layout's, not the US keyboard's.
 */
static void learn_key(SDL_Scancode scancode, const dos64_key_event *events, int count)
{
    Uint8       text[8];
    int         length = 0, i;
    SDL_Keycode key;

    if (events[0].shifts & (DOS64_KEY_RIGHT_SHIFT | DOS64_KEY_LEFT_SHIFT | DOS64_KEY_CTRL | DOS64_KEY_ALT)) {
        return;
    }

    // The keys of the typing area only: the keypad types digits, which are not its keys' codes.
    if (scancode > SDL_SCANCODE_SLASH && scancode != SDL_SCANCODE_NONUSBACKSLASH) {
        return;
    }

    if (scancode >= SDL_SCANCODE_RETURN && scancode <= SDL_SCANCODE_SPACE) {
        return;
    }

    for (i = 0; i < count && length < (int)sizeof(text) - 1; i++) {
        if (i > 0 && !(events[i].flags & DOS64_KEY_EVENT_CHARACTER)) {
            break;
        }

        if (text_byte(&events[i])) {
            text[length++] = text_byte(&events[i]);
        }
    }

    if (length == 0 || utf8_length(text[0]) == 0 || length < utf8_length(text[0])) {
        return;
    }

    // The first character of the UTF-8.
    key = utf8_length(text[0]) == 1 ? text[0] : text[0] & (0x7F >> utf8_length(text[0]));

    for (i = 1; i < utf8_length(text[0]); i++) {
        key = (key << 6) | (text[i] & 0x3F);
    }

    if (key >= 'A' && key <= 'Z') {
        key += 'a' - 'A';  // With Caps Lock.
    }

    SDL_SetKeymapEntry(keymap, scancode, SDL_KMOD_NONE, key);
}

static void key_events(const dos64_key_event *events, int count)
{
    SDL_Window *window = SDL_DOS64_Window();
    int         i;

    for (i = 0; i < count; i++) {
        const dos64_key_event *event = &events[i];
        const Uint8            byte  = text_byte(event);

        if (!(event->flags & DOS64_KEY_EVENT_CHARACTER)) {
            const SDL_Scancode scancode = scancode_of(event->key);
            const bool     pressed  = !(event->flags & DOS64_KEY_EVENT_RELEASED);

            if (pressed) {
                learn_key(scancode, event, count - i);
            }

            if (scancode != SDL_SCANCODE_UNKNOWN) {
                SDL_SendKeyboardKey(0, SDL_GLOBAL_KEYBOARD_ID, event->key, scancode, pressed);
            }

            // Alt+F4 closes the window, as on Windows.
            if (pressed && window && scancode == SDL_SCANCODE_F4 && (event->shifts & DOS64_KEY_ALT)) {
                SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_CLOSE_REQUESTED, 0, 0);
            }
        }

        if (byte) {
            type_byte(byte);
        }
    }
}

void SDL_DOS64_StartInput(void)
{
    int64_t locks;

    if (keyboard_taken) {
        return;
    }

    locks = dos64_keyboard_state(-1);

    if (dos64_keyboard_raw(DOS64_KEYBOARD_MODE_KEYS) < 0) {
        return;
    }

    keyboard_taken = true;

    if (!SDL_GetHintBoolean(SDL_HINT_NO_SIGNAL_HANDLERS, false)) {
        previous_break_handler = dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break);
    }

    typed_length   = 0;
    keymap         = SDL_CreateKeymap(false);
    SDL_SetKeymap(keymap, false);

    if (locks >= 0) {
        SDL_ToggleModState(SDL_KMOD_NUM, (locks & DOS64_KEY_NUM_LOCK) != 0);
        SDL_ToggleModState(SDL_KMOD_CAPS, (locks & DOS64_KEY_CAPS_LOCK) != 0);
    }
}

void SDL_DOS64_StopInput(void)
{
    if (keyboard_taken) {
        dos64_keyboard_raw(DOS64_KEYBOARD_MODE_NORMAL);
        dos64_console_flush();  // What was typed at the program is not for the next one.
        dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)previous_break_handler);
        previous_break_handler = 0;
        SDL_SetKeymap(NULL, false);
        SDL_DestroyKeymap(keymap);
        keymap         = NULL;
        keyboard_taken = false;
    }
}

SDL_Surface *SDL_DOS64_Cursor(int *x, int *y)
{
    const struct SDL_CursorData *cursor;
    SDL_Mouse                     *mouse = SDL_GetMouse();

    SDL_zero(drawn);

    if (!mouse_present || !shown_cursor || mouse->relative_mode) {
        return NULL;
    }

    cursor  = (const struct SDL_CursorData *)shown_cursor->internal;
    drawn.x = (int)mouse->x - cursor->hot_x;
    drawn.y = (int)mouse->y - cursor->hot_y;
    drawn.w = cursor->image->w;
    drawn.h = cursor->image->h;
    *x      = drawn.x;
    *y      = drawn.y;
    return cursor->image;
}

/* Shows the cursor where the mouse is now. */
static void redraw_cursor(void)
{
    const SDL_Rect before = drawn;
    SDL_Surface   *image;
    int            x, y;

    if (before.h) {
        SDL_DOS64_Redraw(before.y, before.y + before.h);
    }

    image = SDL_DOS64_Cursor(&x, &y);

    if (image) {
        SDL_DOS64_Redraw(y, y + image->h);
    }
}

static void mouse_events(void)
{
    static const Uint8 buttons[] = { SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1,
                                     SDL_BUTTON_X2 };
    static int         last_x = -1, last_y = -1;
    SDL_Window        *window = SDL_DOS64_Window();
    dos64_mouse_status status;
    int32_t            mickeys_x = 0, mickeys_y = 0;
    int                i;

    if (!mouse_present || !window || dos64_mouse_get_status(&status) < 0) {
        return;
    }

    dos64_mouse_mickeys(&mickeys_x, &mickeys_y);

    if (SDL_GetMouse()->relative_mode) {
        if (mickeys_x || mickeys_y) {
            SDL_SendMouseMotion(0, window, SDL_GLOBAL_MOUSE_ID, true, (float)mickeys_x, (float)mickeys_y);
        }
    } else if (status.x != last_x || status.y != last_y) {
        int x, y;

        SDL_DOS64_ToWindow(status.x, status.y, &x, &y);
        SDL_SendMouseMotion(0, window, SDL_GLOBAL_MOUSE_ID, false, (float)x, (float)y);
        redraw_cursor();
    }

    last_x = status.x;
    last_y = status.y;

    // Presses and releases are counted, so that a click between two looks at the mouse is not lost.
    for (i = 0; i < 5; i++) {
        const int down = (status.buttons >> i) & 1;
        int       changes = 0, state;

        if (i < 3) {
            dos64_mouse_count count;

            if (dos64_mouse_presses(i, &count) >= 0) {
                changes += count.count;
            }

            if (dos64_mouse_releases(i, &count) >= 0) {
                changes += count.count;
            }
        }

        if (changes == 0) {
            SDL_SendMouseButton(0, window, SDL_GLOBAL_MOUSE_ID, buttons[i], down);
            continue;
        }

        for (state = down ^ (changes & 1); changes > 0; changes--) {
            state ^= 1;
            SDL_SendMouseButton(0, window, SDL_GLOBAL_MOUSE_ID, buttons[i], state);
        }
    }

    // DOS64's wheel counts towards the user, and SDL's away from them.
    if (status.wheel) {
        SDL_SendMouseWheel(0, window, SDL_GLOBAL_MOUSE_ID, 0.0f, (float)-status.wheel, SDL_MOUSEWHEEL_NORMAL);
    }
}

void SDL_DOS64_PumpInput(void)
{
    dos64_key_event events[32];
    int64_t         count;

    if (keyboard_taken) {
        do {
            count = dos64_keyboard_keys(events, SDL_arraysize(events), 0);

            if (count > 0) {
                key_events(events, (int)count);
            }
        } while (count == (int64_t)SDL_arraysize(events));
    }

    mouse_events();

    if (broken) {
        broken = false;
        SDL_SendQuit();
    }
}

static SDL_Cursor *create_cursor(SDL_Surface *surface, int hot_x, int hot_y)
{
    struct SDL_CursorData *data   = (struct SDL_CursorData *)SDL_calloc(1, sizeof(*data));
    SDL_Cursor              *cursor = (SDL_Cursor *)SDL_calloc(1, sizeof(*cursor));

    if (data) {
        data->image = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_ARGB8888);
        data->hot_x = hot_x;
        data->hot_y = hot_y;
    }

    if (!data || !cursor || !data->image) {
        if (data) {
            SDL_DestroySurface(data->image);
        }

        SDL_free(data);
        SDL_free(cursor);
        return NULL;
    }

    cursor->internal = data;
    return cursor;
}

static SDL_Cursor *create_default_cursor(void)
{
    return SDL_CreateCursor(default_cdata, default_cmask, DEFAULT_CWIDTH, DEFAULT_CHEIGHT, DEFAULT_CHOTX,
                            DEFAULT_CHOTY);
}

static bool show_cursor(SDL_Cursor *cursor)
{
    shown_cursor = cursor;
    redraw_cursor();
    return true;
}

static void free_cursor(SDL_Cursor *cursor)
{
    struct SDL_CursorData *data = (struct SDL_CursorData *)cursor->internal;

    if (cursor == shown_cursor) {
        shown_cursor = NULL;
    }

    if (data) {
        SDL_DestroySurface(data->image);
        SDL_free(data);
    }

    SDL_free(cursor);
}

static bool warp_mouse(SDL_Window *window, float x, float y)
{
    int screen_x, screen_y;

    if (window == SDL_DOS64_Window()) {
        SDL_DOS64_ToScreen((int)x, (int)y, &screen_x, &screen_y);
        dos64_mouse_set_position(screen_x, screen_y);
    }

    SDL_SendMouseMotion(0, window, SDL_GLOBAL_MOUSE_ID, false, x, y);
    redraw_cursor();
    return true;
}

static bool set_relative_mouse_mode(bool enabled)
{
    int32_t x, y;

    // What the mouse moved before does not count.
    (void)enabled;
    dos64_mouse_mickeys(&x, &y);
    return mouse_present ? true : SDL_Unsupported();
}

void SDL_DOS64_InitMouse(void)
{
    SDL_Mouse *mouse = SDL_GetMouse();
    int        width, height;

    mouse_present = dos64_mouse_reset() > 0;
    shown_cursor  = NULL;
    SDL_zero(drawn);

    if (mouse_present) {
        SDL_DOS64_ScreenSize(&width, &height);
        dos64_mouse_range_x(0, width - 1);
        dos64_mouse_range_y(0, height - 1);
        dos64_mouse_set_position(width / 2, height / 2);
    }

    mouse->CreateCursor         = create_cursor;
    mouse->ShowCursor           = show_cursor;
    mouse->FreeCursor           = free_cursor;
    mouse->WarpMouse            = warp_mouse;
    mouse->SetRelativeMouseMode = set_relative_mouse_mode;
    SDL_SetDefaultCursor(create_default_cursor());
}

#endif
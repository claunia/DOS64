// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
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
 * @file input.cpp
 * @brief The keyboard and the mouse of the emulated PC are the console's.
 *
 * The VDM puts DOS64's keyboard in raw mode (D089), so keys reach the emulated keyboard controller as presses and
 * releases, which DOSBox turns into scan codes, BIOS key words and its own key repeat; the console's repeated presses
 * are dropped for that. The mouse's movements, in mickeys, and its buttons and wheel are read from DOS64's mouse
 * and given to DOSBox's mouse interfaces: its INT 33h driver, the PS/2 port and the serial mice.
 */

#include "input.h"

#include "hardware/input/keyboard.h"
#include "hardware/input/mouse.h"
#include "hardware/memory.h"
#include "ints/bios.h"

#include <dos64/dos64.h>

#include <cstring>

#include <array>
#include <cstdint>

namespace
{
/** DOSBox's key for each set 1 code, 0x80 added for the keys sent with an E0 prefix. */
constexpr std::array<KBD_KEYS, 256> make_keys()
{
    std::array<KBD_KEYS, 256> k{};

    const KBD_KEYS row[] = {
        KBD_NONE,       KBD_esc,       KBD_1,        KBD_2,      KBD_3,         KBD_4,           KBD_5,
        KBD_6,          KBD_7,         KBD_8,        KBD_9,      KBD_0,         KBD_minus,       KBD_equals,
        KBD_backspace,  KBD_tab,       KBD_q,        KBD_w,      KBD_e,         KBD_r,           KBD_t,
        KBD_y,          KBD_u,         KBD_i,        KBD_o,      KBD_p,         KBD_leftbracket, KBD_rightbracket,
        KBD_enter,      KBD_leftctrl,  KBD_a,        KBD_s,      KBD_d,         KBD_f,           KBD_g,
        KBD_h,          KBD_j,         KBD_k,        KBD_l,      KBD_semicolon, KBD_quote,       KBD_grave,
        KBD_leftshift,  KBD_backslash, KBD_z,        KBD_x,      KBD_c,         KBD_v,           KBD_b,
        KBD_n,          KBD_m,         KBD_comma,    KBD_period, KBD_slash,     KBD_rightshift,  KBD_kpmultiply,
        KBD_leftalt,    KBD_space,     KBD_capslock, KBD_f1,     KBD_f2,        KBD_f3,          KBD_f4,
        KBD_f5,         KBD_f6,        KBD_f7,       KBD_f8,     KBD_f9,        KBD_f10,         KBD_numlock,
        KBD_scrolllock, KBD_kp7,       KBD_kp8,      KBD_kp9,    KBD_kpminus,   KBD_kp4,         KBD_kp5,
        KBD_kp6,        KBD_kpplus,    KBD_kp1,      KBD_kp2,    KBD_kp3,       KBD_kp0,         KBD_kpperiod,
        KBD_printscreen};  // 0x54, Alt+Print Screen (SysRq)

    for(unsigned i = 0; i < sizeof(row) / sizeof(row[0]); i++) k[i] = row[i];

    k[0x56] = KBD_oem102;
    k[0x57] = KBD_f11;
    k[0x58] = KBD_f12;
    k[0x73] = KBD_abnt1;

    k[0x9C] = KBD_kpenter;
    k[0x9D] = KBD_rightctrl;
    k[0xB5] = KBD_kpdivide;
    k[0xB7] = KBD_printscreen;
    k[0xB8] = KBD_rightalt;
    k[0xC5] = KBD_pause;
    k[0xC6] = KBD_pause;  // Ctrl+Pause: DOSBox makes Ctrl+Break of Pause with Ctrl held.
    k[0xC7] = KBD_home;
    k[0xC8] = KBD_up;
    k[0xC9] = KBD_pageup;
    k[0xCB] = KBD_left;
    k[0xCD] = KBD_right;
    k[0xCF] = KBD_end;
    k[0xD0] = KBD_down;
    k[0xD1] = KBD_pagedown;
    k[0xD2] = KBD_insert;
    k[0xD3] = KBD_delete;
    k[0xDB] = KBD_leftgui;
    k[0xDC] = KBD_rightgui;

    return k;
}

constexpr auto keys = make_keys();

std::array<bool, 256> down;  ///< The keys DOSBox was told are down, so repeats are dropped.
bool                  started, have_mouse;
bool                  typeahead;  ///< Keys typed before the VDM took the keyboard may still be waiting.
uint32_t              buttons;    ///< The mouse buttons DOSBox was told are down.

constexpr MouseButtonId button_ids[] = {MouseButtonId::Left, MouseButtonId::Right, MouseButtonId::Middle};

/** True when DOSBox's BIOS has set up its keyboard buffer and it has room for another key. */
bool bios_buffer_room()
{
    const uint16_t start = mem_readw(BIOS_KEYBOARD_BUFFER_START), end = mem_readw(BIOS_KEYBOARD_BUFFER_END);

    if(!start || end <= start) return false;

    uint16_t next = static_cast<uint16_t>(mem_readw(BIOS_KEYBOARD_BUFFER_TAIL) + 2);

    if(next >= end) next = start;

    return next != mem_readw(BIOS_KEYBOARD_BUFFER_HEAD);
}

/**
 * Moves the keys typed while the VDM started, still in DOS64's type-ahead buffer, to the BIOS's, as a DOS program
 * would find them on a PC; the BIOS holds fewer, so the rest follow as it empties.
 */
void move_typeahead()
{
    while(bios_buffer_room())
    {
        const int64_t word = dos64_keyboard_read();

        if(word < 0)
        {
            typeahead = false;
            return;
        }

        BIOS_AddKeyToBuffer(static_cast<uint16_t>(word));
    }
}

/** Gives the keys left in the BIOS's buffer back to DOS64's, for the shell, as they would stay for COMMAND.COM. */
void return_typeahead()
{
    const uint16_t start = mem_readw(BIOS_KEYBOARD_BUFFER_START), end = mem_readw(BIOS_KEYBOARD_BUFFER_END);
    uint16_t       head = mem_readw(BIOS_KEYBOARD_BUFFER_HEAD), tail = mem_readw(BIOS_KEYBOARD_BUFFER_TAIL);

    if(!start || end <= start) return;

    while(head != tail && head >= start && head < end)
    {
        dos64_keyboard_stuff(mem_readw(0x400 + head));
        head = static_cast<uint16_t>(head + 2 >= end ? start : head + 2);
    }

    mem_writew(BIOS_KEYBOARD_BUFFER_HEAD, tail);
}

void poll_keyboard()
{
    uint16_t events[32];
    int64_t  count;

    while((count = dos64_keyboard_events(events, 32)) > 0)
        for(int64_t i = 0; i < count; i++)
        {
            uint8_t code    = static_cast<uint8_t>(events[i]);
            bool    pressed = !(events[i] & DOS64_KEYBOARD_RELEASED);

            if(keys[code] == KBD_NONE || down[code] == pressed) continue;

            down[code] = pressed;
            KEYBOARD_AddKey(keys[code], pressed);
        }
}

void poll_mouse()
{
    int32_t x = 0, y = 0;

    if(dos64_mouse_mickeys(&x, &y) >= 0 && (x || y))
        MOUSE_EventMoved(static_cast<float>(x), static_cast<float>(y), 0, 0);

    // A click quicker than the polling still presses and releases the button.
    for(unsigned b = 0; b < 3; b++)
    {
        dos64_mouse_count presses{}, releases{};
        uint32_t          bit = 1U << b;

        dos64_mouse_presses(static_cast<int>(b), &presses);
        dos64_mouse_releases(static_cast<int>(b), &releases);

        bool now = presses.buttons & bit;
        bool was = buttons & bit;

        if(!was && (presses.count > 0 || now))
        {
            MOUSE_EventButton(button_ids[b], true);
            was = true;
        }
        else if(was && now && releases.count > 0)
        {
            // Released and pressed again since the last poll.
            MOUSE_EventButton(button_ids[b], false);
            MOUSE_EventButton(button_ids[b], true);
        }

        if(was && !now)
        {
            MOUSE_EventButton(button_ids[b], false);
            was = false;
        }

        buttons = was ? buttons | bit : buttons & ~bit;
    }

    dos64_mouse_status status{};

    if(dos64_mouse_get_status(&status) >= 0 && status.wheel) MOUSE_EventWheel(static_cast<float>(status.wheel));
}
}  // namespace

void VDM_MouseSettings(uint16_t sensitivity[3], uint8_t profiles[sizeof(dos64_mouse_profiles)], uint16_t *active)
{
    // DOS64's mouse speed and acceleration profiles, as CONFIG.SYS's MOUSE= set them, for DOSBox's INT 33h driver
    // (DOSBox patch 0031, D272).
    dos64_mouse_sensitivity now{};
    dos64_mouse_profiles    loaded{};

    if(dos64_mouse_get_sensitivity(&now) >= 0)
    {
        sensitivity[0] = static_cast<uint16_t>(now.x);
        sensitivity[1] = static_cast<uint16_t>(now.y);
        sensitivity[2] = static_cast<uint16_t>(now.double_speed);
    }

    const int64_t in_use = dos64_mouse_get_profiles(&loaded);

    if(in_use > 0)
    {
        std::memcpy(profiles, &loaded, sizeof(loaded));
        *active = static_cast<uint16_t>(in_use);
    }
}

void VDM_InputStart()
{
    dos64_keyboard_raw(1);

    // Resetting hides the console's pointer, which DOSBox's own mouse driver replaces.
    have_mouse = dos64_mouse_reset() > 0;
    started    = true;
    typeahead  = true;

    MOUSE_NotifyWindowActive(true);
    MOUSE_NotifyReadyGFX();
}

void VDM_InputPoll()
{
    if(!started) return;

    if(typeahead) move_typeahead();

    poll_keyboard();

    if(have_mouse) poll_mouse();
}

void VDM_ModulesEnding()
{
    if(!started) return;

    started = false;
    dos64_keyboard_raw(0);

    // The keys the program did not read go first, then any still in DOS64's buffer: typed ahead beyond what the
    // BIOS's buffer took, or since raw mode ended.
    uint16_t later[64];
    size_t   count = 0;

    for(int64_t word; count < 64 && (word = dos64_keyboard_read()) >= 0;) later[count++] = static_cast<uint16_t>(word);

    return_typeahead();

    for(size_t i = 0; i < count; i++) dos64_keyboard_stuff(later[i]);
}

void VDM_InputStop()
{
    if(!started) return;

    started = false;
    dos64_keyboard_raw(0);
}
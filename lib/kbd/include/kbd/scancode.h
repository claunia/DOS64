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
 * @file scancode.h
 * @brief Decoding PC keyboard scan codes into key events.
 *
 * Keys are identified by their scan code set 1 make code, with KEY_EXTENDED added for keys sent with an E0 prefix.
 * This matches the scan codes DOS programs see from the BIOS. Pause, which has no make code of its own, is KEY_PAUSE.
 */

#ifndef DOS64_KBD_SCANCODE_H
#define DOS64_KBD_SCANCODE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define KEY_EXTENDED 0x80  ///< Added to the code of keys sent with an E0 prefix.

/// Keys the rest of the system refers to by name.
#define KEY_ESCAPE        0x01
#define KEY_BACKSPACE     0x0E
#define KEY_TAB           0x0F
#define KEY_ENTER         0x1C
#define KEY_LEFT_CTRL     0x1D
#define KEY_LEFT_SHIFT    0x2A
#define KEY_RIGHT_SHIFT   0x36
#define KEY_LEFT_ALT      0x38
#define KEY_SPACE         0x39
#define KEY_CAPS_LOCK     0x3A
#define KEY_F1            0x3B
#define KEY_F10           0x44
#define KEY_NUM_LOCK      0x45
#define KEY_SCROLL_LOCK   0x46
#define KEY_KEYPAD_7      0x47
#define KEY_KEYPAD_8      0x48
#define KEY_KEYPAD_9      0x49
#define KEY_KEYPAD_MINUS  0x4A
#define KEY_KEYPAD_4      0x4B
#define KEY_KEYPAD_5      0x4C
#define KEY_KEYPAD_6      0x4D
#define KEY_KEYPAD_PLUS   0x4E
#define KEY_KEYPAD_1      0x4F
#define KEY_KEYPAD_2      0x50
#define KEY_KEYPAD_3      0x51
#define KEY_KEYPAD_0      0x52
#define KEY_KEYPAD_PERIOD 0x53
#define KEY_SYSRQ         0x54
#define KEY_102ND         0x56
#define KEY_F11           0x57
#define KEY_F12           0x58
#define KEY_HIRAGANA      0x70  ///< Japanese keyboard: Hiragana/Katakana (Romaji with Alt).
#define KEY_RO            0x73  ///< Japanese keyboard: Ro, \ and _; Brazilian ABNT keyboard: / and ?.
#define KEY_HENKAN        0x79  ///< Japanese keyboard: Henkan (convert).
#define KEY_MUHENKAN      0x7B  ///< Japanese keyboard: Muhenkan (do not convert).
#define KEY_YEN           0x7D  ///< Japanese keyboard: Yen and |.
#define KEY_KEYPAD_ABNT   0x7E  ///< Brazilian ABNT keyboard: the keypad's second separator.
#define KEY_KEYPAD_ENTER  (KEY_EXTENDED | 0x1C)
#define KEY_RIGHT_CTRL    (KEY_EXTENDED | 0x1D)
#define KEY_KEYPAD_SLASH  (KEY_EXTENDED | 0x35)
#define KEY_PRINT_SCREEN  (KEY_EXTENDED | 0x37)
#define KEY_RIGHT_ALT     (KEY_EXTENDED | 0x38)
#define KEY_PAUSE         (KEY_EXTENDED | 0x45)  ///< Has no real E0 45 code; Pause sends E1 1D 45.
#define KEY_BREAK         (KEY_EXTENDED | 0x46)  ///< Ctrl+Pause.
#define KEY_HOME          (KEY_EXTENDED | 0x47)
#define KEY_UP            (KEY_EXTENDED | 0x48)
#define KEY_PAGE_UP       (KEY_EXTENDED | 0x49)
#define KEY_LEFT          (KEY_EXTENDED | 0x4B)
#define KEY_RIGHT         (KEY_EXTENDED | 0x4D)
#define KEY_END           (KEY_EXTENDED | 0x4F)
#define KEY_DOWN          (KEY_EXTENDED | 0x50)
#define KEY_PAGE_DOWN     (KEY_EXTENDED | 0x51)
#define KEY_INSERT        (KEY_EXTENDED | 0x52)
#define KEY_DELETE        (KEY_EXTENDED | 0x53)
#define KEY_LEFT_WINDOWS  (KEY_EXTENDED | 0x5B)
#define KEY_RIGHT_WINDOWS (KEY_EXTENDED | 0x5C)
#define KEY_MENU          (KEY_EXTENDED | 0x5D)

    /** A key going down (or repeating) or coming up. */
    typedef struct
    {
        uint8_t key;
        bool    released;
    } kbd_event;

    /** Decoder state; zero it before use. */
    typedef struct
    {
        uint8_t prefix;   ///< 0, 0xE0 or 0xE1
        uint8_t skip;     ///< Bytes of a Pause sequence still to swallow
        bool    release;  ///< Set 2: an F0 prefix was seen
    } kbd_decoder;

    /**
     * Feeds one byte of scan code set 1, as the keyboard controller delivers it with translation enabled.
     * @return true when the byte completed a key event, stored in @p event.
     */
    bool kbd_decode_set1(kbd_decoder *decoder, uint8_t byte, kbd_event *event);

    /** Feeds one byte of scan code set 2, as the keyboard sends it when the controller does not translate. */
    bool kbd_decode_set2(kbd_decoder *decoder, uint8_t byte, kbd_event *event);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KBD_SCANCODE_H
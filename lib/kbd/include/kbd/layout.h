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
 * @file layout.h
 * @brief Translating keys to characters and BIOS key codes.
 *
 * A key press becomes a 16-bit BIOS key word, scan code in the high byte and character in the low byte, as INT 16h
 * function 10h returns them on an enhanced keyboard: 0 in the low byte for keys without a character (function keys,
 * Alt combinations), and 0xE0 for the grey navigation keys. The characters of the typing keys come from a layout,
 * which KEYB replaces; everything else is the same on every layout.
 */

#ifndef DOS64_KBD_LAYOUT_H
#define DOS64_KBD_LAYOUT_H

#include <stdbool.h>
#include <stdint.h>

#include <kbd/scancode.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Shift state, laid out like the BIOS data area bytes at 0x417 (low byte) and 0x418, plus the right-hand modifiers.
#define KBD_RIGHT_SHIFT      0x00000001
#define KBD_LEFT_SHIFT       0x00000002
#define KBD_CTRL             0x00000004  ///< Either Ctrl key.
#define KBD_ALT              0x00000008  ///< Either Alt key.
#define KBD_SCROLL_LOCK      0x00000010
#define KBD_NUM_LOCK         0x00000020
#define KBD_CAPS_LOCK        0x00000040
#define KBD_INSERT           0x00000080
#define KBD_LEFT_CTRL_DOWN   0x00000100
#define KBD_LEFT_ALT_DOWN    0x00000200
#define KBD_SYSRQ_DOWN       0x00000400
#define KBD_PAUSED           0x00000800
#define KBD_SCROLL_LOCK_DOWN 0x00001000
#define KBD_NUM_LOCK_DOWN    0x00002000
#define KBD_CAPS_LOCK_DOWN   0x00004000
#define KBD_INSERT_DOWN      0x00008000
#define KBD_RIGHT_CTRL_DOWN  0x00010000
#define KBD_RIGHT_ALT_DOWN   0x00020000

#define KBD_SHIFT (KBD_LEFT_SHIFT | KBD_RIGHT_SHIFT)

/// Number of key codes a layout describes: every non-extended key up to F12.
#define KBD_LAYOUT_KEYS 0x59

/// kbd_key_chars.flags: Caps Lock works like Shift for this key (letters).
#define KBD_KEY_CAPS 0x01

/// A kbd_key_chars character from KBD_DEAD_KEY up is dead key number (value - KBD_DEAD_KEY) of the layout.
#define KBD_DEAD_KEY 0x100

#define KBD_DEAD_MAX  32   ///< Dead keys a layout may have.
#define KBD_PAIRS_MAX 512  ///< Combinations of dead keys and letters a layout may have.

    /** What a typing key produces: a character in the active code page, a dead key, or 0 for nothing. */
    typedef struct
    {
        uint16_t normal;
        uint16_t shifted;
        uint16_t alt_gr;  ///< With the right Alt key, on layouts that have AltGr.
        uint8_t  flags;
        uint8_t  scan;          ///< The scan code programs see, when it is not the key's own; 0 keeps it.
        uint16_t shift_alt_gr;  ///< With Shift and AltGr.
    } kbd_key_chars;

    /** A dead key: what it gives alone (with Space or a key it does not combine with), and its combinations. */
    typedef struct
    {
        uint8_t  character;
        uint8_t  count;
        uint16_t first;  ///< Index of its first kbd_dead_pair.
    } kbd_dead;

    typedef struct
    {
        uint8_t base;
        uint8_t result;
    } kbd_dead_pair;

    typedef struct
    {
        char          name[9];
        bool          has_alt_gr;  ///< The right Alt key is AltGr rather than Alt.
        kbd_key_chars keys[KBD_LAYOUT_KEYS];
        uint16_t      dead_count;
        uint16_t      pair_count;
        kbd_dead      dead[KBD_DEAD_MAX];
        kbd_dead_pair pairs[KBD_PAIRS_MAX];
    } kbd_layout;

    /** The US layout, built in. */
    extern const kbd_layout kbd_layout_us;

    /**
     * Returns the BIOS key word for pressing @p key with the shift state @p flags, or 0 when the key produces none
     * (modifiers, lock keys, dead keys, and combinations the BIOS ignores).
     */
    uint16_t kbd_translate(const kbd_layout *layout, uint8_t key, uint32_t flags);

    /** The dead key @p key is with the shift state @p flags, or -1 when it is not one. */
    int kbd_dead_key(const kbd_layout *layout, uint8_t key, uint32_t flags);

    /**
     * What dead key @p dead and then the character @p base give together. Returns false when they do not combine; a
     * space gives the dead key's own character.
     */
    bool kbd_compose(const kbd_layout *layout, int dead, uint8_t base, uint8_t *result);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KBD_LAYOUT_H
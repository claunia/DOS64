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
#include <stddef.h>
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

/// The layout's eight user flags, which keys of FreeDOS layouts turn on and off, in the top byte of the shift state.
#define KBD_USER_FLAGS_SHIFT 24
#define KBD_KANA_LOCK        0x80000000  ///< User flag 8, Kana Lock on Japanese layouts.

/**
 * Number of key codes a layout describes: every non-extended key, those beyond F12 included, such as the Japanese
 * keyboard's Hiragana (70h), Henkan (79h) and Muhenkan (7Bh) keys and the Ro (73h) and Yen (7Dh) keys it shares with
 * the Brazilian ABNT keyboard, whose keypad also has a key of its own (7Eh).
 */
#define KBD_LAYOUT_KEYS 0x80

/// kbd_key_chars.flags: Caps Lock works like Shift for this key (letters).
#define KBD_KEY_CAPS 0x01

/// A kbd_key_chars character from KBD_DEAD_KEY up is dead key number (value - KBD_DEAD_KEY) of the layout.
#define KBD_DEAD_KEY 0x100

#define KBD_DEAD_MAX  32   ///< Dead keys a layout may have.
#define KBD_PAIRS_MAX 512  ///< Combinations of dead keys and letters a layout may have.

/// A kbd_key_chars character or plane value from KBD_STRING up is string (value - KBD_STRING) of the layout.
#define KBD_STRING 0x200

/**
 * A plane value from KBD_COMMAND up is a command of FreeDOS's KEYB: KBD_COMMAND_DEFAULT leaves the key to the BIOS's
 * rules, KBD_COMMAND_NOTHING gives nothing, 120 to 123 choose layer 0 to 3 of the layout (FreeDOS's commands choose a
 * submapping, which KEYBOARD.SYS keeps as the layer it became), and 180 to 187 turn user flags 1 to 8 off and 188 to
 * 195 on.
 */
#define KBD_COMMAND         0x400
#define KBD_COMMAND_DEFAULT (KBD_COMMAND + 0)
#define KBD_COMMAND_NOTHING (KBD_COMMAND + 160)
#define KBD_COMMAND_LAYER   120  ///< Command number of layer 0; layer n is KBD_COMMAND_LAYER + n.
#define KBD_LAYERS_MAX      4    ///< Layers (alphabets) a layout may have.

#define KBD_RELEASES_MAX 4  ///< Keys of a layout that do something when they are released.

#define KBD_PLANES_MAX       8    ///< Shift planes a layout may define, besides normal and Shift.
#define KBD_STRINGS_MAX      64   ///< Strings a layout may have.
#define KBD_STRING_CHARS_MAX 256  ///< Bytes of all a layout's strings.

/// kbd_plane conditions: the shift state a plane needs, or must not have.
#define KBD_PLANE_RIGHT_SHIFT 0x0001
#define KBD_PLANE_LEFT_SHIFT  0x0002
#define KBD_PLANE_CTRL        0x0004  ///< Either Ctrl key.
#define KBD_PLANE_ALT         0x0008  ///< Either Alt key, AltGr included.
#define KBD_PLANE_SCROLL_LOCK 0x0010
#define KBD_PLANE_NUM_LOCK    0x0020
#define KBD_PLANE_CAPS_LOCK   0x0040
#define KBD_PLANE_LEFT_CTRL   0x0100
#define KBD_PLANE_LEFT_ALT    0x0200
#define KBD_PLANE_RIGHT_CTRL  0x0400
#define KBD_PLANE_ALT_GR      0x0800  ///< The right Alt key.
#define KBD_PLANE_SHIFT       0x4000  ///< Either Shift key.

#define KBD_PLANE_LOCKS (KBD_PLANE_SCROLL_LOCK | KBD_PLANE_NUM_LOCK | KBD_PLANE_CAPS_LOCK)

    /**
     * A shift plane of a FreeDOS layout: the shift states it is for. The planes are tried in order, and the first
     * that matches gives the key's character, as FreeDOS's KEYB does; a key with only modifiers it does not
     * mention, Shift or nothing pressed uses the normal and shifted characters instead.
     */
    typedef struct
    {
        uint16_t required;   ///< KBD_PLANE_* that must be on.
        uint16_t forbidden;  ///< KBD_PLANE_* that must be off.
        uint8_t  user_required;
        uint8_t  user_forbidden;
    } kbd_plane;

    /**
     * What a typing key produces: a character in the active code page, a dead key, or 0 for nothing. A character 0
     * with a scan code of its own in scans[] gives that scan code alone, as the Japanese keyboard's Henkan key does.
     */
    typedef struct
    {
        uint16_t normal;
        uint16_t shifted;
        uint16_t alt_gr;  ///< With the right Alt key, on layouts that have AltGr.
        uint8_t  flags;
        uint8_t  scan;          ///< The scan code programs see, when it is not the key's own; 0 keeps it.
        uint16_t shift_alt_gr;  ///< With Shift and AltGr.
        uint8_t  scans[4];      ///< The scan code of each of the four characters, when not the key's; 0 for the key's.
    } kbd_key_chars;

    /**
     * What releasing a key does, in the normal and Shift planes and then each plane of the layout: a character, a
     * command or KBD_COMMAND_DEFAULT for nothing, with the scan code (0 for the key's). FreeDOS's Japanese layout
     * turns Kana Lock off when the key that gave the Eisu code is released.
     */
    typedef struct
    {
        uint8_t  key;
        uint8_t  scans[2 + KBD_PLANES_MAX];
        uint16_t values[2 + KBD_PLANES_MAX];
    } kbd_release;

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
        uint8_t       decimal;      ///< What the keypad's decimal key gives with Num Lock; 0 for '.'.
        uint8_t       plane_count;  ///< Planes of planes[] and plane_chars.
        kbd_plane     planes[KBD_PLANES_MAX];
        uint16_t      plane_chars[KBD_LAYOUT_KEYS][KBD_PLANES_MAX];  ///< Characters, dead keys, strings or commands.
        uint8_t       plane_scans[KBD_LAYOUT_KEYS][KBD_PLANES_MAX];  ///< Their scan codes; 0 for the key's.
        uint8_t       release_count;
        kbd_release   releases[KBD_RELEASES_MAX];
        uint16_t      string_count;
        uint16_t      string_first[KBD_STRINGS_MAX + 1];  ///< Where each string starts in string_chars, and the end.
        uint8_t       string_chars[KBD_STRING_CHARS_MAX];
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

    /** The string key @p key types with the shift state @p flags, or -1 when it types none. */
    int kbd_string_key(const kbd_layout *layout, uint8_t key, uint32_t flags);

    /** The bytes of string @p index of a layout; returns their number. */
    size_t kbd_string(const kbd_layout *layout, int index, const uint8_t **chars);

    /**
     * The command @p key gives with the shift state @p flags: from KBD_COMMAND_LAYER for a layer, from 180 to 195 for
     * the user flags, which kbd_user_flags applies; or -1 when it gives none. Modifier keys may give commands too, as
     * Alt and a Shift key choose the alphabet in FreeDOS's layouts.
     */
    int kbd_command_key(const kbd_layout *layout, uint8_t key, uint32_t flags);

    /**
     * Whether the layout gives @p key something of its own with the shift state @p flags, a key word or nothing,
     * rather than leaving it to the BIOS's rules: the Japanese layout makes Caps Lock without Shift the Eisu key.
     */
    bool kbd_layout_takes(const kbd_layout *layout, uint8_t key, uint32_t flags);

    /**
     * What releasing @p key with the shift state @p flags does: returns the key word it gives, or 0, and stores in
     * @p command the command it gives, as kbd_command_key does, or -1.
     */
    uint16_t kbd_release_key(const kbd_layout *layout, uint8_t key, uint32_t flags, int *command);

    /** The shift state @p flags after a user flag command. */
    uint32_t kbd_user_flags(uint32_t flags, int command);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KBD_LAYOUT_H
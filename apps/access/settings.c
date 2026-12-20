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
 * @file settings.c
 * @brief ACCESS's settings file, ACCESS.INI: a section for each aid, with Yes or No for what is on, and numbers for the
 *        speeds and times (milliseconds, pixels a second, minutes, baud).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>

#include "settings.h"

/** A setting of the file: its section, its key, and the field it fills, a flag or a number with its range. */
typedef struct
{
    const char *section;
    const char *key;
    size_t      offset;
    bool        number;
    uint32_t    low, high;
} field;

#define FLAG(section, key, name)           {section, key, offsetof(dos64_access_settings, name), false, 0, 1}
#define NUMBER(section, key, name, lo, hi) {section, key, offsetof(dos64_access_settings, name), true, lo, hi}

static const field fields[] = {
    FLAG("StickyKeys", "On", sticky),
    FLAG("StickyKeys", "SoundOnOff", sticky_sound_on_off),
    FLAG("StickyKeys", "SoundModifier", sticky_sound_modifier),
    FLAG("StickyKeys", "SoundAnyKey", sticky_click),
    FLAG("StickyKeys", "TwoKeysOff", sticky_two_keys_off),
    FLAG("StickyKeys", "Lock", sticky_lock),
    FLAG("MouseKeys", "On", mouse),
    FLAG("MouseKeys", "SoundOnOff", mouse_sound),
    NUMBER("MouseKeys", "MaxSpeed", mouse_speed, 1, 1000),
    NUMBER("MouseKeys", "TimeToMaxSpeed", mouse_ramp, 100, 10000),
    FLAG("ToggleKeys", "On", toggle),
    FLAG("ToggleKeys", "SoundOnOff", toggle_sound_on_off),
    FLAG("KeyboardResponse", "On", response),
    FLAG("KeyboardResponse", "SoundOnEnable", response_sound),
    NUMBER("KeyboardResponse", "RepeatRate", repeat_rate, 0, 10000),
    NUMBER("KeyboardResponse", "RepeatDelay", repeat_delay, 100, 10000),
    NUMBER("KeyboardResponse", "AcceptanceDelay", slow, 0, 10000),
    FLAG("KeyboardResponse", "KeyClick", slow_click),
    NUMBER("KeyboardResponse", "Debounce", bounce, 0, 10000),
    FLAG("SerialKeys", "On", serial),
    NUMBER("SerialKeys", "Port", serial_port, 1, 4),
    NUMBER("SerialKeys", "Baud", serial_baud, 300, 9600),
    FLAG("ShowSounds", "VisualNote", show_note),
    FLAG("ShowSounds", "ScreenFlash", show_flash),
    FLAG("TimeOut", "On", timeout),
    NUMBER("TimeOut", "Minutes", timeout_minutes, 1, 240),
    FLAG("TimeOut", "SoundOff", timeout_sound),
};

/** The fields one or four bytes wide, as dos64_access_settings has them. */
static bool wide(size_t offset) { return offset >= offsetof(dos64_access_settings, mouse_speed); }

static uint32_t get(const dos64_access_settings *s, const field *f)
{
    const uint8_t *at = (const uint8_t *)s + f->offset;
    uint32_t       value;

    if(!wide(f->offset)) return *at;

    memcpy(&value, at, sizeof(value));
    return value;
}

static void put(dos64_access_settings *s, const field *f, uint32_t value)
{
    uint8_t *at = (uint8_t *)s + f->offset;

    if(wide(f->offset))
        memcpy(at, &value, sizeof(value));
    else
        *at = (uint8_t)value;
}

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if((*a | 0x20) != (*b | 0x20)) return false;

    return *a == *b;
}

static bool directive(void *context, const char *section, const char *name, const char *raw, unsigned line)
{
    (void)line;

    dos64_access_settings *s = context;
    char                   value[32];

    snprintf(value, sizeof(value), "%s", raw);
    shell_ini_uncomment(value);

    for(size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
    {
        const field *f = &fields[i];

        if(!same(section, f->section) || !same(name, f->key)) continue;

        if(f->number)
        {
            char         *end;
            unsigned long n = strtoul(value, &end, 10);
            bool          baud =
                strcmp(f->key, "Baud") || n == 300 || n == 600 || n == 1200 || n == 2400 || n == 4800 || n == 9600;

            if(*value && !*end && n >= f->low && n <= f->high && baud) put(s, f, (uint32_t)n);
        }
        else
        {
            bool b;

            if(shell_ini_bool(value, &b)) put(s, f, b);
        }
    }

    return true;
}

void access_ini_read(const char *text, size_t length, dos64_access_settings *s)
{ shell_ini_parse(text, length, directive, s); }

size_t access_ini_write(const dos64_access_settings *s, char *out, size_t size)
{
    size_t      length  = 0;
    const char *section = NULL;
    int         n       = snprintf(out, size, "; ACCESS's settings, which ACCESS /A and /X install.\r\n");

    if(n < 0 || (size_t)n >= size) return 0;

    length = (size_t)n;

    for(size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
    {
        const field *f     = &fields[i];
        uint32_t     value = get(s, f);

        // SlowKeys and BounceKeys are not saved on.
        if(f->offset == offsetof(dos64_access_settings, slow) || f->offset == offsetof(dos64_access_settings, bounce))
            value = 0;

        if(section != f->section)
        {
            n = snprintf(out + length, size - length, "\r\n[%s]\r\n", f->section);

            if(n < 0 || (size_t)n >= size - length) return 0;

            length += (size_t)n;
            section = f->section;
        }

        if(f->number)
            n = snprintf(out + length, size - length, "%s=%u\r\n", f->key, (unsigned)value);
        else
            n = snprintf(out + length, size - length, "%s=%s\r\n", f->key, value ? "Yes" : "No");

        if(n < 0 || (size_t)n >= size - length) return 0;

        length += (size_t)n;
    }

    return length;
}
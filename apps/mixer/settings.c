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
 * @brief MIXER.INI: the system volume, the devices chosen and each card's volumes (D170).
 *
 *     [System]
 *     Volume=100,100
 *     Output=0
 *     Input=0
 *     [Card 0]
 *     Name=Intel HD Audio, codec 1AF4:0022
 *     Master=80,80
 *     Line=60,60
 *
 * A volume is left,right, from 0 to 100, or one number for both. Output and Input name the [Card n] that plays and
 * records; without them, the kernel's choice stays. Cards are numbered from 0, as MIXER's Devices tab, AUDIOTEST and
 * the kernel number the devices. Cards are known by name, as the kernel gives it, and by order among cards of the
 * same name. A card without a Name, or without a [Card n] at all, as in a file written by hand, is device n, counted
 * from 0 in the kernel's order.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>
#include "mixer.h"

const char *const mixer_control_names[MIXER_CONTROLS] = {"Master", "PCM", "Line", "Mic", "CD"};

void mixer_settings_init(mixer_settings *settings)
{
    memset(settings, 0, sizeof(*settings));
    settings->system[0] = settings->system[1] = 100;
    settings->output = settings->input = -1;
}

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return *a == *b;
}

/** "left,right" or "both", each 0 to 100: false when it is neither. */
static bool parse_volume(const char *value, uint8_t volume[2])
{
    char *end;
    long  left = strtol(value, &end, 10), right = left;

    if(end == value) return false;

    while(*end == ' ' || *end == '\t') end++;

    if(*end == ',')
    {
        const char *start = end + 1;

        right = strtol(start, &end, 10);

        if(end == start) return false;
    }

    while(*end == ' ' || *end == '\t') end++;

    if(*end || left < 0 || left > 100 || right < 0 || right > 100) return false;

    volume[0] = (uint8_t)left;
    volume[1] = (uint8_t)right;
    return true;
}

/** A card number from 0, as Output, Input and [Card n] give it, or -1 for none. */
static int parse_card(const char *value)
{
    char *end;
    long  n = strtol(value, &end, 10);

    return end != value && !*end && n >= 0 && n < MIXER_CARDS ? (int)n : -1;
}

static bool directive(void *context, const char *section, const char *name, const char *value, unsigned line)
{
    mixer_settings *s = context;
    char            text[MIXER_NAME + 16];

    (void)line;
    snprintf(text, sizeof(text), "%s", value);

    if(same(section, "System"))
    {
        shell_ini_uncomment(text);

        if(same(name, "Volume"))
            parse_volume(text, s->system);
        else if(same(name, "Output"))
            s->output = parse_card(text);
        else if(same(name, "Input"))
            s->input = parse_card(text);

        return true;
    }

    // [Card n]: n from 0, the cards before it counted even when missing.
    char prefix[6];

    snprintf(prefix, sizeof(prefix), "%s", section);

    if(!same(prefix, "Card ")) return true;

    int card = parse_card(section + 5);

    if(card < 0) return true;

    mixer_card *c = &s->cards[card];

    if((unsigned)card >= s->count) s->count = (unsigned)card + 1;

    // The name keeps all it says, a ; included.
    if(same(name, "Name"))
    {
        snprintf(c->name, sizeof(c->name), "%s", value);
        return true;
    }

    shell_ini_uncomment(text);

    for(int i = 0; i < MIXER_CONTROLS; i++)
        if(same(name, mixer_control_names[i]) && parse_volume(text, c->volume[i])) c->has[i] = true;

    return true;
}

void mixer_settings_parse(const char *text, size_t length, mixer_settings *settings)
{
    mixer_settings_init(settings);
    shell_ini_parse(text, length, directive, settings);
}

size_t mixer_settings_write(const mixer_settings *settings, char *out, size_t size)
{
    size_t used = 0;
    bool   fits = true;

#define PUT(...)                                                                  \
    do                                                                            \
    {                                                                             \
        int n = snprintf(out + used, used < size ? size - used : 0, __VA_ARGS__); \
        if(n < 0 || used + (size_t)n >= size)                                     \
            fits = false;                                                         \
        else                                                                      \
            used += (size_t)n;                                                    \
    } while(0)

    PUT("; MIXER.INI: volumes and devices, which MIXER /LOAD sets.\r\n");
    PUT("[System]\r\nVolume=%u,%u\r\n", settings->system[0], settings->system[1]);

    if(settings->output >= 0) PUT("Output=%d\r\n", settings->output);

    if(settings->input >= 0) PUT("Input=%d\r\n", settings->input);

    for(unsigned i = 0; i < settings->count; i++)
    {
        const mixer_card *c = &settings->cards[i];

        PUT("\r\n[Card %u]\r\n", i);

        if(c->name[0]) PUT("Name=%s\r\n", c->name);

        for(int k = 0; k < MIXER_CONTROLS; k++)
            if(c->has[k]) PUT("%s=%u,%u\r\n", mixer_control_names[k], c->volume[k][0], c->volume[k][1]);
    }

#undef PUT

    return fits ? used : 0;
}

void mixer_settings_match(const mixer_settings *settings, const char *const *names, unsigned count, int *card_of_device)
{
    bool taken[MIXER_CARDS] = {false};

    for(unsigned d = 0; d < count; d++)
    {
        card_of_device[d] = -1;

        for(unsigned c = 0; c < settings->count && card_of_device[d] < 0; c++)
            if(!taken[c] && settings->cards[c].name[0] && same(settings->cards[c].name, names[d]))
            {
                taken[c]          = true;
                card_of_device[d] = (int)c;
            }
    }

    // A card without a name is the device at its place, unless that device has a card of its name.
    for(unsigned d = 0; d < count && d < MIXER_CARDS; d++)
        if(card_of_device[d] < 0 && !settings->cards[d].name[0]) card_of_device[d] = (int)d;
}
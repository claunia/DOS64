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
 * @file hsp.c
 * @brief The Headset profile's audio gateway, what touches no radio (D383).
 */

#include "hsp.h"

static bool same(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

static void answer(hsp_ag *ag, const char *text)
{
    char   out[32];
    size_t n = at_answer(out, sizeof(out), text);

    if(n) ag->ops->send(ag->context, out, n);
}

static void line(void *context, const char *text)
{
    hsp_ag    *ag = context;
    at_command c;
    long       value;

    if(!at_parse(text, &c))
    {
        answer(ag, "ERROR");
        return;
    }

    if(same(c.name, "+CKPD") && c.kind == AT_SET && at_number(c.arguments, 0, &value) && value == 200)
    {
        answer(ag, "OK");
        ag->ops->event(ag->context, HSP_EVENT_BUTTON, 0);
        return;
    }

    bool speaker = same(c.name, "+VGS");

    if((speaker || same(c.name, "+VGM")) && c.kind == AT_SET && at_number(c.arguments, 0, &value) && value >= 0 &&
       value <= HSP_GAIN_MAX)
    {
        answer(ag, "OK");

        if(speaker)
            ag->speaker = (int)value;
        else
            ag->mic = (int)value;

        ag->ops->event(ag->context, speaker ? HSP_EVENT_SPEAKER : HSP_EVENT_MIC, (int)value);
        return;
    }

    answer(ag, "ERROR");
}

void hsp_init(hsp_ag *ag, const hsp_ops *ops, void *context)
{
    at_reader_init(&ag->reader);
    ag->ops     = ops;
    ag->context = context;
    ag->speaker = ag->mic = -1;
}

void hsp_input(hsp_ag *ag, const uint8_t *data, size_t length) { at_feed(&ag->reader, data, length, line, ag); }

void hsp_gain(hsp_ag *ag, bool mic, int gain)
{
    char   out[24];
    int   *have = mic ? &ag->mic : &ag->speaker;
    size_t n;

    if(gain < 0) gain = 0;
    if(gain > HSP_GAIN_MAX) gain = HSP_GAIN_MAX;
    if(*have == gain) return;

    *have = gain;
    n     = at_answer_number(out, sizeof(out), mic ? "+VGM" : "+VGS", gain);

    if(n) ag->ops->send(ag->context, out, n);
}

void hsp_ring(hsp_ag *ag) { answer(ag, "RING"); }

int hsp_gain_of_percent(unsigned percent)
{
    if(percent > 100) percent = 100;

    return (int)((percent * HSP_GAIN_MAX + 50) / 100);
}

unsigned hsp_percent_of_gain(int gain)
{
    if(gain < 0) gain = 0;
    if(gain > HSP_GAIN_MAX) gain = HSP_GAIN_MAX;

    return (unsigned)((gain * 100 + HSP_GAIN_MAX / 2) / HSP_GAIN_MAX);
}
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
 * @file sntp.c
 * @brief SNTP's messages (RFC 4330), and what a server's answer says of the time.
 */

#include "sntp.h"

#include <string.h>

#define EPOCH_1900 2208988800ll  ///< Seconds from 1900 to 1970.
#define ERA        4294967296ll  ///< Seconds of an NTP era, 2^32.

static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;

    for(int i = 0; i < 8; i++) v = v << 8 | p[i];

    return v;
}

static void put64(uint8_t *p, uint64_t v)
{
    for(int i = 7; i >= 0; i--, v >>= 8) p[i] = (uint8_t)v;
}

int64_t sntp_to_unix(uint64_t timestamp)
{
    int64_t seconds = (int64_t)(timestamp >> 32);

    // RFC 4330 3: seconds with their top bit clear are of the era that began in 2036.
    if(!(seconds & 0x80000000ll)) seconds += ERA;

    int64_t fraction = (int64_t)(((timestamp & 0xFFFFFFFFull) * 1000000ull) >> 32);

    return (seconds - EPOCH_1900) * 1000000 + fraction;
}

uint64_t sntp_from_unix(int64_t microseconds)
{
    int64_t seconds = microseconds / 1000000, rest = microseconds % 1000000;

    if(rest < 0)
    {
        rest += 1000000;
        seconds--;
    }

    uint64_t ntp_seconds = (uint64_t)(seconds + EPOCH_1900) & 0xFFFFFFFFull;

    // The fraction rounded up, so that sntp_to_unix(), which rounds down, gives the same microseconds back.
    return ntp_seconds << 32 | ((((uint64_t)rest << 32) + 999999) / 1000000);
}

void sntp_request(uint8_t out[SNTP_MESSAGE], uint64_t transmit)
{
    memset(out, 0, SNTP_MESSAGE);
    out[0] = 0 << 6 | 4 << 3 | 3;  // No leap warning, version 4, client.
    put64(out + 40, transmit);
}

sntp_status sntp_answer(const uint8_t *message, size_t length, uint64_t transmit, int64_t sent_us, int64_t received_us,
                        sntp_result *result)
{
    memset(result, 0, sizeof(*result));

    if(length < SNTP_MESSAGE) return SNTP_SHORT;

    uint8_t leap = message[0] >> 6, version = message[0] >> 3 & 7, mode = message[0] & 7;

    if(mode != 4 || version < 3 || version > 4) return SNTP_NOT_SERVER;

    // A forged answer, or one to an earlier request that came late, does not give back what this one sent.
    if(get64(message + 24) != transmit) return SNTP_NOT_OURS;

    result->stratum = message[1];

    if(!message[1])
    {
        memcpy(result->kiss, message + 12, 4);

        for(int i = 0; i < 4; i++)
            if(result->kiss[i] < ' ' || result->kiss[i] > '~') result->kiss[i] = '?';

        return SNTP_KISS;
    }

    if(leap == 3 || message[1] > 15) return SNTP_UNSYNCHRONIZED;

    uint64_t received = get64(message + 32), sent = get64(message + 40);

    if(!sent) return SNTP_NO_TIME;

    int64_t t2 = sntp_to_unix(received), t3 = sntp_to_unix(sent);
    int64_t held = t3 - t2 > 0 ? t3 - t2 : 0, round_trip = received_us - sent_us;

    result->delay_us  = round_trip - held > 0 ? round_trip - held : 0;
    result->server_us = t3 + result->delay_us / 2;

    return SNTP_OK;
}

const char *sntp_status_text(sntp_status status)
{
    switch(status)
    {
        case SNTP_OK:
            return "the time";
        case SNTP_SHORT:
            return "a message too short";
        case SNTP_NOT_SERVER:
            return "no server's answer";
        case SNTP_NOT_OURS:
            return "an answer to another request";
        case SNTP_UNSYNCHRONIZED:
            return "that its own clock is not set";
        case SNTP_KISS:
            return "to go away";
        case SNTP_NO_TIME:
            return "no time";
    }

    return "something unknown";
}
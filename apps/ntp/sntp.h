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
 * @file sntp.h
 * @brief SNTP's messages (RFC 4330, NTPv4's client side), and what a server's answer says of the time.
 *
 * Times are microseconds since 1970-01-01 00:00 UTC. Nothing here calls DOS64, so it is unit tested on the host.
 */

#ifndef NTP_SNTP_H
#define NTP_SNTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SNTP_MESSAGE 48  ///< Bytes of a message without extensions or a key.
#define SNTP_PORT    123

    typedef enum
    {
        SNTP_OK,
        SNTP_SHORT,           ///< Fewer than 48 bytes.
        SNTP_NOT_SERVER,      ///< Not a server's answer (mode 4), or a version other than 3 or 4.
        SNTP_NOT_OURS,        ///< Its originate timestamp is not what the request sent: a late or forged answer.
        SNTP_UNSYNCHRONIZED,  ///< The server's own clock is not set (leap indicator 3, stratum past 15).
        SNTP_KISS,            ///< Stratum 0: the server says to go away, its code in the result's kiss.
        SNTP_NO_TIME          ///< Its transmit timestamp is 0.
    } sntp_status;

    typedef struct
    {
        int64_t server_us;  ///< The server's time when the answer arrived (t4), its half of the round trip added.
        int64_t delay_us;   ///< The round trip, less the time the server held the request.
        uint8_t stratum;
        char    kiss[5];  ///< A stratum 0 answer's code, such as "RATE" or "DENY".
    } sntp_result;

    /** An NTP timestamp (seconds since 1900 in the high half, the fraction in the low) as microseconds since 1970. */
    int64_t sntp_to_unix(uint64_t timestamp);

    /** Microseconds since 1970 as an NTP timestamp. */
    uint64_t sntp_from_unix(int64_t microseconds);

    /** Writes a client's request into @p out, its transmit timestamp @p transmit, which the answer must give back. */
    void sntp_request(uint8_t out[SNTP_MESSAGE], uint64_t transmit);

    /**
     * Reads an answer to the request whose transmit timestamp was @p transmit, sent when the local monotonic clock
     * said @p sent_us and received when it said @p received_us.
     */
    sntp_status sntp_answer(const uint8_t *message, size_t length, uint64_t transmit, int64_t sent_us,
                            int64_t received_us, sntp_result *result);

    /** A status in words, for messages. */
    const char *sntp_status_text(sntp_status status);

#ifdef __cplusplus
}
#endif

#endif
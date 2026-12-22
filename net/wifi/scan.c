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
 * @file scan.c
 * @brief The 802.11 layer's scan: the device's channels one after the other, a dwell on each (D290).
 *
 * On an active channel the layer sends a broadcast probe request as the dwell starts, WIFI_DWELL_ACTIVE ms; on a
 * passive one, those the device marks so, it listens for WIFI_DWELL_PASS ms, longer than a beacon interval, and sends
 * a probe request only once a beacon there showed that a network may be answered on it. At 6 GHz, every channel is
 * passive but the 15 preferred scanning channels (IEEE 802.11ax-2021 26.17.2.3.3), so that a probe request goes
 * elsewhere only to a network a beacon, a FILS Discovery frame or a neighbour report told of. The steps take the time
 * as an argument, so the host's unit tests go through a scan without a clock.
 *
 * A device that scans itself (D345) is given the channels in two batches, 2.4 and 5 GHz's, then 6 GHz's with the
 * access points the table has there, which neighbour reports heard in the first may have added.
 */

#include <base/string.h>
#include <net/wifi.h>

void wifi_scan_start(wifi_scan *scan, unsigned count)
{
    base_memset(scan, 0, sizeof(*scan));
    scan->running = true;
    scan->index   = -1;
    scan->count   = count > WIFI_CHANNELS_MAX ? WIFI_CHANNELS_MAX : count;
}

wifi_scan_action wifi_scan_step(wifi_scan *scan, const wifi_channel *channels, const bool *active_channel, uint64_t now)
{
    if(!scan->running) return WIFI_SCAN_WAIT;

    if(scan->index >= 0 && !scan->tuned) return WIFI_SCAN_WAIT;

    if(scan->index >= 0 && now < scan->until)
    {
        // A beacon heard on a passive channel: the network there may be asked.
        if(!scan->probe && !scan->probed && scan->beacon_heard)
        {
            scan->probed = true;
            return WIFI_SCAN_PROBE;
        }

        return WIFI_SCAN_WAIT;
    }

    if(++scan->index >= (int)scan->count)
    {
        scan->running = false;
        return WIFI_SCAN_DONE;
    }

    const wifi_channel *c = &channels[scan->index];

    scan->probe        = !wifi_scan_passive(c) || (active_channel && active_channel[scan->index]);
    scan->probed       = scan->probe;
    scan->beacon_heard = false;
    scan->tuned        = false;
    return WIFI_SCAN_TUNE;
}

void wifi_scan_tuned(wifi_scan *scan, uint64_t now)
{
    scan->tuned     = true;
    scan->until     = now + (scan->probe ? WIFI_DWELL_ACTIVE : WIFI_DWELL_PASS);
    scan->frames    = 0;
    scan->beacons   = 0;
    scan->responses = 0;
}

bool wifi_scan_passive(const wifi_channel *c)
{ return (c->flags & WIFI_CHANNEL_PASSIVE) || (wifi_band(c->mhz) == WIFI_BAND_6GHZ && !wifi_psc(c->mhz)); }

void wifi_scan_heard(wifi_scan *scan, const wifi_channel *channels, bool beacon, unsigned mhz)
{
    if(!scan->running || scan->index < 0 || !scan->tuned) return;

    scan->frames++;

    if(!beacon) return;

    scan->beacons++;

    if(mhz == channels[scan->index].mhz) scan->beacon_heard = true;
}

unsigned wifi_scan_batch(const wifi_channel *channels, unsigned count, bool six, wifi_channel *out)
{
    unsigned n = 0;

    for(unsigned k = 0; k < count; k++)
        if((wifi_band(channels[k].mhz) == WIFI_BAND_6GHZ) == six) out[n++] = channels[k];

    return n;
}

/** Whether network @p b is the one named @p ssid: by its SSID, or by the short SSID a report gave. */
static bool named(const wifi_bss *b, const uint8_t *ssid, uint8_t ssid_length)
{
    if(!ssid_length) return false;

    if(b->ssid_length) return b->ssid_length == ssid_length && base_memcmp(b->ssid, ssid, ssid_length) == 0;

    return b->short_ssid && b->short_ssid == wifi_short_ssid(ssid, ssid_length);
}

unsigned wifi_scan_reported(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length, wifi_reported *out,
                            unsigned max)
{
    unsigned n = 0;

    for(int pass = 0; pass < 2; pass++)
        for(unsigned k = 0; k < table->count && n < max; k++)
        {
            const wifi_bss *b = &table->entries[k];

            if(wifi_band(b->mhz) != WIFI_BAND_6GHZ || named(b, ssid, ssid_length) != (pass == 0)) continue;

            wifi_reported *r = &out[n++];

            base_memset(r, 0, sizeof(*r));
            base_memcpy(r->bssid, b->bssid, 6);
            r->mhz = b->mhz;

            if(b->ssid_length)
                r->short_ssid = wifi_short_ssid(b->ssid, b->ssid_length);
            else
                r->short_ssid = b->short_ssid;

            if(r->short_ssid) r->flags = WIFI_REPORTED_SHORT_SSID;
        }

    return n;
}
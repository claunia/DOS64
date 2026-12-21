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
 * @file bss.c
 * @brief The 802.11 layer's networks heard: one entry for each access point, kept fresh and aged out.
 */

#include <base/string.h>
#include <net/wifi.h>

int wifi_bss_add(wifi_bss_table *table, const wifi_beacon *beacon, uint8_t heard_on, int8_t signal, uint64_t now)
{
    uint8_t   channel = beacon->channel ? beacon->channel : heard_on;
    wifi_bss *bss     = NULL;
    int       index   = WIFI_BSS_KNOWN;

    for(unsigned i = 0; i < table->count && !bss; i++)
        if(!base_memcmp(table->entries[i].bssid, beacon->bssid, 6)) bss = &table->entries[i];

    if(!bss)
    {
        if(table->count < WIFI_BSS_MAX)
            index = (int)table->count++;
        else
        {
            // Full: the network heard longest ago makes room.
            index = 0;

            for(unsigned i = 1; i < table->count; i++)
                if(table->entries[i].last < table->entries[index].last) index = (int)i;
        }

        bss = &table->entries[index];
        base_memset(bss, 0, sizeof(*bss));
        base_memcpy(bss->bssid, beacon->bssid, 6);
        bss->signal = DOS64_WIFI_NO_SIGNAL;
    }

    // Heard beside its channel, its signal is weaker than on it.
    if(channel == heard_on || bss->signal == DOS64_WIFI_NO_SIGNAL) bss->signal = signal;

    bss->heard++;
    bss->last         = now;
    bss->channel      = channel;
    bss->interval     = beacon->interval;
    bss->capabilities = beacon->capabilities;
    bss->security     = beacon->security;
    bss->wmm          = beacon->wmm;

    base_memcpy(bss->edca, beacon->edca, sizeof(bss->edca));

    // 802.11n's elements, which the association and the driver need: a probe response has no TIM, its DTIM stays.
    if(beacon->ht_cap) base_memcpy(bss->ht_cap, beacon->ht_cap, WIFI_HT_CAP);

    bss->ht          = beacon->ht_cap != NULL;
    bss->ht_op_valid = beacon->ht_op != NULL;

    if(beacon->ht_op) base_memcpy(bss->ht_op, beacon->ht_op, WIFI_HT_OP);

    // And 802.11ac's, for a wider channel.
    if(beacon->vht_cap) base_memcpy(bss->vht_cap, beacon->vht_cap, WIFI_VHT_CAP);

    bss->vht          = beacon->vht_cap != NULL;
    bss->vht_op_valid = beacon->vht_op != NULL;

    if(beacon->vht_op) base_memcpy(bss->vht_op, beacon->vht_op, WIFI_VHT_OP);

    if(beacon->dtim_period) bss->dtim_period = beacon->dtim_period;

    // Its beacons tell whether it hides its name; it keeps the name a probe response gave it.
    if(!beacon->probe_response) bss->hidden = beacon->hidden;

    if(!beacon->hidden)
    {
        base_memcpy(bss->ssid, beacon->ssid, beacon->ssid_length);
        bss->ssid_length = beacon->ssid_length;
    }

    // Its RSN element, which the 4-way handshake's third message must repeat.
    if(beacon->rsn && beacon->rsn_length <= WIFI_RSN_MAX)
    {
        base_memcpy(bss->rsn, beacon->rsn, beacon->rsn_length);
        bss->rsn_length = beacon->rsn_length;
    }
    else
        bss->rsn_length = 0;

    // And its RSN Extension element, likewise: it tells whether SAE takes hash-to-element.
    if(beacon->rsnx && beacon->rsnx_length <= WIFI_RSNX_MAX)
    {
        base_memcpy(bss->rsnx, beacon->rsnx, beacon->rsnx_length);
        bss->rsnx_length = beacon->rsnx_length;
    }
    else
        bss->rsnx_length = 0;

    if(beacon->rate_count)
    {
        base_memcpy(bss->rates, beacon->rates, beacon->rate_count);
        bss->rate_count = beacon->rate_count;
    }

    return index;
}

unsigned wifi_bss_expire(wifi_bss_table *table, uint64_t now, uint64_t age)
{
    unsigned kept = 0, gone = 0;

    for(unsigned i = 0; i < table->count; i++)
    {
        if(now - table->entries[i].last > age)
        {
            gone++;
            continue;
        }

        if(kept != i) table->entries[kept] = table->entries[i];

        kept++;
    }

    table->count = kept;
    return gone;
}

bool wifi_bss_on_channel(const wifi_bss_table *table, uint8_t channel)
{
    for(unsigned i = 0; i < table->count; i++)
        if(table->entries[i].channel == channel) return true;

    return false;
}

int wifi_bss_compare(const wifi_bss *a, const wifi_bss *b)
{
    if(a->signal != b->signal) return a->signal > b->signal ? -1 : 1;

    return base_memcmp(a->bssid, b->bssid, 6);
}

uint8_t wifi_bss_max_rate(const wifi_bss *bss)
{
    uint8_t best = 0;

    for(unsigned i = 0; i < bss->rate_count; i++)
        if((bss->rates[i] & 0x7F) > best) best = bss->rates[i] & 0x7F;

    return best;
}

int wifi_bss_find(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *bssid)
{
    int found = -1;

    for(unsigned i = 0; i < table->count; i++)
    {
        const wifi_bss *b = &table->entries[i];

        if(b->ssid_length != ssid_length || base_memcmp(b->ssid, ssid, ssid_length)) continue;

        if(bssid && base_memcmp(b->bssid, bssid, 6)) continue;

        if(found < 0 || wifi_bss_compare(b, &table->entries[found]) < 0) found = (int)i;
    }

    return found;
}
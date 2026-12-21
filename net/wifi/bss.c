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

void wifi_bss_table_init(wifi_bss_table *table, wifi_bss *entries, unsigned capacity)
{
    base_memset(table, 0, sizeof(*table));
    table->entries  = entries;
    table->capacity = entries ? capacity : 0;
}

/** Whether a network was not heard for WIFI_BSS_AGE before @p now: one wifi_bss_expire() is to forget. */
static bool stale(const wifi_bss *bss, uint64_t now) { return now >= bss->last && now - bss->last > WIFI_BSS_AGE; }

/**
 * The entry of a new access point of @p signal, heard at @p now: a free one, or in a full table one not heard for
 * WIFI_BSS_AGE, which is to be forgotten, else the weakest's, the one heard longest ago of those as weak, when the new
 * one is stronger or neither has a signal told. Its index, or WIFI_BSS_FULL.
 */
static int new_entry(wifi_bss_table *table, const uint8_t bssid[6], int8_t signal, uint64_t now)
{
    int index;

    if(table->count < table->capacity)
        index = (int)table->count++;
    else
    {
        if(!table->capacity) return WIFI_BSS_FULL;

        index = 0;

        for(unsigned i = 1; i < table->count; i++)
        {
            const wifi_bss *b = &table->entries[i], *worst = &table->entries[index];

            if(stale(worst, now)) break;

            if(stale(b, now) || b->signal < worst->signal || (b->signal == worst->signal && b->last < worst->last))
                index = (int)i;
        }

        const wifi_bss *worst = &table->entries[index];

        if(!stale(worst, now))
        {
            table->full++;

            if(signal < worst->signal || (signal == worst->signal && signal != DOS64_WIFI_NO_SIGNAL))
                return WIFI_BSS_FULL;
        }
    }

    wifi_bss *bss = &table->entries[index];

    base_memset(bss, 0, sizeof(*bss));
    base_memcpy(bss->bssid, bssid, 6);
    bss->signal = DOS64_WIFI_NO_SIGNAL;
    return index;
}

int wifi_bss_add(wifi_bss_table *table, const wifi_beacon *beacon, unsigned heard_mhz, int8_t signal, uint64_t now)
{
    unsigned  mhz   = wifi_beacon_mhz(beacon, heard_mhz);
    wifi_bss *bss   = NULL;
    int       index = WIFI_BSS_KNOWN;

    for(unsigned i = 0; i < table->count && !bss; i++)
        if(!base_memcmp(table->entries[i].bssid, beacon->bssid, 6)) bss = &table->entries[i];

    // One only reported until now is new to whoever lists the networks heard.
    if(bss && bss->reported)
    {
        index         = (int)(bss - table->entries);
        bss->reported = false;
        bss->signal   = DOS64_WIFI_NO_SIGNAL;
    }

    if(!bss)
    {
        index = new_entry(table, beacon->bssid, signal, now);

        if(index < 0) return index;

        bss = &table->entries[index];
    }

    // Heard beside its channel, its signal is weaker than on it.
    if(mhz == heard_mhz || bss->signal == DOS64_WIFI_NO_SIGNAL) bss->signal = signal;

    bss->heard++;
    bss->last         = now;
    bss->mhz          = (uint16_t)mhz;
    bss->channel      = (uint8_t)wifi_channel_of(mhz);
    bss->interval     = beacon->interval;
    bss->capabilities = beacon->capabilities;
    bss->security     = beacon->security;
    bss->wmm          = beacon->wmm;

    base_memcpy(bss->edca, beacon->edca, sizeof(bss->edca));

    // 802.11n's elements, which the association and the driver need: a probe response has no TIM, its DTIM stays.
    if(beacon->ht_cap) base_memcpy(bss->ht_cap, beacon->ht_cap, WIFI_HT_CAP);

    // The ERP element's protection, as the network tells it now.
    bss->erp_valid = beacon->erp_valid;
    bss->erp       = beacon->erp;

    bss->ht          = beacon->ht_cap != NULL;
    bss->ht_op_valid = beacon->ht_op != NULL;

    if(beacon->ht_op) base_memcpy(bss->ht_op, beacon->ht_op, WIFI_HT_OP);

    // And 802.11ac's, for a wider channel.
    if(beacon->vht_cap) base_memcpy(bss->vht_cap, beacon->vht_cap, WIFI_VHT_CAP);

    bss->vht          = beacon->vht_cap != NULL;
    bss->vht_op_valid = beacon->vht_op != NULL;

    if(beacon->vht_op) base_memcpy(bss->vht_op, beacon->vht_op, WIFI_VHT_OP);

    if(beacon->dtim_period) bss->dtim_period = beacon->dtim_period;

    // 802.11ax's: its HE capabilities and operation, and at 6 GHz its HE 6 GHz Band Capabilities.
    wifi_he he;

    if(beacon->he_cap && wifi_he_parse(beacon->he_cap, beacon->he_cap_length, &he))
    {
        he.band_6ghz = beacon->he_6ghz;
        bss->he_cap  = he;
        bss->he      = true;
    }
    else
        bss->he = false;

    bss->he_op_length = beacon->he_op && beacon->he_op_length <= WIFI_HE_OP_MAX ? beacon->he_op_length : 0;

    if(bss->he_op_length) base_memcpy(bss->he_op, beacon->he_op, bss->he_op_length);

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

int wifi_bss_add_reported(wifi_bss_table *table, const wifi_neighbor *ap, const wifi_bss *reporter, uint64_t now)
{
    if(!ap->bssid_valid || wifi_band(ap->mhz) != WIFI_BAND_6GHZ) return -2;

    for(unsigned i = 0; i < table->count; i++)
    {
        wifi_bss *b = &table->entries[i];

        if(base_memcmp(b->bssid, ap->bssid, 6)) continue;

        // Heard itself: what it beacons is better than what is said of it. Reported again: kept a minute more.
        if(b->reported) b->last = now;

        return WIFI_BSS_KNOWN;
    }

    int index = new_entry(table, ap->bssid, DOS64_WIFI_NO_SIGNAL, now);

    if(index < 0) return index;

    wifi_bss *b = &table->entries[index];

    b->reported   = true;
    b->last       = now;
    b->mhz        = ap->mhz;
    b->channel    = (uint8_t)wifi_channel_of(ap->mhz);
    b->short_ssid = ap->short_ssid_valid ? ap->short_ssid : 0;
    b->interval   = 100;

    // Its name is the reporter's when said to be, or when its Short SSID is the reporter's name's.
    bool same = (ap->params_valid && (ap->params & WIFI_RNR_SAME_SSID)) ||
                (ap->short_ssid_valid && reporter->ssid_length &&
                 ap->short_ssid == wifi_short_ssid(reporter->ssid, reporter->ssid_length));

    if(same && reporter->ssid_length)
    {
        base_memcpy(b->ssid, reporter->ssid, reporter->ssid_length);
        b->ssid_length = reporter->ssid_length;
        b->security    = reporter->security;
    }
    else
        b->hidden = true;

    return index;
}

bool wifi_bss_on_channel(const wifi_bss_table *table, unsigned mhz)
{
    for(unsigned i = 0; i < table->count; i++)
        if(table->entries[i].mhz == mhz) return true;

    return false;
}

bool wifi_6ghz_security(const wifi_bss *bss, const char **why)
{
    const char *reason = NULL;
    wifi_rsn    rsn;

    if(!(bss->security & DOS64_WIFI_SECURITY_RSN) || !bss->rsn_length ||
       !wifi_rsn_parse(bss->rsn, bss->rsn_length, &rsn))
        reason = "6 GHz takes WPA3 or OWE alone, and it has neither WPA2 nor WPA3 (OWE is not supported)";
    else if(!(rsn.akms & WIFI_AKM_SAE))
        reason = "6 GHz takes WPA3 alone, and it does not offer SAE";
    else if(!(rsn.capabilities & WIFI_RSN_CAPABILITY_MFPR))
        reason = "6 GHz requires protected management frames, and it does not require them";
    else
    {
        bool h2e = bss->rsnx_length >= 3 && (bss->rsnx[2] & WIFI_RSNX_H2E);

        for(unsigned i = 0; i < bss->rate_count && !h2e; i++)
            if(bss->rates[i] == (WIFI_RATE_BASIC | 123)) h2e = true;

        if(!h2e) reason = "6 GHz takes SAE's hash-to-element alone, and it does not offer it";
    }

    if(why) *why = reason;

    return reason == NULL;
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

int wifi_bss_find_join(const wifi_bss_table *table, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *bssid,
                       bool sae)
{
    int best = -1, heard = -1, reported = -1;

    for(unsigned i = 0; i < table->count; i++)
    {
        const wifi_bss *b = &table->entries[i];

        if(b->ssid_length != ssid_length || base_memcmp(b->ssid, ssid, ssid_length)) continue;

        if(bssid && base_memcmp(b->bssid, bssid, 6)) continue;

        if(b->reported)
        {
            if(reported < 0) reported = (int)i;

            continue;
        }

        if(heard < 0 || wifi_bss_compare(b, &table->entries[heard]) < 0) heard = (int)i;

        // 6 GHz first, heard well enough, of a security it allows.
        if(sae && wifi_band(b->mhz) == WIFI_BAND_6GHZ && b->signal != DOS64_WIFI_NO_SIGNAL &&
           b->signal >= WIFI_6GHZ_PREFERRED && wifi_6ghz_security(b, NULL) &&
           (best < 0 || wifi_bss_compare(b, &table->entries[best]) < 0))
            best = (int)i;
    }

    return best >= 0 ? best : heard >= 0 ? heard : reported;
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
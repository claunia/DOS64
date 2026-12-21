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
 * @file keys.c
 * @brief The 802.11 layer's keys in a device that does CCMP itself (D291, D298): offering the station's keys to its
 * set_key, taking them out with its delete_key, and holding the stack's frames while a new pairwise key waits.
 *
 * A device that takes a key encrypts and decrypts the data frames of that key; management frames stay the station's
 * to protect and check (sta.c), and so does a key the device refuses. The station's key slots are the pairwise key,
 * slot 0, then the group keys by their ID. The kernel's side, wifi.c, calls these at its tick; the host's unit tests
 * call them with a device of their own.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <net/wifi.h>

#define SLOTS 5  ///< The pairwise key and the four group keys.

/** The station's key of slot @p slot. */
static wifi_sta_key *key_slot(wifi_sta *s, unsigned slot) { return slot == 0 ? &s->pairwise : &s->group[slot - 1]; }

/** The key of slot @p slot as the device takes it, without its bytes. */
static void device_key(const wifi_sta *s, unsigned slot, const wifi_sta_key *k, dos64_wifi_key *key)
{
    base_memset(key, 0, sizeof(*key));
    key->cipher = DOS64_WIFI_CIPHER_CCMP;
    key->index  = slot == 0 ? k->index : (uint8_t)(slot - 1);
    key->group  = slot != 0;
    key->length = WIFI_TK_LENGTH;

    if(slot == 0)
        base_memcpy(key->peer, s->bssid, 6);
    else
        base_memset(key->peer, 0xFF, 6);
}

static void say(wifi_sta *s, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void say(wifi_sta *s, const char *format, ...)
{
    char    line[160];
    va_list arguments;

    if(!s->ops.log) return;

    va_start(arguments, format);
    base_vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    s->ops.log(s->ops.context, line);
}

bool wifi_keys_install(wifi_sta *sta, struct dos64_wifi_device *device, const volatile unsigned *generation)
{
    if(!device->set_key) return true;

    unsigned expected = *generation;

    for(unsigned slot = 0; slot < SLOTS; slot++)
    {
        wifi_sta_key *k = key_slot(sta, slot);

        if(!k->valid || k->offered) continue;

        dos64_wifi_key key;

        k->offered = true;
        device_key(sta, slot, k, &key);
        base_memcpy(key.key, k->tk, WIFI_TK_LENGTH);

        int r = device->set_key(device->context, &key);

        base_memset(&key, 0, sizeof(key));

        if(*generation != expected) return false;

        // The station may have let the key go meanwhile.
        k->hardware = r == 0 && k->valid;

        if(r == 0)
            say(sta, "%s key %u: installed in the device, which does the CCMP of its data frames",
                slot ? "group" : "pairwise", k->index);
        else
            say(sta, "%s key %u: the device takes it not (error %d): CCMP in software", slot ? "group" : "pairwise",
                k->index, -r);
    }

    return true;
}

bool wifi_keys_delete(wifi_sta *sta, struct dos64_wifi_device *device, const volatile unsigned *generation)
{
    if(!device->delete_key) return true;

    unsigned expected = *generation;

    // Every slot: the station forgot which keys it had as the connection ended.
    for(unsigned slot = 0; slot < SLOTS; slot++)
    {
        wifi_sta_key  *k = key_slot(sta, slot);
        dos64_wifi_key key;

        device_key(sta, slot, k, &key);
        device->delete_key(device->context, &key);

        if(*generation != expected) return false;

        k->hardware = false;
        k->offered  = false;
    }

    return true;
}

bool wifi_keys_waiting(const wifi_sta *sta, const struct dos64_wifi_device *device)
{ return device->set_key && sta->pairwise.valid && !sta->pairwise.offered; }
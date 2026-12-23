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
 * @file reconnect.c
 * @brief How paired devices come back by themselves (D376): which devices are listened for and answered, and when a
 * device is tried again.
 */

#include <base/string.h>

#include "hci.h"
#include "reconnect.h"

static bool ours(const bt_bond *b, const uint8_t controller[6]) { return !base_memcmp(b->controller, controller, 6); }

uint8_t bt_reconnect_scan_enable(const bt_bond *bonds, int count, const uint8_t controller[6])
{
    for(int i = 0; i < count; i++)
        if(ours(&bonds[i], controller) && (bonds[i].keys & BT_BOND_LINK_KEY)) return BT_SCAN_PAGE;

    return BT_SCAN_NONE;
}

bool bt_reconnect_accept(const bt_bond *bonds, int count, const uint8_t controller[6], const uint8_t address[6])
{
    for(int i = 0; i < count; i++)
        if(ours(&bonds[i], controller) && (bonds[i].keys & BT_BOND_LINK_KEY) &&
           !base_memcmp(bonds[i].address, address, 6))
            return true;

    return false;
}

bool bt_reconnect_le_wanted(const bt_bond *bonds, int count, const uint8_t controller[6])
{
    for(int i = 0; i < count; i++)
        if(ours(&bonds[i], controller) && (bonds[i].keys & BT_BOND_LTK)) return true;

    return false;
}

int bt_reconnect_advertiser(const bt_bond *bonds, int count, const uint8_t controller[6], const uint8_t address[6],
                            bool random)
{
    for(int i = 0; i < count; i++)
    {
        const bt_bond *b = &bonds[i];

        if(!ours(b, controller) || !(b->keys & BT_BOND_LTK)) continue;

        // Its own address, of the same kind, or its identity address.
        if(!base_memcmp(b->address, address, 6) && b->random == random) return i;

        if((b->keys & BT_BOND_IDENTITY) && !base_memcmp(b->identity, address, 6) && b->identity_random == random)
            return i;
    }

    if(!random || !bt_address_resolvable(address)) return -1;

    int i = bt_keys_resolve(bonds, count, controller, address);

    return i >= 0 && (bonds[i].keys & BT_BOND_LTK) ? i : -1;
}

uint8_t bt_reconnect_role(bool role_switch, int other_links)
{ return role_switch && other_links > 0 ? HCI_ROLE_CENTRAL : HCI_ROLE_PERIPHERAL; }

bool bt_retry_allowed(const bt_retry *r, uint64_t now) { return now >= r->not_before; }

void bt_retry_failed(bt_retry *r, uint64_t now)
{
    uint64_t wait = BT_RETRY_FIRST_MS;

    for(uint8_t i = 0; i < r->failures && wait < BT_RETRY_MAX_MS; i++) wait *= 2;

    if(wait > BT_RETRY_MAX_MS) wait = BT_RETRY_MAX_MS;

    if(r->failures < 255) r->failures++;

    r->not_before = now + wait;
}

void bt_retry_reset(bt_retry *r) { *r = (bt_retry){0}; }
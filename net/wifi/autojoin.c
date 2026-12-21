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
 * @file autojoin.c
 * @brief The networks NET.CFG saves for a Wi-Fi adapter, and which of them it joins (D296).
 *
 * The saved networks are tried in NET.CFG's order, which is the user's: the first heard is joined, and the strongest
 * access point of its name, as any join does. A network not heard is not tried, and one tried is not tried again in
 * the same round.
 */

#include <net/autojoin.h>

unsigned wifi_autojoin_networks(const netcfg *config, const char *driver, unsigned number, wificfg_network *networks,
                                unsigned max)
{
    int      section = netcfg_find_wifi(config, driver, number);
    unsigned count   = 0;

    if(section < 0) return 0;

    for(unsigned k = 0; k < config->wifi_count; k++)
    {
        if(config->wifi[k].section != (uint8_t)section) continue;

        if(count < max) networks[count] = config->wifi[k].network;

        count++;
    }

    return count;
}

int wifi_autojoin_choose(const wificfg_network *networks, unsigned count, uint32_t tried, const wifi_bss_table *table)
{
    for(unsigned k = 0; k < count && k < 32; k++)
    {
        if(tried & (1u << k)) continue;

        if(wifi_bss_find(table, networks[k].ssid, networks[k].ssid_length, NULL) >= 0) return (int)k;
    }

    return -1;
}
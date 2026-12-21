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
 * @file autojoin.h
 * @brief The networks NET.CFG saves for a Wi-Fi adapter, and which of them it joins (D296): what the 802.11 layer
 * decides, without a device, so that the host's tests check it.
 */

#ifndef DOS64_NET_AUTOJOIN_H
#define DOS64_NET_AUTOJOIN_H

#include <stdint.h>

#include <net/netcfg.h>
#include <net/wifi.h>
#include <wificfg/wificfg.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * The networks the @p number th Wi-Fi adapter of @p driver, from 1, joins, in NET.CFG's order: those of the Wi-Fi
     * section whose Bind names it, or else of the first without Bind. The first @p max go into @p networks; how many.
     */
    unsigned wifi_autojoin_networks(const netcfg *config, const char *driver, unsigned number,
                                    wificfg_network *networks, unsigned max);

    /**
     * The network to join next, of @p count saved: the first, in NET.CFG's order, that is not in @p tried, a bit for
     * each, and of which @p table has an access point. Its index, or -1 when none is left.
     */
    int wifi_autojoin_choose(const wificfg_network *networks, unsigned count, uint32_t tried,
                             const wifi_bss_table *table);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_AUTOJOIN_H
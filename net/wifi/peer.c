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
 * @file peer.c
 * @brief The 802.11 layer's side of ABI 15's growth for 802.11n (D297): what a device does of 802.11n and QoS, the
 * access point it is told of once associated, and the rate data goes at.
 *
 * A driver built before the growth has a smaller dos64_wifi_device: its flags, HT capabilities, set_peer and get_rate
 * are read only when its size takes them in, and are otherwise as if 0, so that it keeps joining at the layer's legacy
 * rates without QoS.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <net/wifi.h>

#include "core/log.h"
#include "wifi/wifi.h"

/** Whether the driver's dos64_wifi_device, of its own size, has @p field. */
#define HAS(d, field) ((d)->size >= offsetof(dos64_wifi_device, field) + sizeof((d)->field))

int (*wifi_device_set_peer(const dos64_wifi_device *device))(void *, const dos64_wifi_peer *)
{ return HAS(device, set_peer) ? device->set_peer : NULL; }

void wifi_device_caps(const dos64_wifi_device *device, wifi_sta *sta)
{
    uint32_t flags = HAS(device, flags) ? device->flags : 0;
    bool     ht    = HAS(device, ht) && (flags & DOS64_WIFI_DEVICE_QOS) && device->ht.mcs[0];
    uint8_t  element[WIFI_HT_CAP];

    if(ht) wifi_ht_capabilities(element, device->ht.capabilities, device->ht.ampdu, device->ht.mcs);

    wifi_sta_device(sta, flags & (WIFI_DEVICE_RATE_CONTROL | WIFI_DEVICE_QOS), ht ? element : NULL);

    klog("wifi", "%s: %s; QoS %s; data rates chosen by %s%s%s", device->name,
         !HAS(device, flags) ? "a driver of ABI 15 before 802.11n: legacy rates"
         : ht                ? "802.11n"
                             : "no 802.11n",
         flags & DOS64_WIFI_DEVICE_QOS ? "yes" : "no",
         flags & DOS64_WIFI_DEVICE_RATE_CONTROL ? "the device" : "the layer",
         HAS(device, set_peer) && device->set_peer ? ", told of the access point" : "",
         HAS(device, get_rate) && device->get_rate ? ", telling its rate" : "");

    if(ht)
    {
        const uint8_t *m = device->ht.mcs;

        klog("wifi", "%s: HT capabilities %04X, A-MPDU parameters %02X, MCS %02X %02X %02X %02X, TX MCS set %02X",
             device->name, device->ht.capabilities, device->ht.ampdu, m[0], m[1], m[2], m[3], m[12]);
    }
}

void wifi_peer_fill(const wifi_sta *s, dos64_wifi_peer *peer)
{
    base_memset(peer, 0, sizeof(*peer));
    peer->size = sizeof(*peer);
    base_memcpy(peer->bssid, s->bssid, 6);
    peer->aid          = s->aid;
    peer->capabilities = s->capabilities;
    peer->interval     = s->interval;
    peer->dtim_period  = s->dtim_period;
    peer->channel      = s->channel;
    peer->rate_count   = s->rate_count < 16 ? s->rate_count : 16;
    base_memcpy(peer->rates, s->rates, peer->rate_count);

    if(s->ht)
    {
        peer->flags |= DOS64_WIFI_PEER_HT | (s->ht_40mhz ? DOS64_WIFI_PEER_40MHZ : 0);
        peer->ht.capabilities = (uint16_t)(s->ap_ht_cap[0] | s->ap_ht_cap[1] << 8);
        peer->ht.ampdu        = s->ap_ht_cap[2];
        base_memcpy(peer->ht.mcs, s->ap_ht_cap + 3, 16);
        base_memcpy(peer->ht_operation, s->ap_ht_op, WIFI_HT_OP);
    }

    if(s->qos) peer->flags |= DOS64_WIFI_PEER_QOS;

    for(unsigned ac = 0; ac < WIFI_ACS; ac++)
        peer->edca[ac] = (dos64_wifi_edca){
            s->edca[ac].aifsn, s->edca[ac].ecw_min, s->edca[ac].ecw_max, s->edca[ac].acm, s->edca[ac].txop, {0, 0}
        };
}

void wifi_peer_log(const dos64_wifi_device *device, const dos64_wifi_peer *peer, int result)
{
    if(!peer)
    {
        klog("wifi", "%s: the device is told the access point is gone%s", device->name,
             result < 0 ? ": it failed" : "");
        return;
    }

    klog("wifi",
         "%s: the device is told of the access point: AID %u, %u rates, DTIM period %u%s%s%s, HT capabilities %04X, "
         "MCS %02X %02X, HT operation %02X %02X %02X: %s (%d)",
         device->name, peer->aid, peer->rate_count, peer->dtim_period, peer->flags & DOS64_WIFI_PEER_HT ? ", HT" : "",
         peer->flags & DOS64_WIFI_PEER_QOS ? ", QoS" : "",
         peer->flags & DOS64_WIFI_PEER_40MHZ ? ", 40 MHz allowed" : "", peer->ht.capabilities, peer->ht.mcs[0],
         peer->ht.mcs[1], peer->ht_operation[0], peer->ht_operation[1], peer->ht_operation[2],
         result < 0 ? "failed" : "done", result);
}

unsigned wifi_device_data_rate(const dos64_wifi_device *device, const wifi_sta *s)
{ return HAS(device, flags) && (device->flags & DOS64_WIFI_DEVICE_RATE_CONTROL) ? 0 : s->data_rate; }

bool wifi_device_rate(const dos64_wifi_device *device, dos64_wifi_rate *rate)
{
    base_memset(rate, 0, sizeof(*rate));

    return HAS(device, get_rate) && device->get_rate && device->get_rate(device->context, rate) == 0 && rate->kbps;
}

void wifi_peer_state(const dos64_wifi_device *device, const wifi_sta *s, dos64_wifi_state *state)
{
    dos64_wifi_rate rate;

    state->link = (uint8_t)((s->ht ? DOS64_WIFI_LINK_HT : 0) | (s->qos ? DOS64_WIFI_LINK_QOS : 0));

    if(s->state == DOS64_WIFI_STATE_CONNECTED && wifi_device_rate(device, &rate))
    {
        state->rate_kbps = rate.kbps;
        state->mcs       = rate.mcs;
        state->link |= DOS64_WIFI_LINK_DEVICE_RATE |
                       (rate.flags & DOS64_WIFI_RATE_SHORT_GI ? DOS64_WIFI_LINK_SHORT_GI : 0) |
                       (rate.flags & DOS64_WIFI_RATE_40MHZ ? DOS64_WIFI_LINK_40MHZ : 0);
    }
    else
    {
        state->rate_kbps = s->data_rate * 500u;
        state->mcs       = DOS64_WIFI_NO_MCS;
    }

    state->rate = (uint8_t)(state->rate_kbps / 500 > 255 ? 255 : state->rate_kbps / 500);
}

void wifi_peer_log_counts(const dos64_wifi_device *device, const wifi_sta *s)
{
    if(!s->ht && !s->qos) return;

    dos64_wifi_rate rate;
    char            text[48];

    if(wifi_device_rate(device, &rate))
        base_snprintf(text, sizeof(text), "%u.%u Mbit/s, the device's%s", rate.kbps / 1000, rate.kbps % 1000 / 100,
                      rate.mcs != DOS64_WIFI_NO_MCS ? "" : ", legacy");
    else
        base_snprintf(text, sizeof(text), "%u%s Mbit/s, the layer's", s->data_rate / 2, s->data_rate & 1 ? ".5" : "");

    if(rate.mcs != DOS64_WIFI_NO_MCS && rate.kbps)
        klog("wifi", "%s: %s%s, rate %s, MCS %u%s; A-MSDUs received %llu, Block Ack sessions declined %llu",
             device->name, s->ht ? "802.11n" : "legacy", s->qos ? " with QoS" : "", text, rate.mcs,
             rate.flags & DOS64_WIFI_RATE_SHORT_GI ? ", short guard interval" : "", (unsigned long long)s->amsdu_rx,
             (unsigned long long)s->addba_declined);
    else
        klog("wifi", "%s: %s%s, rate %s; A-MSDUs received %llu, Block Ack sessions declined %llu", device->name,
             s->ht ? "802.11n" : "legacy", s->qos ? " with QoS" : "", text, (unsigned long long)s->amsdu_rx,
             (unsigned long long)s->addba_declined);
}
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
 * @brief The 802.11 layer's side of ABI 15's growth for 802.11n (D297), wider channels and 802.11ac (D304): what a
 * device does of 802.11n, QoS, wider channels and 802.11ac, the access point it is told of once associated, and the
 * rate data goes at.
 *
 * A driver built before the growth has a smaller dos64_wifi_device: its flags, HT capabilities, set_peer, get_rate and
 * wide are read only when its size takes them in, and are otherwise as if 0, so that it keeps joining at the layer's
 * legacy rates without QoS, or on 20 MHz without 802.11ac.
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

int (*wifi_device_update_peer(const dos64_wifi_device *device))(void *, const dos64_wifi_peer *)
{ return HAS(device, update_peer) ? device->update_peer : NULL; }

int (*wifi_device_scan(const dos64_wifi_device *device))(void *, const dos64_wifi_scan *)
{ return HAS(device, scan_status) && device->scan_status ? device->scan : NULL; }

int (*wifi_device_scan_status(const dos64_wifi_device *device))(void *)
{ return HAS(device, scan_status) && device->scan ? device->scan_status : NULL; }

void wifi_device_caps(const dos64_wifi_device *device, wifi_sta *sta)
{
    uint32_t flags = HAS(device, flags) ? device->flags : 0;
    bool     ht    = HAS(device, ht) && (flags & DOS64_WIFI_DEVICE_QOS) && device->ht.mcs[0];
    uint8_t  element[WIFI_HT_CAP];

    if(ht) wifi_ht_capabilities(element, device->ht.capabilities, device->ht.ampdu, device->ht.mcs);

    // Block Ack sessions (D309) are an HT device's.
    uint32_t ampdu =
        ht ? flags & (DOS64_WIFI_DEVICE_AMPDU_RX | DOS64_WIFI_DEVICE_REORDER | DOS64_WIFI_DEVICE_AMPDU_TX) : 0;

    if(!(ampdu & DOS64_WIFI_DEVICE_AMPDU_RX)) ampdu &= ~(uint32_t)DOS64_WIFI_DEVICE_REORDER;

    wifi_sta_device(sta, (flags & (WIFI_DEVICE_RATE_CONTROL | WIFI_DEVICE_QOS | WIFI_DEVICE_MGMT_DECRYPT)) | ampdu,
                    ht ? element : NULL);

    // 802.11ax's HE capabilities, of a device of QoS (D306).
    bool    he = HAS(device, he) && (flags & DOS64_WIFI_DEVICE_HE) && (flags & DOS64_WIFI_DEVICE_QOS);
    wifi_he caps;

    if(he)
    {
        base_memcpy(caps.mac, device->he.mac, 6);
        base_memcpy(caps.phy, device->he.phy, 11);
        base_memcpy(caps.mcs, device->he.mcs, sizeof(caps.mcs));
        caps.band_6ghz = device->he.band_6ghz;
    }

    wifi_sta_device_he(sta, he ? &caps : NULL);

    klog("wifi", "%s: %s; QoS %s; data rates chosen by %s%s%s", device->name,
         !HAS(device, flags) ? "a driver of ABI 15 before 802.11n: legacy rates"
         : ht                ? "802.11n"
                             : "no 802.11n",
         flags & DOS64_WIFI_DEVICE_QOS ? "yes" : "no",
         flags & DOS64_WIFI_DEVICE_RATE_CONTROL ? "the device" : "the layer",
         HAS(device, set_peer) && device->set_peer ? ", told of the access point" : "",
         HAS(device, get_rate) && device->get_rate ? ", telling its rate" : "");

    if(ht)
        klog("wifi", "%s: A-MPDUs: %s; %s", device->name,
             !(ampdu & DOS64_WIFI_DEVICE_AMPDU_RX) ? "not received, the access point's Block Ack sessions declined"
             : ampdu & DOS64_WIFI_DEVICE_REORDER   ? "received, their frames put in order by the device"
                                                   : "received, their frames put in order by the layer",
             ampdu & DOS64_WIFI_DEVICE_AMPDU_TX ? "sent, in the sessions the layer asks for" : "not sent");

    if(ht)
    {
        const uint8_t *m = device->ht.mcs;

        klog("wifi", "%s: HT capabilities %04X, A-MPDU parameters %02X, MCS %02X %02X %02X %02X, TX MCS set %02X",
             device->name, device->ht.capabilities, device->ht.ampdu, m[0], m[1], m[2], m[3], m[12]);
    }

    // Wider channels need HT; 802.11ac needs them and 80 MHz, and a VHT-MCS of one stream at least.
    const dos64_wifi_vht *v      = HAS(device, wide) ? &device->wide.vht : NULL;
    uint8_t               widths = ht && HAS(device, wide) ? device->wide.widths : 0;
    bool                  vht    = v && (widths & DOS64_WIFI_WIDTH_80) && (v->rx_mcs & 3) != 3 && v->rx_mcs;
    uint8_t               vht_cap[WIFI_VHT_CAP];

    if(vht) wifi_vht_capabilities(vht_cap, v->capabilities, v->rx_mcs, v->rx_highest, v->tx_mcs, v->tx_highest);

    wifi_sta_device_wide(sta, widths, vht ? vht_cap : NULL);

    if(widths || vht)
        klog("wifi", "%s: channels of 20%s%s MHz; 802.11ac %s", device->name,
             widths & DOS64_WIFI_WIDTH_40 ? ", 40" : "", widths & DOS64_WIFI_WIDTH_80 ? ", 80" : "",
             vht ? "yes" : "no");

    if(vht)
        klog("wifi", "%s: VHT capabilities %08X, RX MCS map %04X, TX MCS map %04X, highest %u Mbit/s", device->name,
             v->capabilities, v->rx_mcs, v->tx_mcs, v->rx_highest);
    if(he)
    {
        const uint8_t *p = caps.phy;

        klog("wifi",
             "%s: 802.11ax: HE PHY capabilities %02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X (widths:%s%s%s%s), "
             "HE-MCS RX %04X TX %04X, at 160 MHz RX %04X TX %04X; 6 GHz band capabilities %04X",
             device->name, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], p[10], " 20 MHz",
             p[0] & DOS64_WIFI_HE_PHY0_40MHZ_24GHZ ? ", 40 at 2.4 GHz" : "",
             p[0] & DOS64_WIFI_HE_PHY0_80MHZ ? ", 40 and 80 at 5 and 6 GHz" : "",
             p[0] & DOS64_WIFI_HE_PHY0_160MHZ ? ", 160" : "", caps.mcs[0], caps.mcs[1], caps.mcs[2], caps.mcs[3],
             caps.band_6ghz);
    }
    else
        klog("wifi", "%s: no 802.11ax%s", device->name, !HAS(device, he) ? ": a driver of ABI 15 before 802.11ax" : "");
}

int (*wifi_device_set_country(const dos64_wifi_device *device))(void *, const char[2])
{ return HAS(device, set_country) ? device->set_country : NULL; }

bool wifi_device_regulatory(const dos64_wifi_device *device)
{ return HAS(device, flags) && (device->flags & DOS64_WIFI_DEVICE_REGULATORY); }

void wifi_peer_fill(const wifi_sta *s, dos64_wifi_peer *peer)
{
    base_memset(peer, 0, sizeof(*peer));
    peer->size = sizeof(*peer);
    base_memcpy(peer->bssid, s->bssid, 6);
    peer->aid           = s->aid;
    peer->capabilities  = s->capabilities;
    peer->interval      = s->interval;
    peer->dtim_period   = s->dtim_period;
    peer->channel       = s->channel;
    peer->he.mhz        = s->mhz;
    peer->he.center_mhz = s->center_mhz ? s->center_mhz : s->mhz;
    peer->rate_count    = s->rate_count < 16 ? s->rate_count : 16;
    base_memcpy(peer->rates, s->rates, peer->rate_count);

    if(s->he)
    {
        dos64_wifi_peer_he *h = &peer->he;

        peer->flags |= DOS64_WIFI_PEER_HE;
        base_memcpy(h->he.mac, s->ap_he.mac, 6);
        base_memcpy(h->he.phy, s->ap_he.phy, 11);
        base_memcpy(h->he.mcs, s->ap_he.mcs, sizeof(h->he.mcs));
        h->he.band_6ghz = s->ap_he.band_6ghz;

        size_t n = s->ap_he_op_length < sizeof(h->he_operation) ? s->ap_he_op_length : sizeof(h->he_operation);

        base_memcpy(h->he_operation, s->ap_he_op, n);
        h->he_operation_length = (uint8_t)n;
    }

    if(s->ht)
    {
        peer->flags |= DOS64_WIFI_PEER_HT | (s->ht_40mhz ? DOS64_WIFI_PEER_40MHZ : 0);
        peer->ht.capabilities = (uint16_t)(s->ap_ht_cap[0] | s->ap_ht_cap[1] << 8);
        peer->ht.ampdu        = s->ap_ht_cap[2];
        base_memcpy(peer->ht.mcs, s->ap_ht_cap + 3, 16);
        base_memcpy(peer->ht_operation, s->ap_ht_op, WIFI_HT_OP);
    }

    if(s->qos) peer->flags |= DOS64_WIFI_PEER_QOS;

    // The ERP element's protection (D310).
    if(s->ap_erp_valid)
    {
        peer->flags |= DOS64_WIFI_PEER_ERP;
        peer->erp = s->ap_erp;
    }

    for(unsigned ac = 0; ac < WIFI_ACS; ac++)
        peer->edca[ac] = (dos64_wifi_edca){
            s->edca[ac].aifsn, s->edca[ac].ecw_min, s->edca[ac].ecw_max, s->edca[ac].acm, s->edca[ac].txop, {0, 0}
        };

    peer->wide.width  = s->width ? s->width : 20;
    peer->wide.center = s->width ? s->center : s->channel;

    if(s->vht)
    {
        const uint8_t *c = s->ap_vht_cap;

        peer->wide.flags |= DOS64_WIFI_WIDE_VHT;
        peer->wide.vht = (dos64_wifi_vht){
            (uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24,
            (uint16_t)(c[4] | c[5] << 8),
            (uint16_t)(c[6] | c[7] << 8),
            (uint16_t)(c[8] | c[9] << 8),
            (uint16_t)(c[10] | c[11] << 8),
        };
        base_memcpy(peer->wide.vht_operation, s->ap_vht_op, WIFI_VHT_OP);
    }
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
    klog("wifi",
         "%s: the device is told the channel is %u MHz, centred on channel %u%s, VHT capabilities %08X, RX MCS "
         "map %04X, VHT operation %02X %02X %02X",
         device->name, peer->wide.width, peer->wide.center, peer->wide.flags & DOS64_WIFI_WIDE_VHT ? ", 802.11ac" : "",
         peer->wide.vht.capabilities, peer->wide.vht.rx_mcs, peer->wide.vht_operation[0], peer->wide.vht_operation[1],
         peer->wide.vht_operation[2]);
    klog("wifi",
         "%s: ... on channel %u of %s, %u MHz, centred on %u MHz%s; HE PHY %02X%02X%02X, HE-MCS RX %04X, at 160 MHz "
         "%04X, HE operation of %u bytes; ERP %02X%s, capabilities %04X",
         device->name, peer->channel, wifi_band_name(peer->he.mhz), peer->he.mhz, peer->he.center_mhz,
         peer->flags & DOS64_WIFI_PEER_HE ? ", 802.11ax" : "", peer->he.he.phy[0], peer->he.he.phy[1],
         peer->he.he.phy[2], peer->he.he.mcs[0], peer->he.he.mcs[2], peer->he.he_operation_length, peer->erp,
         peer->flags & DOS64_WIFI_PEER_ERP ? "" : " (no ERP element)", peer->capabilities);
}

unsigned wifi_device_data_rate(const dos64_wifi_device *device, const wifi_sta *s)
{ return HAS(device, flags) && (device->flags & DOS64_WIFI_DEVICE_RATE_CONTROL) ? 0 : s->data_rate; }

bool wifi_device_rate(const dos64_wifi_device *device, dos64_wifi_rate *rate)
{
    base_memset(rate, 0, sizeof(*rate));

    return HAS(device, get_rate) && device->get_rate && device->get_rate(device->context, rate) == 0 && rate->kbps;
}

/**
 * The width of the channel the device sends on: the station's, or, which a device may have narrowed by itself, as
 * IWX.SYS does at 2.4 GHz when the secondary channel is busy (D342), the width of its rate of 802.11n, ac or ax when
 * @p known.
 */
static unsigned link_width(const wifi_sta *s, const dos64_wifi_rate *rate, bool known)
{
    if(!known || rate->mcs == DOS64_WIFI_NO_MCS || !rate->kbps) return s->width ? s->width : 20;

    return rate->flags & DOS64_WIFI_RATE_160MHZ  ? 160
           : rate->flags & DOS64_WIFI_RATE_80MHZ ? 80
           : rate->flags & DOS64_WIFI_RATE_40MHZ ? 40
                                                 : 20;
}

void wifi_peer_state(const dos64_wifi_device *device, const wifi_sta *s, dos64_wifi_state *state)
{
    dos64_wifi_rate rate;

    state->link = (uint8_t)((s->ht ? DOS64_WIFI_LINK_HT : 0) | (s->qos ? DOS64_WIFI_LINK_QOS : 0) |
                            (s->he ? DOS64_WIFI_LINK_HE : 0));

    if(s->state >= DOS64_WIFI_STATE_ASSOCIATING && s->state <= DOS64_WIFI_STATE_CONNECTED)
        state->width = s->width ? s->width : 20;

    if(s->state == DOS64_WIFI_STATE_CONNECTED && wifi_device_rate(device, &rate))
    {
        state->rate_kbps = rate.kbps;
        state->mcs       = rate.mcs;
        state->link |= DOS64_WIFI_LINK_DEVICE_RATE |
                       (rate.flags & DOS64_WIFI_RATE_SHORT_GI ? DOS64_WIFI_LINK_SHORT_GI : 0) |
                       (rate.flags & DOS64_WIFI_RATE_40MHZ ? DOS64_WIFI_LINK_40MHZ : 0) |
                       (rate.flags & DOS64_WIFI_RATE_80MHZ ? DOS64_WIFI_LINK_80MHZ : 0) |
                       (rate.flags & DOS64_WIFI_RATE_VHT ? DOS64_WIFI_LINK_VHT : 0);
        state->nss = rate.nss;

        if(state->width) state->width = (uint16_t)link_width(s, &rate, true);

        // An HE rate's MCS is an HE-MCS: told with its streams and guard interval.
        if(rate.flags & DOS64_WIFI_RATE_HE)
        {
            state->link |= DOS64_WIFI_LINK_HE;
            state->gi = rate.gi;
        }
        else if(state->mcs != DOS64_WIFI_NO_MCS)
            state->link &= (uint8_t)~DOS64_WIFI_LINK_HE;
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
    bool            known = wifi_device_rate(device, &rate);
    unsigned        width = link_width(s, &rate, known);

    if(known)
        base_snprintf(text, sizeof(text), "%u.%u Mbit/s, the device's%s", rate.kbps / 1000, rate.kbps % 1000 / 100,
                      rate.mcs != DOS64_WIFI_NO_MCS ? "" : ", legacy");
    else
        base_snprintf(text, sizeof(text), "%u%s Mbit/s, the layer's", s->data_rate / 2, s->data_rate & 1 ? ".5" : "");

    const char *phy = s->he ? "802.11ax" : s->vht ? "802.11ac" : s->ht ? "802.11n" : "legacy";

    if(rate.mcs != DOS64_WIFI_NO_MCS && rate.kbps && (rate.flags & DOS64_WIFI_RATE_HE))
        klog("wifi",
             "%s: %s%s on %u MHz, rate %s, HE-MCS %u, %u stream%s, %s us GI; A-MSDUs received %llu, Block Ack sessions "
             "declined %llu",
             device->name, phy, s->qos ? " with QoS" : "", width, text, rate.mcs, rate.nss, rate.nss == 1 ? "" : "s",
             rate.gi == DOS64_WIFI_HE_GI_3_2   ? "3.2"
             : rate.gi == DOS64_WIFI_HE_GI_1_6 ? "1.6"
                                               : "0.8",
             (unsigned long long)s->amsdu_rx, (unsigned long long)s->addba_declined);
    else if(rate.mcs != DOS64_WIFI_NO_MCS && rate.kbps)
        klog("wifi", "%s: %s%s on %u MHz, rate %s, %sMCS %u%s; A-MSDUs received %llu, Block Ack sessions declined %llu",
             device->name, phy, s->qos ? " with QoS" : "", width, text, rate.flags & DOS64_WIFI_RATE_VHT ? "VHT-" : "",
             rate.mcs, rate.flags & DOS64_WIFI_RATE_SHORT_GI ? ", short guard interval" : "",
             (unsigned long long)s->amsdu_rx, (unsigned long long)s->addba_declined);
    else
        klog("wifi", "%s: %s%s on %u MHz, rate %s; A-MSDUs received %llu, Block Ack sessions declined %llu",
             device->name, phy, s->qos ? " with QoS" : "", width, text, (unsigned long long)s->amsdu_rx,
             (unsigned long long)s->addba_declined);
}
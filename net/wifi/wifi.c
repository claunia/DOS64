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
 * @file wifi.c
 * @brief The kernel's 802.11 layer (D289, D290, D291): the Wi-Fi devices drivers add, their scans, the networks they
 * join, and the system calls.
 *
 * A driver registers each device with dos64k_wifi_register(); the layer names it wlanN, sets its receive filter to take
 * every frame, tunes it to its first channel and scans once. A scan goes through the device's channels from a timer
 * that ticks every TICK_MS while a device scans or has a network, as scan.c steps: tuning each channel, sending a probe
 * request on it, listening, and at the end tuning back to the channel it was on. Every beacon and probe response the
 * device hands in, scanning or not, goes into its table of networks heard (bss.c).
 *
 * A join finds the network in the table, scanning first when it is not there, tunes its channel, sets the filter to
 * its BSSID, and hands the rest to the station (sta.c): the frames it builds wait in a queue the timer sends. Once
 * connected, the device becomes a network interface of the stack, as a NIC driver's card, and DHCP configures it; it
 * goes away as the connection ends, and the filter takes every frame again.
 *
 * Each device is told CONFIG.SYS's country (D305), and one that does not keep the regulatory rules itself has its
 * channels cut to those the country allows. Channels are told apart by their frequency, as their numbers repeat from
 * band to band; the 2.4 and 5 GHz networks' Reduced Neighbor Reports and the FILS Discovery frames put the 6 GHz
 * access points they tell of in the table, so that their channels are probed (D306).
 *
 * The networks NET.CFG saves for a device (D296) are read again as it is added, and joined by the layer itself once a
 * scan ends while the device has joined none: the first heard, in NET.CFG's order, then the next when a join fails,
 * each tried once in a round. A connection of theirs that ends starts a scan, and a round again; any other scan that
 * ends with the device idle does too. A program's join or leave stops it until the device is added again.
 *
 * A device that receives A-MPDUs and leaves their frames' order to the layer (D309) gets, as it is added, the memory
 * its Block Ack sessions hold frames in until those before them come; the sessions are blockack.c's, which the tick
 * has tell the device of each.
 *
 * The device's functions may wait, and the kernel's deferred work, the driver's receiving included, may run while they
 * do: the device's busy flag keeps the layer's calls from overlapping, and its generation tells a step that the device
 * went away while it waited. The layer never calls the device while it takes a frame in: what it sends then waits for
 * the next tick, and frames the stack sends meanwhile are told to wait, as a card without room.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <net/addr.h>
#include <net/autojoin.h>
#include <net/wifi.h>

#include "core/log.h"
#include "core/netif.h"
#include "core/nls.h"
#include "core/syscall.h"
#include "dev/random.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "wifi/wifi.h"

#define WIFI_DEVICES    4
#define REPORTED_MAX    16  ///< The access points one neighbour report names that are taken.
#define TICK_MS         10
#define QUEUED          4      ///< Management and EAPOL frames waiting to be sent.
#define QUEUED_MAX      512    ///< The longest of them.
#define DATA_SHOWN      5      ///< Data frames sent and received logged, after the connection.
#define COUNTS_EVERY    30000  ///< Milliseconds between the connection's counters in the log.
#define DEVICE_REPORTED 32     ///< The 6 GHz access points a device that scans itself is given to probe for.
#define DEVICE_SCAN_MS  15000  ///< The longest a batch of its scan is waited for.

typedef struct
{
    uint16_t length;
    uint8_t  rate;
    uint8_t  data[QUEUED_MAX];
} queued_frame;

typedef struct
{
    dos64_wifi_device *device;
    unsigned           generation;                   ///< Grows as the device goes, so that a step that waited knows.
    bool               busy;                         ///< A step calls the device.
    wifi_channel       channels[WIFI_CHANNELS_MAX];  ///< Those scanned: the device's, as the country allows them.
    unsigned           channel_count;
    uint16_t           country_code;  ///< The DOS country code the device was told of; 0 for none named.
    bool               country_told;  ///< It was told one.
    char               country[2];    ///< And its ISO 3166 letters.
    uint32_t           channels_sum;  ///< The device's channels when taken, summed: a device that keeps the rules
                                      ///< may change them by itself, as a country its firmware found (D342).
    int                current;       ///< The channel tuned, of channels; -1 for none.
    unsigned           filter;
    uint8_t            filter_bssid[6];
    uint16_t           sequence;
    wifi_bss_table     table;

    // The scan.
    wifi_scan scan;
    bool      active[WIFI_CHANNELS_MAX];  ///< Passive channels with a network on them, which are probed.
    int       before;                     ///< The channel tuned before it.
    uint64_t  started;
    int       probe_result;  ///< The probe request of the channel tuned: 1 none, 0 sent, or a negated code.
    unsigned  probes, probes_failed;

    // The device's own scan (D345), of a device that scans itself: its batches, 2.4 and 5 GHz's, then 6 GHz's.
    bool                device_scan;   ///< The scan going on is the device's.
    unsigned            device_batch;  ///< The batch asked for: 0 none yet, 1 2.4 and 5 GHz's, 2 6 GHz's.
    uint64_t            device_since;  ///< When it was asked for.
    dos64_wifi_channel  device_channels[WIFI_CHANNELS_MAX];
    dos64_wifi_reported device_reported[DEVICE_REPORTED];

    // Counters.
    uint32_t scans;
    uint64_t rx_frames, tx_frames, tx_errors;

    // The network joined: the station, and what a join waits for.
    wifi_sta     sta;
    bool         joining;  ///< A join waits for the network to be found, by a scan when needed.
    bool         join_scanned;
    uint8_t      join_ssid[WIFI_SSID_MAX];
    uint8_t      join_ssid_length;
    uint8_t      join_bssid[6];
    bool         join_any;  ///< Any access point of the name.
    uint8_t      pmk[WIFI_PMK_LENGTH];
    bool         pmk_valid;
    char         password[WIFI_PASSWORD_MAX];  ///< SAE's, until the join starts: then wiped.
    uint8_t      password_length;
    bool         joined;     ///< The device is tuned and filtered for the station's network.
    bool         peer_told;  ///< set_peer was told of the access point, and not yet that it is gone.
    queued_frame queue[QUEUED];
    unsigned     queue_head, queue_count;
    bool         receiving;  ///< A frame received is being handled: nothing calls the device.
    uint64_t     counts_logged;

    // NET.CFG's networks, which the layer joins itself (D296).
    wificfg_network saved[NETCFG_MAX_WIFI];
    unsigned        saved_count;
    uint32_t        saved_tried;      ///< A bit for each tried in this round.
    int             saved_current;    ///< The one being joined, or connected; -1 for none.
    bool            saved_connected;  ///< It connected.
    bool            auto_off;         ///< A program joined or left: not until the device is added again.

    // The network interface it is while connected.
    dos64_net_device net;
    bool             net_registered;
    bool             net_blocked;  ///< The stack was told to wait: tell it when to go on.
    uint8_t          tx[WIFI_FRAME_MAX];
    uint8_t          rx[WIFI_FRAME_MAX];

    // The frames its Block Ack sessions hold (D309): NULL for a device that takes none, or reorders itself.
    wifi_reorder_pool *reorder;
} wifi_interface;

static wifi_interface interfaces[WIFI_DEVICES];
static int            timer = -1;

/// The networks each interface keeps, WIFI_BSS_MAX of them (D314): from the heap when its first device is added, and
/// kept for the devices after it.
static wifi_bss *networks[WIFI_DEVICES];

/** The interface of a registered device, or NULL. */
static wifi_interface *interface_of(const dos64_wifi_device *device)
{
    if(!device || device->index < 0 || device->index >= WIFI_DEVICES) return NULL;

    wifi_interface *i = &interfaces[device->index];

    return i->device == device ? i : NULL;
}

/** The interface of a program's index, which counts the interfaces there are, skipping free places; or NULL. */
static wifi_interface *interface_at(uint64_t index)
{
    for(int i = 0, n = 0; i < WIFI_DEVICES; i++)
        if(interfaces[i].device && (uint64_t)n++ == index) return &interfaces[i];

    return NULL;
}

static const char *name_of(const wifi_interface *i) { return i->device ? i->device->name : "wlan?"; }

/** Tunes channel @p index: false when the device went away meanwhile. */
static bool tune(wifi_interface *i, int index)
{
    dos64_wifi_device *d          = i->device;
    unsigned           generation = i->generation;
    dos64_wifi_channel channel    = {i->channels[index].mhz, i->channels[index].number, i->channels[index].flags};
    int                r          = d->set_channel(d->context, &channel);

    if(i->generation != generation) return false;

    if(r < 0) klog("wifi", "%s: cannot tune channel %u (error %d)", d->name, channel.number, -r);

    i->current = index;
    return true;
}

/**
 * Sends a probe request on the channel tuned: false when the device went away meanwhile. A broadcast one, of any
 * network; at 6 GHz, but on its preferred scanning channels, one to an access point heard or reported there, for its
 * name (IEEE 802.11ax-2021 26.17.2.3.2). It names the device's rates of the band, and at 6 GHz its HE capabilities.
 */
static bool probe(wifi_interface *i)
{
    dos64_wifi_device *d = i->device;
    uint8_t            frame[192], rates[WIFI_RATES_MAX], extra[48];
    unsigned           mhz          = i->current >= 0 ? i->channels[i->current].mhz : 0;
    bool               six          = wifi_band(mhz) == WIFI_BAND_6GHZ;
    unsigned           rate_count   = wifi_band_rates(mhz, i->sta.device_rates, i->sta.device_rate_count, rates);
    uint8_t            channel      = i->current >= 0 && !six ? i->channels[i->current].number : 0;
    size_t             extra_length = 0;
    const wifi_bss    *to           = NULL;

    if(six && i->sta.device_he_valid)
    {
        extra_length = wifi_he_element(extra, sizeof(extra), &i->sta.device_he);
        extra_length +=
            wifi_he_6ghz_element(extra + extra_length, sizeof(extra) - extra_length, i->sta.device_he.band_6ghz);
    }

    if(six && !wifi_psc(mhz))
        for(unsigned n = 0; n < i->table.count && !to; n++)
            if(i->table.entries[n].mhz == mhz) to = &i->table.entries[n];

    size_t length = wifi_probe_request(frame, sizeof(frame), d->mac, i->sequence, to ? to->ssid : NULL,
                                       to ? to->ssid_length : 0, rates, rate_count, channel, extra, extra_length);

    if(length && to)
    {
        base_memcpy(frame + 4, to->bssid, 6);
        base_memcpy(frame + 16, to->bssid, 6);
    }

    i->sequence = (i->sequence + 1) & 0xFFF;

    unsigned generation = i->generation;
    int      r          = length ? d->transmit(d->context, frame, length, 0) : -DOS64_E_INVALID_PARAMETER;

    if(i->generation != generation) return false;

    i->probe_result = r < 0 ? r : 0;
    i->probes++;

    if(r < 0)
    {
        i->probes_failed++;
        i->tx_errors++;
    }
    else
        i->tx_frames++;

    return true;
}

/** Logs the dwell on channel @p index, of the device's, as it ends. */
static void log_dwell(const wifi_interface *i, int index)
{
    if(index < 0 || index >= (int)i->channel_count) return;

    const wifi_channel *c = &i->channels[index];
    char                probed[48];

    if(i->probe_result > 0)
        base_snprintf(probed, sizeof(probed), "passive, no probe request");
    else if(i->probe_result == 0)
        base_snprintf(probed, sizeof(probed), "probe request sent");
    else
        base_snprintf(probed, sizeof(probed), "probe request not sent (error %d)", -i->probe_result);

    klog("wifi",
         "%s: channel %u of %s (%u MHz%s): %s; %u frames, %u beacons and probe responses, %u of them probe responses",
         name_of(i), c->number, wifi_band_name(c->mhz), c->mhz, wifi_psc(c->mhz) ? ", preferred scanning" : "", probed,
         i->scan.frames, i->scan.beacons, i->scan.responses);
}

static void log_network(const wifi_interface *i, const wifi_bss *b, const char *prefix)
{
    char ssid[40], mac[NET_MAC_TEXT], signal[16] = "signal unknown";

    wifi_printable_ssid(b->ssid, b->ssid_length, ssid, sizeof(ssid));

    if(b->signal != DOS64_WIFI_NO_SIGNAL) base_snprintf(signal, sizeof(signal), "%d dBm", b->signal);

    unsigned rate = wifi_bss_max_rate(b);

    if(b->reported)
    {
        klog("wifi", "%s: %s%s channel %u of %s (%u MHz), reported by a neighbour, not heard yet: \"%s\"%s", name_of(i),
             prefix, net_format_mac(b->bssid, mac), b->channel, wifi_band_name(b->mhz), b->mhz, ssid,
             b->ssid_length ? "" : " (name not told)");
        return;
    }

    klog("wifi", "%s: %s%s channel %u of %s, %s, %s%s%s, %u%s Mbit/s: \"%s\"%s", name_of(i), prefix,
         net_format_mac(b->bssid, mac), b->channel, wifi_band_name(b->mhz), signal, wifi_security_name(b->security),
         b->ht ? ", 802.11n" : "", b->he ? ", 802.11ax" : "", rate / 2, rate & 1 ? ".5" : "", ssid,
         b->hidden ? " (hidden)" : "");
}

// NET.CFG's networks, below with the system calls.
static void auto_round(wifi_interface *i);
static void auto_check(wifi_interface *i);
static void auto_load(wifi_interface *i);

/**
 * Ends a scan: back to the channel before it, with the filter as it was, and the networks heard logged; then NET.CFG's
 * networks are joined, when the device is idle.
 */
static void finish(wifi_interface *i)
{
    dos64_wifi_device *d          = i->device;
    unsigned           generation = i->generation;
    int                back       = i->before >= 0 ? i->before : 0;

    bool itself = i->device_scan;

    // The device that scanned itself is back where it was by itself (D345).
    if(itself)
    {
        i->device_scan  = false;
        i->scan.running = false;
        i->device_batch = 0;
    }
    else
    {
        if(!tune(i, back)) return;

        int r = d->set_filter(d->context, i->filter, i->filter_bssid);

        if(i->generation != generation) return;

        if(r < 0) klog("wifi", "%s: cannot set its receive filter back (error %d)", d->name, -r);
    }

    wifi_bss_expire(&i->table, timer_ticks(), WIFI_BSS_AGE);
    i->scans++;

    if(!itself || i->current < 0)
        klog("wifi",
             "%s: scan done in %llu ms: %u networks; %u probe requests sent, %u failed; back on channel %u of %s",
             d->name, (unsigned long long)(timer_ticks() - i->started), i->table.count, i->probes - i->probes_failed,
             i->probes_failed, i->channels[back].number, wifi_band_name(i->channels[back].mhz));
    else
        klog("wifi", "%s: scan done in %llu ms by the device: %u networks; on channel %u of %s", d->name,
             (unsigned long long)(timer_ticks() - i->started), i->table.count, i->channels[i->current].number,
             wifi_band_name(i->channels[i->current].mhz));

    for(unsigned n = 0; n < i->table.count; n++) log_network(i, &i->table.entries[n], "");

    if(i->table.full)
        klog("wifi", "%s: more networks than the %u kept: %u times one was not kept, or left for a stronger one",
             d->name, i->table.capacity, i->table.full);

    auto_round(i);
}

static bool device_step(wifi_interface *i);
static bool teardown(wifi_interface *i);
static bool station_active(const wifi_interface *i);

/** Runs the scan's steps that are due on interface @p i. */
static void step(wifi_interface *i)
{
    if(i->busy || !i->scan.running) return;

    unsigned generation = i->generation;

    i->busy = true;

    // A connection left just before the scan is torn down first: the device is a station of that network until its
    // filter takes every frame again, and tuning it then changed the station's channel under it (D345).
    if(!station_active(i) && (i->joined || i->net_registered) && !teardown(i)) return;

    // The device's own scan, when it scans itself (D345); when it cannot, the layer's channel by channel.
    if(i->device_scan)
    {
        if(!device_step(i)) return;

        if(i->device_scan || !i->scan.running)
        {
            i->busy = false;
            return;
        }
    }

    for(bool more = true; more;)
    {
        wifi_scan_action action = wifi_scan_step(&i->scan, i->channels, i->active, timer_ticks());

        switch(action)
        {
            case WIFI_SCAN_TUNE:
                // The dwell before ends.
                log_dwell(i, i->scan.index - 1);

                if(!tune(i, i->scan.index)) return;

                i->probe_result = 1;

                if(i->scan.probe && !probe(i)) return;

                wifi_scan_tuned(&i->scan, timer_ticks());
                more = false;
                break;
            case WIFI_SCAN_PROBE:
                if(!probe(i)) return;

                break;
            case WIFI_SCAN_DONE:
                log_dwell(i, (int)i->scan.count - 1);
                finish(i);

                if(i->generation != generation) return;

                more = false;
                break;
            default:
                more = false;
                break;
        }
    }

    i->busy = false;
}

/** Whether an interface needs the timer: it scans, joins, has a network or frames to send. */
static bool needs_timer(const wifi_interface *i)
{
    if(!i->device) return false;

    return i->scan.running || i->joining || i->joined || i->queue_count || i->net_registered || i->net_blocked ||
           (i->sta.state >= DOS64_WIFI_STATE_AUTHENTICATING && i->sta.state <= DOS64_WIFI_STATE_CONNECTED);
}

/** Stops the timer when no device needs it any more. */
static void stop_timer_if_idle(void)
{
    for(int n = 0; n < WIFI_DEVICES; n++)
        if(needs_timer(&interfaces[n])) return;

    if(timer >= 0) dos64k_timer_remove(timer);

    timer = -1;
}

static void service(wifi_interface *i);

static void tick(void *context)
{
    (void)context;

    for(int n = 0; n < WIFI_DEVICES; n++)
        if(interfaces[n].device)
        {
            step(&interfaces[n]);
            service(&interfaces[n]);
        }

    stop_timer_if_idle();
}

/** Starts the timer, unless it runs: false when there is none. */
static bool start_timer(const wifi_interface *i)
{
    if(timer >= 0) return true;

    if((timer = dos64k_timer_add(TICK_MS, tick, NULL)) >= 0) return true;

    klog("wifi", "%s: no timer (error %d)", name_of(i), -timer);
    timer = -1;
    return false;
}

/** The device's channels summed, to tell when it changed them. */
static uint32_t channels_sum(const dos64_wifi_device *d)
{
    uint32_t sum = d->channel_count;

    for(unsigned k = 0; k < d->channel_count; k++) sum = sum * 31 + (d->channels[k].mhz << 8 | d->channels[k].flags);

    return sum;
}

/**
 * Takes the device's channels, as its country allows them when it does not keep the rules itself, and logs them by
 * band; the channel tuned stays, found again by its frequency.
 */
static void load_channels(wifi_interface *i)
{
    const dos64_wifi_device *d = i->device;
    static wifi_channel      all[WIFI_CHANNELS_MAX];
    unsigned                 n       = 0;
    unsigned                 current = i->current >= 0 ? i->channels[i->current].mhz : 0;

    i->channels_sum = channels_sum(d);

    for(unsigned k = 0; k < d->channel_count && n < WIFI_CHANNELS_MAX; k++)
        all[n++] = (wifi_channel){d->channels[k].mhz, d->channels[k].number, d->channels[k].flags};

    bool own = wifi_device_regulatory(d);

    if(own)
    {
        base_memcpy(i->channels, all, n * sizeof(all[0]));
        i->channel_count = n;
    }
    else
        i->channel_count = wifi_regulatory_apply(i->country, all, n, i->channels);

    unsigned by_band[3] = {0}, passive[3] = {0};

    i->current = -1;

    for(unsigned k = 0; k < i->channel_count; k++)
    {
        unsigned band = wifi_band(i->channels[k].mhz);

        if(band <= WIFI_BAND_6GHZ)
        {
            by_band[band]++;

            if(wifi_scan_passive(&i->channels[k])) passive[band]++;
        }

        if(i->channels[k].mhz == current) i->current = (int)k;
    }

    klog("wifi",
         "%s: %u channels of the device's %u, %s: 2.4 GHz %u (%u passive), 5 GHz %u (%u passive), 6 GHz %u (%u "
         "passive, %u preferred scanning channels active)",
         d->name, i->channel_count, d->channel_count,
         own ? "as the device keeps the country's rules itself" : "as the country's rules allow", by_band[0],
         passive[0], by_band[1], passive[1], by_band[2], passive[2], by_band[2] - passive[2]);
}

/**
 * Tells the device the country CONFIG.SYS names, when it is new to it, and takes its channels again: false when the
 * device went away meanwhile.
 */
static bool regulatory(wifi_interface *i)
{
    dos64_wifi_device *d    = i->device;
    uint16_t           code = nls_named_country();

    if(i->country_told && code == i->country_code) return true;

    int (*set_country)(void *, const char[2]) = wifi_device_set_country(d);
    unsigned generation                       = i->generation;
    int      r                                = 0;

    i->country_code = code;
    i->country_told = true;
    wifi_country(code, i->country);

    if(set_country) r = set_country(d->context, i->country);

    if(i->generation != generation) return false;

    klog("wifi", "%s: country %03u%s, \"%c%c\" in ISO 3166: %s rules; %s (%d)", d->name, code,
         code ? "" : " (CONFIG.SYS names none)", i->country[0], i->country[1], wifi_regulatory_name(i->country),
         !set_country ? "the device is not told of it, having no set_country"
         : r < 0      ? "the device did not take it"
                      : "the device took it",
         r);
    load_channels(i);
    return true;
}

/** Starts a scan of interface @p i, unless one goes on: 0, or a negated DOS64_E_* code. */
static int start_scan(wifi_interface *i)
{
    if(i->scan.running) return 0;

    if(!start_timer(i)) return -DOS64_E_NOT_READY;

    // A device that keeps the rules itself may have changed its channels since, as to a country its firmware found
    // (D342): taken again.
    if(wifi_device_regulatory(i->device) && channels_sum(i->device) != i->channels_sum) load_channels(i);

    uint64_t now = timer_ticks();

    // A passive channel is probed when a network was heard on it lately.
    wifi_bss_expire(&i->table, now, WIFI_BSS_AGE);

    for(unsigned n = 0; n < i->channel_count; n++) i->active[n] = wifi_bss_on_channel(&i->table, i->channels[n].mhz);

    wifi_scan_start(&i->scan, i->channel_count);
    i->table.full    = 0;
    i->before        = i->current;
    i->started       = now;
    i->probes        = 0;
    i->probes_failed = 0;
    i->device_scan   = wifi_device_scan(i->device) != NULL;
    i->device_batch  = 0;
    klog("wifi", "%s: scanning %u channels%s", name_of(i), i->channel_count,
         i->device_scan ? ", by the device itself" : "");
    return 0;
}

/**
 * Asks the device that scans itself for the next batch of the scan (D345): 2.4 and 5 GHz's, then 6 GHz's with the
 * access points the table has there, of the network joined first. False when the device went away meanwhile; when it
 * has no batch left, the scan is finished; when it refuses one, the layer scans channel by channel.
 */
static bool device_next(wifi_interface *i)
{
    dos64_wifi_device *d          = i->device;
    unsigned           generation = i->generation;

    while(++i->device_batch <= 2)
    {
        static wifi_channel  batch[WIFI_CHANNELS_MAX];
        static wifi_reported reported[DEVICE_REPORTED];
        bool                 six   = i->device_batch == 2;
        unsigned             count = wifi_scan_batch(i->channels, i->channel_count, six, batch);

        if(!count) continue;

        for(unsigned k = 0; k < count; k++)
            i->device_channels[k] = (dos64_wifi_channel){batch[k].mhz, batch[k].number, batch[k].flags};

        dos64_wifi_scan request;

        base_memset(&request, 0, sizeof(request));
        request.size          = sizeof(request);
        request.channel_count = (uint16_t)count;
        request.channels      = i->device_channels;

        if(i->joining && i->join_ssid_length)
        {
            request.ssid_length = i->join_ssid_length;
            base_memcpy(request.ssid, i->join_ssid, i->join_ssid_length);
        }

        if(six)
        {
            request.reported_count =
                (uint8_t)wifi_scan_reported(&i->table, request.ssid, request.ssid_length, reported, DEVICE_REPORTED);
            request.reported = i->device_reported;

            for(unsigned k = 0; k < request.reported_count; k++)
            {
                dos64_wifi_reported *r = &i->device_reported[k];

                base_memset(r, 0, sizeof(*r));
                base_memcpy(r->bssid, reported[k].bssid, 6);
                r->mhz        = reported[k].mhz;
                r->short_ssid = reported[k].short_ssid;
                r->flags      = reported[k].flags & WIFI_REPORTED_SHORT_SSID ? DOS64_WIFI_REPORTED_SHORT_SSID : 0;
            }
        }

        i->scan.frames = i->scan.beacons = i->scan.responses = 0;

        int r = wifi_device_scan(d)(d->context, &request);

        if(i->generation != generation) return false;

        if(r == 0)
        {
            i->device_since = timer_ticks();
            klog("wifi", "%s: the device scans %u channels of %s%s, %u access points reported there to probe for",
                 d->name, count, six ? "6 GHz" : "2.4 and 5 GHz", request.ssid_length ? " for the network joined" : "",
                 request.reported_count);
            return true;
        }

        klog("wifi", "%s: the device does not scan %s (error %d): the layer scans channel by channel", d->name,
             six ? "6 GHz" : "2.4 and 5 GHz", -r);
        i->device_scan = false;
        wifi_scan_start(&i->scan, i->channel_count);
        return true;
    }

    finish(i);
    return i->generation == generation;
}

/**
 * A step of the device's own scan: the batch asked for waited for, until the device says it ended or DEVICE_SCAN_MS
 * passed; the device's channels taken again when it changed them meanwhile, as to the country its firmware heard of
 * the access points; then the next batch. False when the device went away meanwhile.
 */
static bool device_step(wifi_interface *i)
{
    dos64_wifi_device *d          = i->device;
    unsigned           generation = i->generation;

    if(i->device_batch == 0) return device_next(i);

    int      r       = wifi_device_scan_status(d)(d->context);
    uint64_t elapsed = timer_ticks() - i->device_since;

    if(i->generation != generation) return false;

    if(r > 0 && elapsed < DEVICE_SCAN_MS) return true;

    klog("wifi",
         "%s: the device's scan of %s %s after %llu ms: %u frames, %u beacons and probe responses, %u of them "
         "probe responses",
         d->name, i->device_batch == 2 ? "6 GHz" : "2.4 and 5 GHz",
         r == 0  ? "ended"
         : r > 0 ? "not ended: given up"
                 : "failed",
         (unsigned long long)elapsed, i->scan.frames, i->scan.beacons, i->scan.responses);

    if(r < 0) klog("wifi", "%s: its error: %d", d->name, -r);

    // A device that keeps the rules itself may have new channels now, as 6 GHz's of a country its firmware found.
    if(wifi_device_regulatory(d) && channels_sum(d) != i->channels_sum)
    {
        klog("wifi", "%s: the device changed its channels during the scan: taken again", d->name);
        load_channels(i);
    }

    return device_next(i);
}

/// The station's side: the frames it sends, the network interface it becomes, and the join.

/** Whether the station is past its search: authenticating, associating, in the handshake or connected. */
static bool station_active(const wifi_interface *i)
{ return i->sta.state >= DOS64_WIFI_STATE_AUTHENTICATING && i->sta.state <= DOS64_WIFI_STATE_CONNECTED; }

/** The station's frames wait in the queue for the next tick, when the device is not busy. */
static void sta_send(void *context, const uint8_t *frame, size_t length, unsigned rate)
{
    wifi_interface *i = context;

    if(length > QUEUED_MAX || i->queue_count == QUEUED)
    {
        klog("wifi", "%s: a frame of %zu bytes not sent: %s", name_of(i), length,
             length > QUEUED_MAX ? "too long" : "the queue is full");
        return;
    }

    queued_frame *f = &i->queue[(i->queue_head + i->queue_count) % QUEUED];

    f->length = (uint16_t)length;
    f->rate   = (uint8_t)rate;
    base_memcpy(f->data, frame, length);
    i->queue_count++;
}

static void sta_deliver(void *context, const uint8_t *frame, size_t length)
{
    wifi_interface *i = context;

    if(!i->net_registered) return;

    if(i->sta.rx_data <= DATA_SHOWN)
        klog("wifi", "%s: data frame %llu received: %zu bytes, ethertype %02X%02X", name_of(i),
             (unsigned long long)i->sta.rx_data, length, frame[12], frame[13]);

    dos64k_net_receive(&i->net, frame, length);
}

static void sta_log(void *context, const char *line) { klog("wifi", "%s: %s", name_of(context), line); }

static void sta_random(void *context, uint8_t *buffer, size_t length)
{
    (void)context;
    random_bytes(buffer, length);
}

/** Sends the queued frames while the device takes them, the interface busy: false when the device went away. */
static bool flush(wifi_interface *i)
{
    dos64_wifi_device *d = i->device;

    while(i->queue_count)
    {
        queued_frame *f          = &i->queue[i->queue_head];
        unsigned      generation = i->generation;
        int           r          = d->transmit(d->context, f->data, f->length, f->rate);

        if(i->generation != generation) return false;

        if(r == -DOS64_E_NOT_READY) return true;

        if(r < 0)
        {
            i->tx_errors++;
            klog("wifi", "%s: a frame of type %u subtype %u not sent (error %d)", name_of(i), (f->data[0] >> 2) & 3,
                 f->data[0] >> 4, -r);
        }
        else
            i->tx_frames++;

        i->queue_head = (i->queue_head + 1) % QUEUED;
        i->queue_count--;
    }

    return true;
}

/**
 * Tells the device of the access point once the station is associated, and with NULL that it is gone once it is not:
 * false when the device went away.
 */
static bool tell_peer(wifi_interface *i)
{
    dos64_wifi_device *d = i->device;
    bool joined          = i->sta.state >= DOS64_WIFI_STATE_HANDSHAKE && i->sta.state <= DOS64_WIFI_STATE_CONNECTED;
    int (*set_peer)(void *, const dos64_wifi_peer *) = wifi_device_set_peer(d);

    if(!set_peer || joined == i->peer_told) return true;

    dos64_wifi_peer peer;
    unsigned        generation = i->generation;

    if(joined) wifi_peer_fill(&i->sta, &peer);

    i->peer_told = joined;

    int r = set_peer(d->context, joined ? &peer : NULL);

    if(i->generation != generation) return false;

    wifi_peer_log(d, joined ? &peer : NULL, r);

    // What set_peer told the device is what the station has now.
    i->sta.protection_changed = false;
    return true;
}

/** Tells the device of the network's protection, which a later beacon changed (D317): false when it went away. */
static bool tell_protection(wifi_interface *i)
{
    dos64_wifi_device *d                                = i->device;
    int (*update_peer)(void *, const dos64_wifi_peer *) = wifi_device_update_peer(d);

    if(!i->sta.protection_changed || !i->peer_told) return true;

    i->sta.protection_changed = false;

    if(!update_peer) return true;

    dos64_wifi_peer peer;
    unsigned        generation = i->generation;

    wifi_peer_fill(&i->sta, &peer);

    int r = update_peer(d->context, &peer);

    if(i->generation != generation) return false;

    // As often as the station logs the changes: a router may turn protection on and off every second or so.
    uint32_t n = i->sta.protection_changes;

    if(n <= 5 || n % 100 == 0)
        klog("wifi", "%s: the device told of the network's protection: ERP element %02X%s, HT Operation %02X %02X: %s",
             name_of(i), peer.erp, peer.flags & DOS64_WIFI_PEER_ERP ? "" : " (none)", peer.ht_operation[1],
             peer.ht_operation[2], r < 0 ? "refused" : "done");

    return true;
}

/** The program's index of the network interface the device is, which counts those there are; -1 for none. */
static int32_t net_index_of(const wifi_interface *i)
{
    if(!i->net_registered) return -1;

    int32_t n = 0;

    for(int k = 0; k < i->net.index; k++)
        if(netif_get(k)) n++;

    return n;
}

/** The stack's frames: to the access point, encrypted, or told to wait while the device is busy. */
static int net_transmit(void *context, const void *frame, size_t length)
{
    wifi_interface    *i = context;
    dos64_wifi_device *d = i->device;

    if(!d || !wifi_sta_connected(&i->sta)) return -DOS64_E_WRITE_FAULT;

    // A new pairwise key waits for the tick to give it to the device, which would otherwise encrypt again.
    if(i->busy || i->receiving || i->queue_count || wifi_keys_waiting(&i->sta, d))
    {
        i->net_blocked = true;
        return -DOS64_E_NOT_READY;
    }

    size_t n = wifi_sta_encapsulate(&i->sta, frame, length, i->tx, sizeof(i->tx));

    if(!n) return -DOS64_E_INVALID_PARAMETER;

    unsigned generation = i->generation;
    uint64_t sent       = i->sta.tx_data;
    unsigned rate       = wifi_device_data_rate(d, &i->sta);

    i->busy = true;

    int r = d->transmit(d->context, i->tx, n, rate);

    if(i->generation != generation) return -DOS64_E_WRITE_FAULT;

    i->busy = false;

    if(r == -DOS64_E_NOT_READY)
    {
        i->sta.tx_data--;
        i->net_blocked = true;
        return r;
    }

    if(r < 0)
        i->tx_errors++;
    else
        i->tx_frames++;

    if(sent <= DATA_SHOWN)
        klog("wifi", "%s: data frame %llu sent: %zu bytes, ethertype %02X%02X, %zu bytes on the air at %u%s Mbit/s: %s",
             name_of(i), (unsigned long long)sent, length, ((const uint8_t *)frame)[12], ((const uint8_t *)frame)[13],
             n, rate / 2,
             rate & 1 ? ".5"
             : rate   ? ""
                      : " (0: the device's choice)",
             r < 0 ? "failed" : "done");

    return r;
}

/** The connection is up: the device becomes a network interface, which the stack configures. */
static void connect_net(wifi_interface *i)
{
    dos64_wifi_device *d = i->device;

    i->net = (dos64_net_device){
        .driver   = d->driver,
        .context  = i,
        .mtu      = 1500,
        .transmit = net_transmit,
    };
    base_memcpy(i->net.mac, d->mac, 6);

    int r = dos64k_net_register(&i->net);

    if(r < 0)
    {
        klog("wifi", "%s: cannot become a network interface (error %d)", d->name, -r);
        wifi_sta_leave(&i->sta);
        i->sta.state   = DOS64_WIFI_STATE_FAILED;
        i->sta.failure = DOS64_WIFI_FAIL_DEVICE;
        return;
    }

    i->net_registered = true;
    i->counts_logged  = timer_ticks();
    dos64k_net_carrier(&i->net, true);
    klog("wifi", "%s: network interface %s; data at %u%s Mbit/s", d->name, i->net.name, i->sta.data_rate / 2,
         i->sta.data_rate & 1 ? ".5" : "");
}

/** The connection ended: no network interface any more, no keys, and every frame received again. */
static bool teardown(wifi_interface *i)
{
    dos64_wifi_device *d          = i->device;
    unsigned           generation = i->generation;

    if(i->net_registered)
    {
        klog("wifi", "%s: %s is no network interface any more", d->name, i->net.name);
        dos64k_net_carrier(&i->net, false);
        dos64k_net_unregister(&i->net);
        i->net_registered = false;
        i->net_blocked    = false;
    }

    if(!wifi_keys_delete(&i->sta, d, &i->generation)) return false;

    if(i->joined)
    {
        i->joined = false;
        i->filter = DOS64_WIFI_FILTER_ALL;
        base_memset(i->filter_bssid, 0, 6);

        int r = d->set_filter(d->context, i->filter, i->filter_bssid);

        if(i->generation != generation) return false;

        if(r < 0) klog("wifi", "%s: cannot set its receive filter back (error %d)", d->name, -r);
    }

    return true;
}

/** Wipes the PMK and the password a join keeps until it starts. */
static void forget_secrets(wifi_interface *i)
{
    base_memset(i->pmk, 0, sizeof(i->pmk));
    base_memset(i->password, 0, sizeof(i->password));
    i->pmk_valid       = false;
    i->password_length = 0;
}

/** Ends a join before it started: the station fails with @p failure. */
static void join_failed(wifi_interface *i, uint8_t failure)
{
    i->joining = false;
    forget_secrets(i);
    wifi_sta_fail(&i->sta, failure);
}

/** Joins the network asked for, once known: tunes its channel, filters its BSSID, and starts the station. */
static bool start_join(wifi_interface *i)
{
    dos64_wifi_device *d   = i->device;
    uint64_t           now = timer_ticks();

    wifi_bss_expire(&i->table, now, WIFI_BSS_AGE);

    int  found = wifi_bss_find_join(&i->table, i->join_ssid, i->join_ssid_length, i->join_any ? NULL : i->join_bssid,
                                    i->password_length != 0);
    char ssid[40];

    wifi_printable_ssid(i->join_ssid, i->join_ssid_length, ssid, sizeof(ssid));

    // Only reported by a neighbour: its own beacon or probe response is needed, which a scan of its channel gets.
    if(found >= 0 && i->table.entries[found].reported)
    {
        klog("wifi", "%s: \"%s\" is only known by a neighbour report, on %u MHz: %s", d->name, ssid,
             i->table.entries[found].mhz, i->join_scanned ? "not heard on its channel" : "scanning for it");
        found = -1;
    }

    if(found < 0)
    {
        if(!i->join_scanned)
        {
            klog("wifi", "%s: \"%s\" not heard in the last minute: scanning for it", d->name, ssid);
            i->join_scanned = true;

            if(start_scan(i) == 0) return true;
        }

        klog("wifi", "%s: no access point of \"%s\" heard", d->name, ssid);
        join_failed(i, DOS64_WIFI_FAIL_NOT_FOUND);
        return true;
    }

    wifi_bss bss     = i->table.entries[found];
    int      channel = -1;

    i->joining = false;

    for(unsigned n = 0; n < i->channel_count; n++)
        if(i->channels[n].mhz == bss.mhz) channel = (int)n;

    if(wifi_band(bss.mhz) == WIFI_BAND_6GHZ)
        klog("wifi", "%s: \"%s\" is joined at 6 GHz, channel %u, heard at %d dBm", d->name, ssid, bss.channel,
             bss.signal);

    if(channel < 0)
    {
        klog("wifi", "%s: \"%s\" is on channel %u of %s, which the device does not have", d->name, ssid, bss.channel,
             wifi_band_name(bss.mhz));
        join_failed(i, DOS64_WIFI_FAIL_DEVICE);
        return true;
    }

    // The widest channel the device may use there.
    bss.max_width = (uint16_t)wifi_channel_max_width(i->channels[channel].flags);

    unsigned           generation = i->generation;
    dos64_wifi_channel tuned      = {i->channels[channel].mhz, i->channels[channel].number, i->channels[channel].flags};
    int                r          = d->set_channel(d->context, &tuned);

    if(i->generation != generation) return false;

    i->current = channel;

    if(r >= 0)
    {
        i->filter = DOS64_WIFI_FILTER_BSSID;
        base_memcpy(i->filter_bssid, bss.bssid, 6);
        r = d->set_filter(d->context, i->filter, i->filter_bssid);

        if(i->generation != generation) return false;

        i->joined = true;
    }

    if(r < 0)
    {
        klog("wifi", "%s: cannot tune channel %u and filter the network's frames (error %d)", d->name, bss.channel, -r);
        join_failed(i, DOS64_WIFI_FAIL_DEVICE);
        return true;
    }

    wifi_sta_join(&i->sta, &bss, i->pmk_valid ? i->pmk : NULL, i->password_length ? i->password : NULL,
                  i->password_length, timer_ticks());
    forget_secrets(i);
    return true;
}

/** Logs the connection's counters now and then. */
static void log_counts(wifi_interface *i, uint64_t now)
{
    if(!wifi_sta_connected(&i->sta) || now - i->counts_logged < COUNTS_EVERY) return;

    const wifi_sta *s = &i->sta;

    i->counts_logged = now;
    klog("wifi",
         "%s: data frames: %llu received, %llu sent, %llu dropped, %llu not decrypted, %llu replayed, %llu in the "
         "clear; EAPOL: %llu received, %llu sent; signal %d dBm",
         name_of(i), (unsigned long long)s->rx_data, (unsigned long long)s->tx_data, (unsigned long long)s->rx_dropped,
         (unsigned long long)s->decrypt_errors, (unsigned long long)s->replays, (unsigned long long)s->rx_unprotected,
         (unsigned long long)s->eapol_rx, (unsigned long long)s->eapol_tx, s->signal);

    if(s->pmf)
        klog("wifi", "%s: protected management frames: %llu received, %llu sent, %llu in the clear not taken",
             name_of(i), (unsigned long long)s->mgmt_protected_rx, (unsigned long long)s->mgmt_protected_tx,
             (unsigned long long)s->mgmt_unprotected);

    wifi_peer_log_counts(i->device, s);

    if(s->ba_rx_sessions || s->ba_tx_sessions)
        klog("wifi",
             "%s: Block Ack sessions: %llu to receive A-MPDUs in, %llu to send them in; frames received in order "
             "%llu, held for one before them %llu, duplicates %llu, before the window %llu, dropped %llu; frames "
             "missing given up %llu; Block Ack Requests %llu; frames sent again dropped %llu",
             name_of(i), (unsigned long long)s->ba_rx_sessions, (unsigned long long)s->ba_tx_sessions,
             (unsigned long long)s->ba_in_order, (unsigned long long)s->ba_held, (unsigned long long)s->ba_duplicates,
             (unsigned long long)s->ba_old, (unsigned long long)s->ba_dropped, (unsigned long long)s->ba_given_up,
             (unsigned long long)s->ba_bars, (unsigned long long)s->rx_retries);
}

/** The station's work at each tick: frames sent, keys installed, the join, the network interface, the timeouts. */
static void service(wifi_interface *i)
{
    if(i->busy || i->scan.running) return;

    unsigned generation = i->generation;

    i->busy = true;

    if(!tell_peer(i) || !tell_protection(i) || !flush(i) || !wifi_keys_install(&i->sta, i->device, &i->generation))
        return;

    // The Block Ack sessions that wait for the device: their answers go with the flush below.
    if(!wifi_ba_service(&i->sta, i->device, &i->generation)) return;

    if(!station_active(i) && (i->joined || i->net_registered) && !teardown(i)) return;

    if(i->joining)
    {
        if(!start_join(i)) return;
    }
    else if(wifi_sta_connected(&i->sta) && !i->net_registered)
        connect_net(i);

    if(i->generation != generation) return;

    uint64_t now = timer_ticks();

    wifi_sta_tick(&i->sta, now);

    if(!flush(i)) return;

    log_counts(i, now);
    auto_check(i);
    i->busy = false;

    if(i->net_blocked && i->net_registered && !i->queue_count)
    {
        i->net_blocked = false;
        dos64k_net_transmit_ready(&i->net);
    }
}

/** Leaves the network joined, or being joined: the next tick sends the deauthentication and tears down. */
static void leave(wifi_interface *i)
{
    i->joining      = false;
    i->join_scanned = false;
    forget_secrets(i);
    wifi_sta_leave(&i->sta);
    start_timer(i);
}

DOS64_KERNEL_API int dos64k_wifi_register(dos64_wifi_device *device)
{
    // A driver built before ABI 15 grew for 802.11n has a smaller structure, which ends with the kernel's index.
    if(!device || device->size < offsetof(dos64_wifi_device, index) + sizeof(device->index) || !device->driver ||
       !device->set_channel || !device->set_filter || !device->transmit || !device->channels ||
       device->channel_count == 0)
        return -DOS64_E_INVALID_PARAMETER;

    int index = 0;

    while(index < WIFI_DEVICES && interfaces[index].device) index++;

    if(index == WIFI_DEVICES) return -DOS64_E_TOO_MANY_OPEN;

    if(!networks[index] && !(networks[index] = kmalloc(sizeof(wifi_bss) * WIFI_BSS_MAX))) return -DOS64_E_NO_MEMORY;

    wifi_interface *i          = &interfaces[index];
    unsigned        generation = i->generation;

    base_memset(i, 0, sizeof(*i));
    wifi_bss_table_init(&i->table, networks[index], WIFI_BSS_MAX);
    i->generation = generation + 1;
    i->current    = -1;
    i->before     = -1;
    i->filter     = DOS64_WIFI_FILTER_ALL;

    base_snprintf(device->name, sizeof(device->name), "wlan%d", index);
    device->index = index;

    wifi_sta_ops ops = {.context = i, .send = sta_send, .deliver = sta_deliver, .log = sta_log, .random = sta_random};

    wifi_sta_init(&i->sta, &ops, device->mac, device->rates, device->rates ? device->rate_count : 0);
    wifi_device_caps(device, &i->sta);

    // A device that receives A-MPDUs without putting their frames in order: the layer holds them.
    if((i->sta.device_flags & WIFI_DEVICE_AMPDU_RX) && !(i->sta.device_flags & WIFI_DEVICE_REORDER))
    {
        i->reorder = kzalloc(sizeof(*i->reorder));

        if(!i->reorder)
            klog("wifi", "%s: no memory to hold the frames of A-MPDUs: Block Ack sessions are declined", device->name);

        wifi_sta_reorder_pool(&i->sta, i->reorder);
    }

    char mac[NET_MAC_TEXT];
    int  r = device->start ? device->start(device->context) : 0;

    if(r < 0)
    {
        klog("wifi", "%s (%s, %s): cannot start it, error %d", device->name, device->driver,
             net_format_mac(device->mac, mac), -r);
        kfree(i->reorder);
        i->reorder = NULL;
        return r;
    }

    i->device = device;
    klog("wifi", "%s: %s device %s, %u channels from %u to %u MHz", device->name, device->driver,
         net_format_mac(device->mac, mac), device->channel_count, device->channels[0].mhz,
         device->channels[device->channel_count - 1].mhz);

    // CONFIG.SYS's country, and the channels it allows.
    i->busy = true;

    if(!regulatory(i)) return index;

    i->busy = false;

    if(!i->channel_count)
    {
        klog("wifi", "%s: the country's rules leave it no channel", device->name);
        i->device = NULL;
        kfree(i->reorder);
        i->reorder = NULL;

        if(device->stop) device->stop(device->context);

        return -DOS64_E_NOT_SUPPORTED;
    }

    // NET.CFG's networks, joined after the first scan.
    auto_load(i);

    // Every frame, on the first channel; then a first scan.
    i->busy = true;

    if((r = device->set_filter(device->context, i->filter, i->filter_bssid)) < 0)
        klog("wifi", "%s: cannot set its receive filter (error %d)", device->name, -r);

    if(i->generation == generation + 1 && tune(i, 0))
    {
        i->busy = false;
        start_scan(i);
    }

    return index;
}

DOS64_KERNEL_API void dos64k_wifi_unregister(dos64_wifi_device *device)
{
    wifi_interface *i = interface_of(device);

    if(!i) return;

    unsigned generation = i->generation;

    if(i->net_registered)
    {
        klog("wifi", "%s: %s is no network interface any more", device->name, i->net.name);
        dos64k_net_unregister(&i->net);
    }

    if(device->stop) device->stop(device->context);

    kfree(i->reorder);
    base_memset(i, 0, sizeof(*i));
    i->generation = generation + 1;
    stop_timer_if_idle();
    klog("wifi", "%s: taken away", device->name);
}

/** Marks the channel of @p mhz as one to probe, a network being there, for the scan going on or the next. */
static void probe_channel(wifi_interface *i, unsigned mhz)
{
    for(unsigned n = 0; n < i->channel_count; n++)
        if(i->channels[n].mhz == mhz) i->active[n] = true;
}

/** The 6 GHz access points a beacon's Reduced Neighbor Report names, put in the table as reported. */
static void neighbours(wifi_interface *i, const wifi_beacon *b)
{
    wifi_neighbor aps[REPORTED_MAX];
    unsigned      n        = wifi_rnr_parse(b->rnr, b->rnr_length, aps, REPORTED_MAX);
    int           reporter = -1;

    for(unsigned k = 0; k < i->table.count && reporter < 0; k++)
        if(!base_memcmp(i->table.entries[k].bssid, b->bssid, 6)) reporter = (int)k;

    if(reporter < 0) return;

    for(unsigned k = 0; k < n; k++)
    {
        wifi_bss rep   = i->table.entries[reporter];
        int      added = wifi_bss_add_reported(&i->table, &aps[k], &rep, timer_ticks());

        if(added < 0) continue;

        char mac[NET_MAC_TEXT], by[NET_MAC_TEXT];

        klog("wifi",
             "%s: %s's neighbour report names %s, operating class %u, channel %u (%u MHz), short SSID %08X%s, BSS "
             "parameters %02X%s",
             name_of(i), net_format_mac(b->bssid, by), net_format_mac(aps[k].bssid, mac), aps[k].op_class,
             aps[k].channel, aps[k].mhz, aps[k].short_ssid, aps[k].short_ssid_valid ? "" : " (not given)",
             aps[k].params, i->table.entries[added].ssid_length ? ", the reporter's network" : "");
        probe_channel(i, aps[k].mhz);
    }
}

/** A FILS Discovery frame heard: its access point, as reported, until its probe response or beacon is heard. */
static void discovered(wifi_interface *i, const wifi_fils *fils, unsigned mhz)
{
    wifi_neighbor ap       = {.mhz = (uint16_t)mhz, .bssid_valid = true, .short_ssid_valid = true};
    wifi_bss      reporter = {0};

    ap.short_ssid = fils->short_ssid;
    ap.channel    = (uint8_t)wifi_channel_of(mhz);
    base_memcpy(ap.bssid, fils->bssid, 6);

    // Named in full, it is its own reporter.
    if(fils->ssid)
    {
        base_memcpy(reporter.ssid, fils->ssid, fils->ssid_length);
        reporter.ssid_length = fils->ssid_length;
        ap.params_valid      = true;
        ap.params            = WIFI_RNR_SAME_SSID;
    }

    int added = wifi_bss_add_reported(&i->table, &ap, &reporter, timer_ticks());

    if(added >= 0)
    {
        char mac[NET_MAC_TEXT];

        klog("wifi", "%s: FILS Discovery from %s on %u MHz, short SSID %08X, beacon interval %u TU", name_of(i),
             net_format_mac(fils->bssid, mac), mhz, fils->short_ssid, fils->interval);
    }

    probe_channel(i, mhz);
}

DOS64_KERNEL_API void dos64k_wifi_receive(dos64_wifi_device *device, const void *frame, size_t length, int signal_dbm,
                                          unsigned mhz)
{
    wifi_interface *i = interface_of(device);

    if(!i || !frame) return;

    i->rx_frames++;

    // The frequency it was heard on: the device's, else the channel tuned's.
    unsigned heard = mhz ? mhz : i->current >= 0 ? i->channels[i->current].mhz : 0;

    wifi_beacon b;
    wifi_fils   fils;
    bool        beacon    = wifi_parse_beacon(frame, length, &b);
    bool        discovery = !beacon && wifi_parse_fils_discovery(frame, length, &fils);

    // A FILS Discovery frame stands for a beacon: a network is there, which may be asked.
    wifi_scan_heard(&i->scan, i->channels, beacon || discovery, beacon ? wifi_beacon_mhz(&b, heard) : heard);

    if(beacon && b.probe_response && i->scan.running && i->scan.tuned) i->scan.responses++;

    // A device's own scan counts what it hears as a whole (D345).
    if(i->device_scan)
    {
        i->scan.frames++;

        if(beacon || discovery) i->scan.beacons++;

        if(beacon && b.probe_response) i->scan.responses++;
    }

    int8_t signal = signal_dbm < -128 ? -128 : signal_dbm > 127 ? 127 : (int8_t)signal_dbm;

    if(beacon)
    {
        int added = wifi_bss_add(&i->table, &b, heard, signal, timer_ticks());

        // A scan logs what it heard as it ends; a network heard between scans is logged as it comes.
        if(added >= 0 && !i->scan.running) log_network(i, &i->table.entries[added], "network heard: ");

        if(b.rnr) neighbours(i, &b);

        // The station's network: its protection, as stations come and go (D317).
        if(station_active(i)) wifi_sta_beacon(&i->sta, &b);
    }
    else if(discovery)
        discovered(i, &fils, heard);

    // The station's network: on a copy, which it decrypts in place. Nothing calls the device meanwhile.
    if(station_active(i) && length <= sizeof(i->rx) && !i->receiving)
    {
        base_memcpy(i->rx, frame, length);
        i->receiving = true;
        wifi_sta_receive(&i->sta, i->rx, length, signal, timer_ticks());
        i->receiving = false;

        // What the stack sent as it took the frame, TCP's ACKs above all, waited: it goes now, not at the next tick,
        // a turn at the air later. The drivers hand frames on from their deferred work, where they may send.
        if(i->net_blocked && i->net_registered && !i->queue_count && !i->busy)
        {
            i->net_blocked = false;
            dos64k_net_transmit_ready(&i->net);
        }
    }
}

static int64_t sys_interface(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_wifi_interface info = {
        .size          = sizeof(info),
        .scanning      = i->scan.running,
        .channel_count = (uint16_t)i->channel_count,
        .net_index     = net_index_of(i),
        .networks      = i->table.count,
        .scans         = i->scans,
        .rx_frames     = i->rx_frames,
        .tx_frames     = i->tx_frames,
        .tx_errors     = i->tx_errors,
    };

    base_strlcpy(info.name, i->device->name, sizeof(info.name));
    base_strlcpy(info.driver, i->device->driver, sizeof(info.driver));
    base_memcpy(info.mac, i->device->mac, 6);
    base_memcpy(info.country, i->country, 2);

    if(i->current >= 0)
    {
        info.channel = i->channels[i->current].number;
        info.mhz     = i->channels[i->current].mhz;
    }

    void    *to = (void *)SYSCALL_ARG1(frame);
    uint32_t size;
    int64_t  r = user_read(&size, to, sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return user_write(to, &info, size < sizeof(info) ? size : sizeof(info));
}

static int64_t sys_scan(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    // A scan would take the device off its network's channel.
    if(i->joining || station_active(i)) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    // CONFIG.SYS's country may have changed since: the device is told before it scans.
    if(!i->busy && !i->scan.running)
    {
        i->busy = true;

        if(!regulatory(i)) return SYSCALL_ERROR(DOS64_E_NOT_READY);

        i->busy = false;
    }

    int r = start_scan(i);

    return r < 0 ? SYSCALL_ERROR(-r) : 0;
}

static int64_t sys_scanning(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    return i->scan.running ? 1 : 0;
}

static int64_t sys_networks(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_wifi_network *to    = (dos64_wifi_network *)SYSCALL_ARG1(frame);
    uint64_t            count = SYSCALL_ARG2(frame);
    uint64_t            now   = timer_ticks();

    wifi_bss_expire(&i->table, now, WIFI_BSS_AGE);

    // The strongest first: the table's entries in that order.
    uint16_t order[WIFI_BSS_MAX];
    unsigned n = i->table.count;

    for(unsigned k = 0; k < n; k++)
    {
        unsigned at = k;

        while(at > 0 && wifi_bss_compare(&i->table.entries[k], &i->table.entries[order[at - 1]]) < 0)
        {
            order[at] = order[at - 1];
            at--;
        }

        order[at] = (uint16_t)k;
    }

    for(unsigned k = 0; k < n && k < count; k++)
    {
        const wifi_bss    *b = &i->table.entries[order[k]];
        dos64_wifi_network w = {
            .ssid_length  = b->ssid_length,
            .hidden       = b->hidden,
            .channel      = b->channel,
            .signal       = b->signal,
            .max_rate     = wifi_bss_max_rate(b),
            .mhz          = b->mhz,
            .security     = b->security,
            .capabilities = b->capabilities,
            .interval     = b->interval,
            .ht           = b->ht,
            .he           = b->he,
            .flags        = b->reported ? DOS64_WIFI_NETWORK_REPORTED : 0,
            .age          = (uint32_t)(now - b->last),
        };

        base_memcpy(w.bssid, b->bssid, 6);
        base_memcpy(w.ssid, b->ssid, b->ssid_length);

        int64_t r = user_write(&to[k], &w, sizeof(w));

        if(r < 0) return r;
    }

    return n;
}

/**
 * Starts joining network @p ssid, of access point @p bssid or the strongest when NULL, with @p passphrase, wiped here:
 * PSK's PMK made at once when the passphrase is one PSK takes, else kept for SAE until the join starts. 0, or
 * -DOS64_E_INVALID_PARAMETER for a name or passphrase no join takes.
 */
static int request_join(wifi_interface *i, const uint8_t *ssid, uint8_t ssid_length, const uint8_t *bssid,
                        char *passphrase, size_t phrase)
{
    uint8_t pmk[WIFI_PMK_LENGTH];
    bool    valid = ssid_length >= 1 && ssid_length <= WIFI_SSID_MAX && phrase <= WIFI_PASSWORD_MAX;
    bool    psk   = false;

    // The PMK of PSK, PBKDF2's 4096 rounds, when the passphrase is one PSK takes; SAE takes any of 1 to 64
    // characters, and reckons with it as it joins.
    if(valid && phrase)
    {
        psk   = wifi_passphrase_valid(passphrase, phrase) && wifi_pmk(passphrase, phrase, ssid, ssid_length, pmk);
        valid = psk || wifi_sae_password_valid(passphrase, phrase);
    }

    if(!valid)
    {
        base_memset(passphrase, 0, phrase);
        base_memset(pmk, 0, sizeof(pmk));
        return -DOS64_E_INVALID_PARAMETER;
    }

    if(i->joining || i->sta.state != DOS64_WIFI_STATE_DISCONNECTED) leave(i);

    char    name[40];
    uint8_t zero[6] = {0};

    base_memcpy(i->join_ssid, ssid, ssid_length);
    i->join_ssid_length = ssid_length;
    base_memcpy(i->join_bssid, bssid ? bssid : zero, 6);
    i->join_any     = !bssid || !base_memcmp(bssid, zero, 6);
    i->join_scanned = false;
    i->pmk_valid    = psk;
    base_memcpy(i->pmk, pmk, sizeof(pmk));
    base_memset(pmk, 0, sizeof(pmk));
    base_memcpy(i->password, passphrase, phrase);
    i->password_length = (uint8_t)phrase;
    base_memset(passphrase, 0, phrase);

    i->sta.state   = DOS64_WIFI_STATE_SEARCHING;
    i->sta.failure = DOS64_WIFI_FAIL_NONE;
    i->sta.status  = 0;
    i->sta.reason  = 0;
    i->joining     = true;

    wifi_printable_ssid(i->join_ssid, i->join_ssid_length, name, sizeof(name));

    if(phrase)
        klog("wifi", "%s: joining \"%s\" asked, with a passphrase of %zu characters%s", name_of(i), name, phrase,
             psk ? "" : ", which only SAE takes");
    else
        klog("wifi", "%s: joining \"%s\" asked, without a passphrase", name_of(i), name);

    return start_timer(i) ? 0 : -DOS64_E_NOT_READY;
}

/// NET.CFG's networks (D296).

/** The printable name of saved network @p k. */
static void saved_name(const wifi_interface *i, int k, char *out, size_t size)
{ wifi_printable_ssid(i->saved[k].ssid, i->saved[k].ssid_length, out, size); }

/** Forgets NET.CFG's networks, their passphrases wiped. */
static void auto_forget(wifi_interface *i)
{
    base_memset(i->saved, 0, sizeof(i->saved));
    i->saved_count     = 0;
    i->saved_tried     = 0;
    i->saved_current   = -1;
    i->saved_connected = false;
}

/** Reads the networks NET.CFG saves for the device being added, and logs how many, never their passphrases. */
static void auto_load(wifi_interface *i)
{
    static netcfg scratch;
    unsigned      number = 1;

    auto_forget(i);

    // Which of its driver's devices it is, from 1, as Bind numbers them.
    for(wifi_interface *k = interfaces; k < i; k++)
        if(k->device && !base_strcasecmp(k->device->driver, i->device->driver)) number++;

    netif_read_config(&scratch);

    unsigned count  = wifi_autojoin_networks(&scratch, i->device->driver, number, i->saved, NETCFG_MAX_WIFI);
    unsigned others = scratch.wifi_count;

    base_memset(&scratch, 0, sizeof(scratch));
    i->saved_count = count < NETCFG_MAX_WIFI ? count : NETCFG_MAX_WIFI;

    if(i->saved_count)
        klog("wifi", "%s: NET.CFG saves %u network%s to join, after the scan", name_of(i), i->saved_count,
             i->saved_count == 1 ? "" : "s");
    else if(others)
        klog("wifi", "%s: none of NET.CFG's %u Wi-Fi networks is for it: their sections' Bind names another device",
             name_of(i), others);
}

/** Whether the device has joined no network, nor joins one: a round may start. */
static bool auto_idle(const wifi_interface *i)
{
    return !i->joining && !i->joined && !i->net_registered &&
           (i->sta.state == DOS64_WIFI_STATE_DISCONNECTED || i->sta.state == DOS64_WIFI_STATE_FAILED);
}

/** Joins the next saved network heard, not yet tried in this round; or ends the round, saying why. */
static void auto_next(wifi_interface *i)
{
    for(;;)
    {
        int  k = wifi_autojoin_choose(i->saved, i->saved_count, i->saved_tried, &i->table);
        char name[40];

        i->saved_current   = -1;
        i->saved_connected = false;

        if(k < 0)
        {
            if(i->saved_tried)
                klog("wifi", "%s: no other network of NET.CFG's was heard: none joined", name_of(i));
            else
                klog("wifi", "%s: none of NET.CFG's %u network%s was heard", name_of(i), i->saved_count,
                     i->saved_count == 1 ? "" : "s");

            return;
        }

        char passphrase[WIFICFG_PASSPHRASE_MAX + 1];
        int  r;

        i->saved_tried |= 1u << k;
        saved_name(i, k, name, sizeof(name));
        klog("wifi", "%s: joining \"%s\", NET.CFG's network %d of %u", name_of(i), name, k + 1, i->saved_count);

        base_memcpy(passphrase, i->saved[k].passphrase, sizeof(passphrase));
        r = request_join(i, i->saved[k].ssid, i->saved[k].ssid_length, NULL, passphrase, i->saved[k].passphrase_length);
        base_memset(passphrase, 0, sizeof(passphrase));

        if(r == 0)
        {
            i->saved_current = k;
            return;
        }

        klog("wifi", "%s: \"%s\" cannot be joined (error %d): its passphrase in NET.CFG is not one a network takes",
             name_of(i), name, -r);
    }
}

/** A round, when the device is idle, has NET.CFG's networks and no program took it over: after each scan. */
static void auto_round(wifi_interface *i)
{
    if(i->auto_off || !i->saved_count || i->saved_current >= 0 || !auto_idle(i)) return;

    i->saved_tried = 0;
    auto_next(i);
}

/** Follows the join of a saved network at each tick: the next one when it fails, a new round when it is lost. */
static void auto_check(wifi_interface *i)
{
    if(i->auto_off || i->saved_current < 0 || i->joining) return;

    char name[40];

    saved_name(i, i->saved_current, name, sizeof(name));

    if(i->sta.state == DOS64_WIFI_STATE_CONNECTED && !i->saved_connected)
    {
        i->saved_connected = true;
        klog("wifi", "%s: joined \"%s\", from NET.CFG", name_of(i), name);
        return;
    }

    // The connection is torn down at the next tick: then the device may scan.
    if(i->sta.state != DOS64_WIFI_STATE_FAILED || i->joined || i->net_registered) return;

    const char *why = wifi_failure_name(i->sta.failure);

    if(i->saved_connected)
    {
        klog("wifi", "%s: the connection to \"%s\" ended (%s): scanning to join NET.CFG's networks again", name_of(i),
             name, why);
        i->saved_current   = -1;
        i->saved_connected = false;
        start_scan(i);
        return;
    }

    klog("wifi", "%s: \"%s\" not joined (%s): NET.CFG's next network heard is tried", name_of(i), name, why);
    auto_next(i);
}

/** A program joins or leaves: NET.CFG's networks are left to it until the device is added again. */
static void auto_stop(wifi_interface *i, const char *what)
{
    if(i->auto_off || !i->saved_count) return;

    klog("wifi", "%s: a program %s: NET.CFG's networks are not joined again until the device is added again",
         name_of(i), what);
    auto_forget(i);
    i->auto_off = true;
}

static int64_t sys_join(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    const void             *from = (const void *)SYSCALL_ARG1(frame);
    dos64_wifi_join_request join;
    uint32_t                size;
    int64_t                 r = user_read(&size, from, sizeof(size));

    if(r < 0) return r;

    if(size < offsetof(dos64_wifi_join_request, bssid)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    base_memset(&join, 0, sizeof(join));

    if((r = user_read(&join, from, size < sizeof(join) ? size : sizeof(join))) < 0)
    {
        base_memset(&join, 0, sizeof(join));
        return r;
    }

    // The request's copy of the passphrase is wiped by the join, which checks the name and passphrase first.
    int e = join.passphrase_length > WIFI_PASSWORD_MAX
                ? -DOS64_E_INVALID_PARAMETER
                : request_join(i, (const uint8_t *)join.ssid, join.ssid_length, join.bssid, join.passphrase,
                               join.passphrase_length);

    base_memset(&join, 0, sizeof(join));

    if(e < 0) return SYSCALL_ERROR(-e);

    auto_stop(i, "joined a network");
    return 0;
}

static int64_t sys_leave(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    if(i->joining || i->sta.state != DOS64_WIFI_STATE_DISCONNECTED)
    {
        auto_stop(i, "left the network");
        leave(i);
    }

    return 0;
}

static int64_t sys_state(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    const wifi_sta  *s     = &i->sta;
    dos64_wifi_state state = {
        .size           = sizeof(state),
        .state          = s->state,
        .failure        = s->failure,
        .status         = s->status,
        .reason         = s->reason,
        .channel        = s->channel,
        .signal         = s->signal,
        .mhz            = s->mhz,
        .security       = s->security,
        .rate           = s->data_rate,
        .net_index      = net_index_of(i),
        .rx_data        = s->rx_data,
        .tx_data        = s->tx_data,
        .rx_dropped     = s->rx_dropped,
        .decrypt_errors = s->decrypt_errors,
        .replays        = s->replays,
    };

    if(s->state >= DOS64_WIFI_STATE_AUTHENTICATING)
    {
        base_memcpy(state.bssid, s->bssid, 6);
        base_memcpy(state.ssid, s->ssid, s->ssid_length);
        state.ssid_length = s->ssid_length;
    }
    else if(i->joining)
    {
        base_memcpy(state.ssid, i->join_ssid, i->join_ssid_length);
        state.ssid_length = i->join_ssid_length;
    }

    if(s->state == DOS64_WIFI_STATE_CONNECTED) state.connected_ms = (uint32_t)(timer_ticks() - s->connected_at);

    wifi_peer_state(i->device, s, &state);

    void    *to = (void *)SYSCALL_ARG1(frame);
    uint32_t size;
    int64_t  r = user_read(&size, to, sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return user_write(to, &state, size < sizeof(state) ? size : sizeof(state));
}

void wifi_syscalls_init(void)
{
    syscall_register(DOS64_SYS_WIFI_INTERFACE, sys_interface);
    syscall_register(DOS64_SYS_WIFI_SCAN, sys_scan);
    syscall_register(DOS64_SYS_WIFI_SCANNING, sys_scanning);
    syscall_register(DOS64_SYS_WIFI_NETWORKS, sys_networks);
    syscall_register(DOS64_SYS_WIFI_JOIN, sys_join);
    syscall_register(DOS64_SYS_WIFI_LEAVE, sys_leave);
    syscall_register(DOS64_SYS_WIFI_STATE, sys_state);
}
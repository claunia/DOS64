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
 * @brief The kernel's 802.11 layer (D289, D290): the Wi-Fi devices drivers add, their scans, and the system calls.
 *
 * A driver registers each device with dos64k_wifi_register(); the layer names it wlanN, sets its receive filter to take
 * every frame, tunes it to its first channel and scans once. A scan goes through the device's channels from a timer
 * that ticks every SCAN_TICK_MS while a device scans, as scan.c steps: tuning each channel, sending a probe request on
 * it, listening, and at the end tuning back to the channel it was on. Every beacon and probe response the device hands
 * in, scanning or not, goes into its table of networks heard (bss.c). The device's functions may wait, and the layer's
 * deferred work may run while they do: the device's busy flag keeps its steps from overlapping, and its generation
 * tells a step that the device went away while it waited.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <net/addr.h>
#include <net/wifi.h>

#include "core/log.h"
#include "core/syscall.h"
#include "dev/timer.h"
#include "wifi/wifi.h"

#define WIFI_DEVICES 4
#define SCAN_TICK_MS 10

typedef struct
{
    dos64_wifi_device *device;
    unsigned           generation;  ///< Grows as the device goes, so that a step that waited knows.
    bool               busy;        ///< A step calls the device.
    wifi_channel       channels[WIFI_CHANNELS_MAX];
    unsigned           channel_count;
    int                current;  ///< The channel tuned, of channels; -1 for none.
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

    // Counters.
    uint32_t scans;
    uint64_t rx_frames, tx_frames, tx_errors;
} wifi_interface;

static wifi_interface interfaces[WIFI_DEVICES];
static int            timer = -1;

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

/** Sends a broadcast probe request on the channel tuned: false when the device went away meanwhile. */
static bool probe(wifi_interface *i)
{
    dos64_wifi_device *d = i->device;
    uint8_t            frame[128];
    const uint8_t     *rates      = d->rates ? d->rates : wifi_rates_bg;
    unsigned           rate_count = d->rates ? d->rate_count : sizeof(wifi_rates_bg);
    uint8_t            channel    = i->current >= 0 ? i->channels[i->current].number : 0;
    size_t length = wifi_probe_request(frame, sizeof(frame), d->mac, i->sequence, NULL, 0, rates, rate_count, channel);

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

    klog("wifi", "%s: channel %u (%u MHz): %s; %u frames, %u beacons and probe responses, %u of them probe responses",
         name_of(i), c->number, c->mhz, probed, i->scan.frames, i->scan.beacons, i->scan.responses);
}

static void log_network(const wifi_interface *i, const wifi_bss *b, const char *prefix)
{
    char ssid[40], mac[NET_MAC_TEXT], signal[16] = "signal unknown";

    wifi_printable_ssid(b->ssid, b->ssid_length, ssid, sizeof(ssid));

    if(b->signal != DOS64_WIFI_NO_SIGNAL) base_snprintf(signal, sizeof(signal), "%d dBm", b->signal);

    unsigned rate = wifi_bss_max_rate(b);

    klog("wifi", "%s: %s%s channel %u, %s, %s%s, %u%s Mbit/s: \"%s\"%s", name_of(i), prefix,
         net_format_mac(b->bssid, mac), b->channel, signal, wifi_security_name(b->security), b->ht ? ", 802.11n" : "",
         rate / 2, rate & 1 ? ".5" : "", ssid, b->hidden ? " (hidden)" : "");
}

/** Ends a scan: back to the channel before it, with the filter as it was, and the networks heard logged. */
static void finish(wifi_interface *i)
{
    dos64_wifi_device *d          = i->device;
    unsigned           generation = i->generation;
    int                back       = i->before >= 0 ? i->before : 0;

    if(!tune(i, back)) return;

    int r = d->set_filter(d->context, i->filter, i->filter_bssid);

    if(i->generation != generation) return;

    if(r < 0) klog("wifi", "%s: cannot set its receive filter back (error %d)", d->name, -r);

    wifi_bss_expire(&i->table, timer_ticks(), WIFI_BSS_AGE);
    i->scans++;

    klog("wifi", "%s: scan done in %llu ms: %u networks; %u probe requests sent, %u failed; back on channel %u",
         d->name, (unsigned long long)(timer_ticks() - i->started), i->table.count, i->probes - i->probes_failed,
         i->probes_failed, i->channels[back].number);

    for(unsigned n = 0; n < i->table.count; n++) log_network(i, &i->table.entries[n], "");
}

/** Runs the scan's steps that are due on interface @p i. */
static void step(wifi_interface *i)
{
    if(i->busy || !i->scan.running) return;

    unsigned generation = i->generation;

    i->busy = true;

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

/** Stops the timer when no device scans any more. */
static void stop_timer_if_idle(void)
{
    for(int n = 0; n < WIFI_DEVICES; n++)
        if(interfaces[n].device && interfaces[n].scan.running) return;

    if(timer >= 0) dos64k_timer_remove(timer);

    timer = -1;
}

static void tick(void *context)
{
    (void)context;

    for(int n = 0; n < WIFI_DEVICES; n++)
        if(interfaces[n].device) step(&interfaces[n]);

    stop_timer_if_idle();
}

/** Starts a scan of interface @p i, unless one goes on: 0, or a negated DOS64_E_* code. */
static int start_scan(wifi_interface *i)
{
    if(i->scan.running) return 0;

    if(timer < 0 && (timer = dos64k_timer_add(SCAN_TICK_MS, tick, NULL)) < 0)
    {
        int error = timer;

        timer = -1;
        klog("wifi", "%s: no timer to scan with (error %d)", name_of(i), -error);
        return error;
    }

    uint64_t now = timer_ticks();

    // A passive channel is probed when a network was heard on it lately.
    wifi_bss_expire(&i->table, now, WIFI_BSS_AGE);

    for(unsigned n = 0; n < i->channel_count; n++) i->active[n] = wifi_bss_on_channel(&i->table, i->channels[n].number);

    wifi_scan_start(&i->scan, i->channel_count);
    i->before        = i->current;
    i->started       = now;
    i->probes        = 0;
    i->probes_failed = 0;
    klog("wifi", "%s: scanning %u channels", name_of(i), i->channel_count);
    return 0;
}

DOS64_KERNEL_API int dos64k_wifi_register(dos64_wifi_device *device)
{
    if(!device || device->size < sizeof(dos64_wifi_device) || !device->driver || !device->set_channel ||
       !device->set_filter || !device->transmit || !device->channels || device->channel_count == 0)
        return -DOS64_E_INVALID_PARAMETER;

    int index = 0;

    while(index < WIFI_DEVICES && interfaces[index].device) index++;

    if(index == WIFI_DEVICES) return -DOS64_E_TOO_MANY_OPEN;

    wifi_interface *i          = &interfaces[index];
    unsigned        generation = i->generation;

    base_memset(i, 0, sizeof(*i));
    i->generation = generation + 1;
    i->current    = -1;
    i->before     = -1;
    i->filter     = DOS64_WIFI_FILTER_ALL;

    for(unsigned n = 0; n < device->channel_count && n < WIFI_CHANNELS_MAX; n++)
    {
        i->channels[n] = (wifi_channel){device->channels[n].mhz, device->channels[n].number, device->channels[n].flags};
        i->channel_count++;
    }

    base_snprintf(device->name, sizeof(device->name), "wlan%d", index);
    device->index = index;

    char mac[NET_MAC_TEXT];
    int  r = device->start ? device->start(device->context) : 0;

    if(r < 0)
    {
        klog("wifi", "%s (%s, %s): cannot start it, error %d", device->name, device->driver,
             net_format_mac(device->mac, mac), -r);
        return r;
    }

    i->device = device;
    klog("wifi", "%s: %s device %s, %u channels from %u to %u MHz", device->name, device->driver,
         net_format_mac(device->mac, mac), i->channel_count, i->channels[0].mhz, i->channels[i->channel_count - 1].mhz);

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

    if(device->stop) device->stop(device->context);

    base_memset(i, 0, sizeof(*i));
    i->generation = generation + 1;
    stop_timer_if_idle();
    klog("wifi", "%s: taken away", device->name);
}

DOS64_KERNEL_API void dos64k_wifi_receive(dos64_wifi_device *device, const void *frame, size_t length, int signal_dbm,
                                          unsigned mhz)
{
    wifi_interface *i = interface_of(device);

    if(!i || !frame) return;

    i->rx_frames++;

    // The channel it was heard on: the one of that frequency, else the one tuned.
    uint8_t heard = i->current >= 0 ? i->channels[i->current].number : 0;

    for(unsigned n = 0; mhz && n < i->channel_count; n++)
        if(i->channels[n].mhz == mhz) heard = i->channels[n].number;

    wifi_beacon b;
    bool        beacon = wifi_parse_beacon(frame, length, &b);

    wifi_scan_heard(&i->scan, i->channels, beacon, beacon && b.channel ? b.channel : heard);

    if(beacon && b.probe_response && i->scan.running && i->scan.tuned) i->scan.responses++;

    if(!beacon) return;

    int8_t signal = signal_dbm < -128 ? -128 : signal_dbm > 127 ? 127 : (int8_t)signal_dbm;
    int    added  = wifi_bss_add(&i->table, &b, heard, signal, timer_ticks());

    // A scan logs what it heard as it ends; a network heard between scans is logged as it comes.
    if(added >= 0 && !i->scan.running) log_network(i, &i->table.entries[added], "network heard: ");
}

static int64_t sys_interface(syscall_frame *frame)
{
    wifi_interface *i = interface_at(SYSCALL_ARG0(frame));

    if(!i) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_wifi_interface info = {
        .size          = sizeof(info),
        .scanning      = i->scan.running,
        .channel_count = (uint16_t)i->channel_count,
        .net_index     = -1,
        .networks      = i->table.count,
        .scans         = i->scans,
        .rx_frames     = i->rx_frames,
        .tx_frames     = i->tx_frames,
        .tx_errors     = i->tx_errors,
    };

    base_strlcpy(info.name, i->device->name, sizeof(info.name));
    base_strlcpy(info.driver, i->device->driver, sizeof(info.driver));
    base_memcpy(info.mac, i->device->mac, 6);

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
    uint8_t  order[WIFI_BSS_MAX];
    unsigned n = i->table.count;

    for(unsigned k = 0; k < n; k++)
    {
        unsigned at = k;

        while(at > 0 && wifi_bss_compare(&i->table.entries[k], &i->table.entries[order[at - 1]]) < 0)
        {
            order[at] = order[at - 1];
            at--;
        }

        order[at] = (uint8_t)k;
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
            .mhz          = (uint16_t)wifi_channel_mhz(b->channel),
            .security     = b->security,
            .capabilities = b->capabilities,
            .interval     = b->interval,
            .ht           = b->ht,
            .age          = (uint32_t)(now - b->last),
        };

        base_memcpy(w.bssid, b->bssid, 6);
        base_memcpy(w.ssid, b->ssid, b->ssid_length);

        // A channel of the device's gives its frequency, whatever its band.
        for(unsigned c = 0; c < i->channel_count; c++)
            if(i->channels[c].number == b->channel) w.mhz = i->channels[c].mhz;

        int64_t r = user_write(&to[k], &w, sizeof(w));

        if(r < 0) return r;
    }

    return n;
}

void wifi_syscalls_init(void)
{
    syscall_register(DOS64_SYS_WIFI_INTERFACE, sys_interface);
    syscall_register(DOS64_SYS_WIFI_SCAN, sys_scan);
    syscall_register(DOS64_SYS_WIFI_SCANNING, sys_scanning);
    syscall_register(DOS64_SYS_WIFI_NETWORKS, sys_networks);
}
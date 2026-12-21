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
 * @file wifi_cmd.c
 * @brief NET SCAN, NET JOIN and NET LEAVE on the command line, and the join that they and NET SCAN's dialog share.
 *
 * NET SCAN opens its dialog on the console (wifi_ui.c), and prints the networks as a table when its output is
 * redirected or /LIST is given. NET JOIN joins a network by its name, with the passphrase from a file (/KEY:) or asked
 * for without showing it, and prints each phase of the join, then the address DHCP gave; with /SAVE, a network joined
 * is saved in NET.CFG (netcfg.c). NET LEAVE leaves it. The passphrase is wiped once the 802.11 layer has it, and once
 * saved. A join is wifi_join_begin() and wifi_join_step(), which NET.CFG's
 * networks can use as well.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"

#define SCAN_MS 30000  ///< A scan of 2.4, 5 and 6 GHz's channels takes about 16 seconds.
#define STEP_MS 100

int64_t wifi_join_begin(wifi_joining *join, unsigned index, const char *ssid, size_t ssid_length, char *passphrase,
                        size_t passphrase_size)
{
    dos64_wifi_join_request request;
    size_t                  length = strlen(passphrase);

    memset(&request, 0, sizeof(request));
    request.size = sizeof(request);

    if(ssid_length > sizeof(request.ssid)) ssid_length = sizeof(request.ssid);

    if(length > sizeof(request.passphrase)) length = sizeof(request.passphrase);

    memcpy(request.ssid, ssid, ssid_length);
    request.ssid_length = (uint8_t)ssid_length;
    memcpy(request.passphrase, passphrase, length);
    request.passphrase_length = (uint8_t)length;

    int64_t r = dos64_wifi_join(index, &request);

    wifi_wipe(&request, sizeof(request));
    wifi_wipe(passphrase, passphrase_size);

    memset(join, 0, sizeof(*join));
    join->index   = index;
    join->started = dos64_ticks();
    join->phase   = WIFI_PHASE_SEARCHING;
    return r;
}

uint32_t wifi_address(const dos64_wifi_state *state)
{
    dos64_net_interface net = {.size = sizeof(net)};

    if(state->state != DOS64_WIFI_STATE_CONNECTED || state->net_index < 0) return 0;

    return dos64_net_interface_info((unsigned)state->net_index, &net) == 0 ? net.address : 0;
}

wifi_phase wifi_join_step(wifi_joining *join)
{
    join->state.size = sizeof(join->state);

    if(dos64_wifi_state_info(join->index, &join->state) < 0)
    {
        join->phase = WIFI_PHASE_STOPPED;
        return join->phase;
    }

    join->address = wifi_address(&join->state);
    join->phase   = wifi_phase_of(join->state.state, join->address != 0, (uint32_t)(dos64_ticks() - join->started),
                                  join->state.connected_ms);

    // A join that took too long is stopped, so that the card does not go on with it.
    if(join->phase == WIFI_PHASE_TIMED_OUT) dos64_wifi_leave(join->index);

    return join->phase;
}

int64_t wifi_scan_wait(unsigned index, bool (*stop)(void *context, unsigned waited_ms), void *context)
{
    int64_t r = dos64_wifi_scan(index);

    if(r < 0) return r;

    for(unsigned waited = 0; waited < SCAN_MS; waited += STEP_MS)
    {
        if((r = dos64_wifi_scanning(index)) <= 0) return r;

        if(stop && stop(context, waited)) return 0;

        dos64_sleep(STEP_MS);
    }

    return 0;
}

unsigned wifi_heard(unsigned index, wifi_entry *entries, unsigned max)
{
    static dos64_wifi_network networks[WIFI_NETWORKS_MAX];
    int64_t                   count = dos64_wifi_networks(index, networks, WIFI_NETWORKS_MAX);

    if(count <= 0) return 0;

    return wifi_group(networks, count < WIFI_NETWORKS_MAX ? (unsigned)count : WIFI_NETWORKS_MAX, entries, max);
}

bool wifi_joined(unsigned index, dos64_wifi_state *state)
{
    memset(state, 0, sizeof(*state));
    state->size = sizeof(*state);

    if(dos64_wifi_state_info(index, state) < 0) return false;

    return state->state >= DOS64_WIFI_STATE_SEARCHING && state->state <= DOS64_WIFI_STATE_CONNECTED;
}

/**
 * The Wi-Fi interface @p name names, by its number from 0 or its name, as wlan0; the first without a name. Its index,
 * with @p info, or -1 once said why.
 */
static int interface_of(const char *name, dos64_wifi_interface *info)
{
    unsigned count = 0;

    for(;; count++)
    {
        info->size = sizeof(*info);

        if(dos64_wifi_interface_info(count, info) < 0) break;
    }

    if(!count)
    {
        puts("No Wi-Fi interface: is its driver loaded?");
        return -1;
    }

    for(unsigned i = 0; i < count; i++)
    {
        info->size = sizeof(*info);

        if(dos64_wifi_interface_info(i, info) < 0) break;

        bool number = name && name[0] >= '0' && name[0] <= '9' && (unsigned)atoi(name) == i;

        if(!name || number || !dos64_stricmp(name, info->name)) return (int)i;
    }

    printf("Error: there is no Wi-Fi interface %s.\n", name);
    return -1;
}

/** The value of a switch, after its colon, or NULL. */
static const char *value_of(const char *argument)
{
    const char *colon = strchr(argument, ':');

    return colon ? colon + 1 : NULL;
}

/** Prints the networks heard as a table, @p state's marked when it has joined it. */
static void print_table(unsigned index, const dos64_wifi_state *state, bool joined)
{
    static wifi_entry entries[WIFI_NETWORKS_MAX];
    unsigned          count  = wifi_heard(index, entries, WIFI_NETWORKS_MAX);
    bool              marked = false;
    char              line[128];

    wifi_heading(line, sizeof(line), 0, false);
    printf("\n%s\n-------------------------------------------------------------------------------\n", line);

    for(unsigned i = 0; i < count; i++)
    {
        bool mark = joined && wifi_is_named(&entries[i], state->ssid, state->ssid_length);

        marked |= mark;
        wifi_line(&entries[i], mark, '#', '.', line, sizeof(line));
        puts(line);
    }

    if(!count)
        puts("There are no entries in the list.");
    else
        printf("%u network%s heard.%s\n", count, count == 1 ? "" : "s", marked ? " * marks the network joined." : "");
}

/** A network's name, as NET shows it. */
static void name_of(const dos64_wifi_state *state, char out[33]) { wifi_name(state->ssid, state->ssid_length, out); }

int net_scan(int argc, char **argv)
{
    const char *name  = NULL;
    bool        table = false;

    for(int i = 0; i < argc; i++)
        if(option(argv[i], "LIST") || option(argv[i], "L"))
            table = true;
        else if(argv[i][0] == '/' || argv[i][0] == '-' || name)
        {
            puts("Error: the syntax of this command is NET SCAN [interface] [/LIST]");
            return 1;
        }
        else
            name = argv[i];

    dos64_wifi_interface info;
    int                  index = interface_of(name, &info);

    if(index < 0) return 1;

    if(!table && dos64_is_console(1))
    {
        int r = wifi_dialog((unsigned)index, &info);

        if(r >= 0) return r;
    }

    dos64_wifi_state state;
    bool             joined = wifi_joined((unsigned)index, &state);
    char             line[256], network[33];

    if(joined)
    {
        name_of(&state, network);
        snprintf(line, sizeof(line),
                 "%s has joined %s: it cannot scan for other networks until it leaves it (NET LEAVE). These are the "
                 "networks heard lately.",
                 info.name, network);
        print_wrapped(line);
    }
    else
    {
        printf("Scanning with %s, %s...\n", info.name, info.driver);

        int64_t r = wifi_scan_wait((unsigned)index, NULL, NULL);

        if(r < 0)
        {
            printf("Error: %s cannot scan: error %lld.\n", info.name, (long long)-r);
            return 1;
        }
    }

    print_table((unsigned)index, &state, joined);
    puts("The command completed successfully.");
    return 0;
}

/** Reads the passphrase: the first line of @p path, without its line end. False when it cannot be read. */
static bool read_passphrase(const char *path, char *out, size_t size)
{
    FILE *file = fopen(path, "rb");

    if(!file) return false;

    char line[128];
    bool read = fgets(line, sizeof(line), file) != NULL;

    fclose(file);

    if(read)
    {
        size_t n = strcspn(line, "\r\n");

        if(n >= size) n = size - 1;

        memcpy(out, line, n);
        out[n] = '\0';
    }

    wifi_wipe(line, sizeof(line));
    return read;
}

/** Whether Esc was pressed at the console. */
static bool escape_pressed(void)
{
    while(dos64_console_status() > 0)
    {
        int64_t key = dos64_console_read(0);

        if(key == 0) dos64_console_read(0);  // An extended key's second half.

        if(key == 27) return true;
    }

    return false;
}

int net_join(int argc, char **argv)
{
    const char *ssid = NULL, *key = NULL, *interface = NULL;
    bool        ask = false, save = false;

    for(int i = 0; i < argc; i++)
    {
        const char *a = argv[i];

        if(option(a, "KEY") && value_of(a) && *value_of(a))
            key = value_of(a);
        else if(option(a, "PASSWORD") && value_of(a) && !strcmp(value_of(a), "?"))
            ask = true;
        else if(option(a, "INTERFACE") && value_of(a) && *value_of(a))
            interface = value_of(a);
        else if(option(a, "SAVE") && !value_of(a))
            save = true;
        else if(a[0] == '/' || a[0] == '-' || ssid)
        {
            puts("Error: the syntax of this command is\n"
                 "NET JOIN network [/KEY:file | /PASSWORD:?] [/INTERFACE:n] [/SAVE]");
            return 1;
        }
        else
            ssid = a;
    }

    if(!ssid)
    {
        puts("Error: name the network, as NET JOIN network.");
        return 1;
    }

    size_t ssid_length = strlen(ssid);

    if(!ssid_length || ssid_length > 32)
    {
        puts("Error: a network's name has 1 to 32 characters.");
        return 1;
    }

    dos64_wifi_interface info;
    int                  index = interface_of(interface, &info);

    if(index < 0) return 1;

    // The network's security, from the networks heard, scanned for first when it is not among them.
    static wifi_entry entries[WIFI_NETWORKS_MAX];
    dos64_wifi_state  state;
    unsigned          count = wifi_heard((unsigned)index, entries, WIFI_NETWORKS_MAX);
    int               k     = wifi_find(entries, count, ssid, (unsigned)ssid_length);

    if(k < 0 && !wifi_joined((unsigned)index, &state))
    {
        printf("Scanning with %s, %s...\n", info.name, info.driver);
        wifi_scan_wait((unsigned)index, NULL, NULL);
        count = wifi_heard((unsigned)index, entries, WIFI_NETWORKS_MAX);
        k     = wifi_find(entries, count, ssid, (unsigned)ssid_length);
    }

    unsigned security = k >= 0 ? entries[k].network.security : 0;
    char     line[256];

    if(k >= 0 && !wifi_joinable(security))
    {
        snprintf(line, sizeof(line),
                 "Error: %s uses %s, which DOS64 cannot join yet: it joins open, WPA2, WPA2/WPA3 and WPA3 networks.",
                 ssid, wifi_security_name(security));
        print_wrapped(line);
        return 4;
    }

    // A network not heard is joined with a passphrase when one is given; the 802.11 layer searches for it.
    bool needs = k >= 0 ? security != 0 : key || ask;
    char passphrase[WIFI_PASSPHRASE_SIZE];

    passphrase[0] = '\0';

    if(needs)
    {
        if(key && !read_passphrase(key, passphrase, sizeof(passphrase)))
        {
            printf("Error: the passphrase cannot be read from %s.\n", key);
            return 1;
        }

        if(!key)
        {
            snprintf(line, sizeof(line), "Type the passphrase of %s", ssid);
            ask_password(line, passphrase, sizeof(passphrase));
        }

        if(!wifi_passphrase_fits(passphrase, k >= 0 ? security : 0))
        {
            wifi_wipe(passphrase, sizeof(passphrase));
            printf("Error: a passphrase of this network has %s\n", wifi_passphrase_rule(k >= 0 ? security : 0));
            return 1;
        }
    }
    else if(key || ask)
        printf("%s is an open network: no passphrase is used.\n", ssid);

    // What /SAVE keeps, checked before the join, as the passphrase is wiped by it.
    wificfg_network saved;

    if(save && !wifi_network_of(ssid, ssid_length, passphrase, &saved))
    {
        wifi_wipe(passphrase, sizeof(passphrase));
        puts("Error: NET.CFG cannot save a network whose name or passphrase has a control character.");
        return 1;
    }

    char kept[WIFI_PASSPHRASE_SIZE];

    memcpy(kept, passphrase, sizeof(kept));
    wifi_wipe(&saved, sizeof(saved));
    printf("Joining %s with %s. Esc stops.\n", ssid, info.name);

    wifi_joining join;
    int64_t      r = wifi_join_begin(&join, (unsigned)index, ssid, ssid_length, passphrase, sizeof(passphrase));

    if(r < 0)
    {
        wifi_wipe(kept, sizeof(kept));
        printf("Error: %s cannot join %s: error %lld.\n", info.name, ssid, (long long)-r);
        return 1;
    }

    int        last = -1;
    wifi_phase phase;

    for(;;)
    {
        phase = wifi_join_step(&join);

        if(phase >= WIFI_PHASE_DONE) break;

        if((int)phase != last)
        {
            puts(wifi_phase_text(phase));
            last = (int)phase;
        }

        if(escape_pressed())
        {
            dos64_wifi_leave((unsigned)index);
            phase = WIFI_PHASE_STOPPED;
            break;
        }

        dos64_sleep(STEP_MS);
    }

    char why[160], address[16];

    switch(phase)
    {
        case WIFI_PHASE_DONE:
            wifi_ipv4(join.address, address);
            printf("%s joined %s: its address is %s.\n", info.name, ssid, address);
            break;
        case WIFI_PHASE_NO_ADDRESS:
            snprintf(line, sizeof(line),
                     "%s joined %s, but DHCP gave no address in %u seconds: IPCONFIG shows it once "
                     "it comes.",
                     info.name, ssid, WIFI_DHCP_MS / 1000);
            print_wrapped(line);
            break;
        case WIFI_PHASE_FAILED:
            wifi_failure_text(join.state.failure, join.state.status, join.state.reason, why, sizeof(why));
            snprintf(line, sizeof(line), "Error: %s could not join %s. %s", info.name, ssid, why);
            print_wrapped(line);
            break;
        case WIFI_PHASE_TIMED_OUT:
            snprintf(line, sizeof(line), "Error: %s could not join %s: it did not connect in %u seconds.", info.name,
                     ssid, WIFI_JOIN_MS / 1000);
            print_wrapped(line);
            break;
        default:
            printf("Error: %s stopped joining %s.\n", info.name, ssid);
            break;
    }

    // A network joined is saved; one that could not be joined is not.
    if(save && (phase == WIFI_PHASE_DONE || phase == WIFI_PHASE_NO_ADDRESS))
    {
        char why[256];

        if(!wifi_save((unsigned)index, &info, ssid, ssid_length, kept, why, sizeof(why)))
        {
            wifi_wipe(kept, sizeof(kept));
            snprintf(line, sizeof(line), "Error: %s", why);
            print_wrapped(line);
            return 1;
        }

        print_wrapped(why);
    }
    else if(save)
        puts("The network was not saved in NET.CFG, as it was not joined.");

    wifi_wipe(kept, sizeof(kept));

    if(phase == WIFI_PHASE_DONE) puts("The command completed successfully.");

    return wifi_exit_code(phase, join.state.failure);
}

int net_leave(int argc, char **argv)
{
    const char *interface = NULL;

    for(int i = 0; i < argc; i++)
        if(option(argv[i], "INTERFACE") && value_of(argv[i]) && *value_of(argv[i]))
            interface = value_of(argv[i]);
        else
        {
            puts("Error: the syntax of this command is NET LEAVE [/INTERFACE:n]");
            return 1;
        }

    dos64_wifi_interface info;
    int                  index = interface_of(interface, &info);

    if(index < 0) return 1;

    dos64_wifi_state state;
    char             network[33];

    if(!wifi_joined((unsigned)index, &state))
    {
        printf("%s has joined no network.\n", info.name);
        puts("The command completed successfully.");
        return 0;
    }

    int64_t r = dos64_wifi_leave((unsigned)index);

    if(r < 0)
    {
        printf("Error: %s cannot leave its network: error %lld.\n", info.name, (long long)-r);
        return 1;
    }

    name_of(&state, network);
    printf("%s left %s.\n", info.name, network);
    puts("The command completed successfully.");
    return 0;
}
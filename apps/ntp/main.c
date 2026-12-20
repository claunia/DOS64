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
 * @file main.c
 * @brief NTP.EXE: sets the clock from a time server with SNTP, once or, resident, at an interval (D254).
 *
 *     NTP [server[:port] ...] [/N] [/Q]
 *     NTP [server[:port] ...] /R[:minutes] [/Q]
 *     NTP /S | /U
 *
 * The servers are the ones given; else the DHCP lease's (option 42), then \DOS64\NTP.INI's, or, without it, the same
 * public servers it comes with.
 * Each is asked in turn until one answers with the time. The clock keeps local time in the zone CONFIG.SYS's TZ=
 * gives (UTC without it). Resident, a timer hook asks again at the interval, with a non-blocking socket, never
 * waiting; the NTP multiplex service gives its state to /S and unloads it for /U.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "sntp.h"
#include "tz.h"

#define SERVICE       "NTP"
#define SIGNATURE     0x4E54
#define MAX_SERVERS   12
#define ANSWER_MS     2000    ///< How long a server has to answer.
#define RETRY_MS      300000  ///< When no server answered, resident: try again in five minutes.
#define DEFAULT_EVERY 60      ///< Minutes between two times resident.
#define MOST_EVERY    10080   ///< A week.

/** The servers NTP.INI comes with, for when it is not there: the NTP Pool's, and Cloudflare's. */
#define DEFAULT_SERVERS "0.pool.ntp.org 1.pool.ntp.org 2.pool.ntp.org 3.pool.ntp.org time.cloudflare.com"

enum
{
    NTP_INSTALLED,  ///< Returns SIGNATURE.
    NTP_STATUS,     ///< Fills the ntp_status the argument points at.
    NTP_UNLOAD,
};

typedef struct
{
    char     name[64];
    uint32_t address;
    uint16_t port;
} server;

/** What the resident part tells /S. */
typedef struct
{
    uint32_t minutes;
    uint32_t servers;
    uint8_t  synced;
    int64_t  synced_ago_ms;
    int64_t  offset_us, delay_us;
    char     server[80];
    char     last_error[96];
    int64_t  next_in_ms;
} ntp_status;

typedef enum
{
    STEP_GOING,
    STEP_SET,
    STEP_FAILED
} step_result;

static struct
{
    server   servers[MAX_SERVERS];
    int      count, at;
    int64_t  socket;
    bool     waiting, set_clock, quiet;
    uint64_t transmit;
    int64_t  sent_us, deadline_ms;
    tz_zone  zone;

    // The last result.
    bool    synced;
    int64_t synced_ms, offset_us, delay_us, server_time_us;
    char    answered[80], error[96];

    // Resident.
    uint32_t minutes;
    int64_t  next_ms;
    bool     busy;
} ntp = {.socket = -1, .set_clock = true};

static void usage(void)
{
    printf("Sets the clock from a time server on the network, once or at an interval.\n\n"
           "NTP [server[:port] ...] [/N] [/Q]\n"
           "NTP [server[:port] ...] /R[:minutes] [/Q]\n"
           "NTP /S | /U\n\n"
           "  server     A time server's name or address; port 123 unless given.\n"
           "  /N         Shows the server's time and how far the clock is from it,\n"
           "             without setting the clock.\n"
           "  /R:minutes Sets the clock now and stays resident, setting it again at\n"
           "             that interval (60 minutes unless given).\n"
           "  /S         Shows what the resident NTP did last.\n"
           "  /U         Unloads the resident NTP.\n"
           "  /Q         Says only what went wrong.\n\n"
           "Without servers, the DHCP lease's, then those of \\DOS64\\NTP.INI. The\n"
           "time zone is CONFIG.SYS's TZ=, UTC without it.\n");
}

// ----- The clock

/** The clock's local time, in microseconds since 1970. */
static int64_t clock_local_us(void)
{
    dos64_time t;

    dos64_get_time(&t);

    return (tz_days(t.year, t.month, t.day) * 86400 + t.hour * 3600 + t.minute * 60 + t.second) * 1000000 +
           t.hundredths * 10000;
}

/** A time in microseconds since 1970 as a date and time. */
static dos64_time as_time(int64_t us)
{
    int64_t    seconds = us >= 0 ? us / 1000000 : (us - 999999) / 1000000;
    int64_t    days    = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400;
    int64_t    within  = seconds - days * 86400;
    int        year, month, day;
    dos64_time t;

    tz_date(days, &year, &month, &day);
    t.year       = (uint16_t)year;
    t.month      = (uint8_t)month;
    t.day        = (uint8_t)day;
    t.hour       = (uint8_t)(within / 3600);
    t.minute     = (uint8_t)(within / 60 % 60);
    t.second     = (uint8_t)(within % 60);
    t.hundredths = (uint8_t)((us - seconds * 1000000) / 10000);
    return t;
}

/** UTC microseconds as local ones, in the zone. */
static int64_t local_of(int64_t utc_us)
{
    int64_t seconds = utc_us >= 0 ? utc_us / 1000000 : (utc_us - 999999) / 1000000;

    return (tz_local(&ntp.zone, seconds) - seconds) * 1000000 + utc_us;
}

static int64_t utc_of(int64_t local_us)
{
    int64_t seconds = local_us >= 0 ? local_us / 1000000 : (local_us - 999999) / 1000000;

    return (tz_utc_of(&ntp.zone, seconds) - seconds) * 1000000 + local_us;
}

static void format_time(int64_t local_us, char *out, size_t size)
{
    dos64_time t = as_time(local_us);

    snprintf(out, size, "%04u-%02u-%02u %02u:%02u:%02u.%02u", t.year, t.month, t.day, t.hour, t.minute, t.second,
             t.hundredths);
}

/** "3.52 s ahead", "1 h 2 min 0.10 s behind". */
static void format_offset(int64_t us, char *out, size_t size)
{
    // The clock's error is the opposite of the correction.
    const char *way = us < 0 ? "ahead" : "behind";
    uint64_t    a   = (uint64_t)(us < 0 ? -us : us);
    uint64_t    h = a / 3600000000ull, m = a / 60000000ull % 60, cs = a % 60000000ull / 10000;
    size_t      n = 0;

    if(h) n += (size_t)snprintf(out + n, size - n, "%llu h ", (unsigned long long)h);
    if(h || m) n += (size_t)snprintf(out + n, size - n, "%llu min ", (unsigned long long)m);

    snprintf(out + n, size - n, "%llu.%02llu s %s", (unsigned long long)(cs / 100), (unsigned long long)(cs % 100),
             way);
}

// ----- The exchange

static void say_error(const char *format, const char *a, const char *b)
{ snprintf(ntp.error, sizeof(ntp.error), format, a, b); }

/** "name (a.b.c.d)", with ":port" when it is not 123. */
static void server_text(const server *s, char *out, size_t size)
{
    uint32_t a = s->address;
    int      n = snprintf(out, size, "%s (%u.%u.%u.%u", s->name, a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);

    if(n > 0 && (size_t)n < size) snprintf(out + n, size - (size_t)n, s->port == SNTP_PORT ? ")" : ":%u)", s->port);
}

/** Sets the clock from an answer that came at local monotonic time @p received_us. */
static void apply(const sntp_result *r, int64_t received_us)
{
    int64_t utc_now = r->server_us + (dos64_microseconds() - received_us);
    int64_t before  = utc_of(clock_local_us());

    ntp.offset_us      = utc_now - before;
    ntp.delay_us       = r->delay_us;
    ntp.server_time_us = utc_now;
    ntp.synced         = true;
    ntp.synced_ms      = dos64_ticks();

    if(ntp.set_clock)
    {
        // The time as it is now, a little after the answer came.
        dos64_time t = as_time(local_of(r->server_us + (dos64_microseconds() - received_us)));

        dos64_set_time(&t);
    }

    server_text(&ntp.servers[ntp.at], ntp.answered, sizeof(ntp.answered));
}

/** Takes what came on the socket: true when it was the answer, and the time is taken. */
static bool take_answers(void)
{
    uint8_t        message[96];
    dos64_net_peer from;
    int64_t        n;

    while((n = dos64_receive_from(ntp.socket, message, sizeof(message), &from)) >= 0)
    {
        int64_t       received = dos64_microseconds();
        const server *s        = &ntp.servers[ntp.at];
        sntp_result   r;

        if(from.address != s->address || from.port != s->port) continue;

        sntp_status status = sntp_answer(message, (size_t)n, ntp.transmit, ntp.sent_us, received, &r);

        // An answer to an earlier request, or a forged one: the right one may still come.
        if(status == SNTP_NOT_OURS) continue;

        if(status == SNTP_OK)
        {
            apply(&r, received);
            return true;
        }

        char text[80];

        server_text(s, text, sizeof(text));

        if(status == SNTP_KISS)
            say_error("%s says to go away (%s)", text, r.kiss);
        else
            say_error("%s answers %s", text, sntp_status_text(status));

        ntp.waiting = false;
        ntp.at++;
        return false;
    }

    return false;
}

/** One step of asking the servers in turn; called again until it is no longer STEP_GOING. */
static step_result step(void)
{
    int64_t now = dos64_ticks();

    if(!ntp.waiting)
    {
        if(ntp.at >= ntp.count) return STEP_FAILED;

        uint8_t       request[SNTP_MESSAGE];
        const server *s = &ntp.servers[ntp.at];

        // What the clock thinks the time is: the answer gives it back, which is how it is told from others.
        ntp.transmit = sntp_from_unix(utc_of(clock_local_us())) ^ (uint64_t)(dos64_microseconds() & 0xFFFFF);
        sntp_request(request, ntp.transmit);
        ntp.sent_us = dos64_microseconds();

        if(dos64_send_to(ntp.socket, request, sizeof(request), s->address, s->port) < 0)
        {
            char text[80];

            server_text(s, text, sizeof(text));
            say_error("%s cannot be reached%s", text, "");
            ntp.at++;
            return STEP_GOING;
        }

        ntp.waiting     = true;
        ntp.deadline_ms = now + ANSWER_MS;
        return STEP_GOING;
    }

    if(take_answers())
    {
        ntp.waiting = false;
        return STEP_SET;
    }

    if(ntp.waiting && now >= ntp.deadline_ms)
    {
        char text[80];

        server_text(&ntp.servers[ntp.at], text, sizeof(text));
        say_error("%s did not answer%s", text, "");
        ntp.waiting = false;
        ntp.at++;
    }

    return STEP_GOING;
}

static bool open_socket(void)
{
    if(ntp.socket >= 0) return true;

    ntp.socket = dos64_socket(DOS64_SOCKET_DATAGRAM);

    if(ntp.socket < 0 || dos64_bind(ntp.socket, 0) < 0 ||
       dos64_set_socket_option(ntp.socket, DOS64_SOCKET_NONBLOCKING, 1) < 0)
    {
        if(ntp.socket >= 0) dos64_close_socket(ntp.socket);

        ntp.socket = -1;
        return false;
    }

    return true;
}

// ----- The servers

/** Adds "name[:port]", each address DNS gives for it; false when it has none. */
static bool add_server(const char *text)
{
    char     name[64];
    uint16_t port  = SNTP_PORT;
    char    *colon = NULL;

    snprintf(name, sizeof(name), "%s", text);

    if((colon = strrchr(name, ':')))
    {
        unsigned long p = strtoul(colon + 1, NULL, 10);

        if(!p || p > 65535) return false;

        port   = (uint16_t)p;
        *colon = '\0';
    }

    uint32_t addresses[4];
    int64_t  found = dos64_net_resolve(name, addresses, 4);

    for(int64_t i = 0; i < found && ntp.count < MAX_SERVERS; i++)
    {
        server *s = &ntp.servers[ntp.count++];

        snprintf(s->name, sizeof(s->name), "%s", name);
        s->address = addresses[i];
        s->port    = port;
    }

    return found > 0;
}

/** The lease's servers (option 42), of every card. */
static void add_dhcp_servers(void)
{
    for(unsigned i = 0; ntp.count < MAX_SERVERS; i++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(i, &info) < 0) break;

        for(int n = 0; n < 3 && info.ntp[n] && ntp.count < MAX_SERVERS; n++)
        {
            server *s = &ntp.servers[ntp.count++];

            snprintf(s->name, sizeof(s->name), "DHCP's");
            s->address = info.ntp[n];
            s->port    = SNTP_PORT;
        }
    }
}

static bool network_up(void)
{
    for(unsigned i = 0;; i++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(i, &info) < 0) return false;
        if(info.address) return true;
    }
}

/** \DOS64\NTP.INI's [ntp] servers= and interval=; false when there is no NTP.INI. */
static bool read_settings(char *servers, size_t size, uint32_t *minutes)
{
    const char *comspec = getenv("COMSPEC");
    char        path[64], line[256];
    bool        section = false;

    snprintf(path, sizeof(path), "%c:\\DOS64\\NTP.INI", comspec && comspec[1] == ':' ? comspec[0] : 'C');

    FILE *f = fopen(path, "r");

    if(!f) return false;

    while(fgets(line, sizeof(line), f))
    {
        char *s = line, *end = line + strlen(line);

        while(end > s && isspace((unsigned char)end[-1])) *--end = '\0';
        while(isspace((unsigned char)*s)) s++;

        if(*s == ';' || !*s) continue;

        if(*s == '[')
        {
            section = !dos64_strnicmp(s, "[ntp]", 5);
            continue;
        }

        char *equals = strchr(s, '=');

        if(!section || !equals) continue;

        *equals = '\0';

        for(char *k = equals; k > s && isspace((unsigned char)k[-1]);) *--k = '\0';

        char *value = equals + 1;

        while(isspace((unsigned char)*value)) value++;

        if(!dos64_stricmp(s, "servers"))
            snprintf(servers, size, "%s", value);
        else if(!dos64_stricmp(s, "interval") && *minutes == 0)
            *minutes = (uint32_t)strtoul(value, NULL, 10);
    }

    fclose(f);
    return true;
}

// ----- Resident

static uint64_t timer_hook(void *context, uint64_t tick)
{
    (void)context;
    (void)tick;

    if(ntp.busy) return 0;

    ntp.busy    = true;
    int64_t now = dos64_ticks();

    if(!ntp.waiting && ntp.at == 0 && now < ntp.next_ms)
    {
        ntp.busy = false;
        return 0;
    }

    step_result r = step();

    if(r != STEP_GOING)
    {
        char text[160], offset[48];

        if(r == STEP_SET)
        {
            format_offset(ntp.offset_us, offset, sizeof(offset));
            snprintf(text, sizeof(text), "clock set from %s, it was %s", ntp.answered, offset);
            ntp.error[0] = '\0';
        }
        else
            snprintf(text, sizeof(text), "no server gave the time: %s", ntp.error);

        dos64_log("ntp", text);

        uint64_t every = (uint64_t)ntp.minutes * 60000;

        ntp.next_ms = now + (int64_t)(r == STEP_SET || every < RETRY_MS ? every : RETRY_MS);
        ntp.at      = 0;
    }

    ntp.busy = false;
    return 0;
}

static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;

    switch(function)
    {
        case NTP_INSTALLED:
            return SIGNATURE;
        case NTP_STATUS:
        {
            ntp_status *s   = (ntp_status *)argument;
            int64_t     now = dos64_ticks();

            memset(s, 0, sizeof(*s));
            s->minutes       = ntp.minutes;
            s->servers       = (uint32_t)ntp.count;
            s->synced        = ntp.synced;
            s->synced_ago_ms = now - ntp.synced_ms;
            s->offset_us     = ntp.offset_us;
            s->delay_us      = ntp.delay_us;
            s->next_in_ms    = ntp.next_ms > now ? ntp.next_ms - now : 0;
            snprintf(s->server, sizeof(s->server), "%s", ntp.answered);
            snprintf(s->last_error, sizeof(s->last_error), "%s", ntp.error);
            return 0;
        }
        case NTP_UNLOAD:
            if(ntp.socket >= 0) dos64_close_socket(ntp.socket);

            ntp.socket = -1;
            dos64_log("ntp", "unloaded");
            return dos64_release_resident();
        default:
            return -1;
    }
}

static int show_status(void)
{
    ntp_status s;

    if(dos64_service_call(SERVICE, NTP_STATUS, (uint64_t)&s) < 0)
    {
        printf("NTP is not resident.\n");
        return 1;
    }

    printf("NTP is resident: it sets the clock every %u minutes from %u server%s.\n", s.minutes, s.servers,
           s.servers == 1 ? "" : "s");

    if(s.synced)
    {
        char offset[48];

        format_offset(s.offset_us, offset, sizeof(offset));
        printf("Last set %lld minutes ago from %s; the clock was %s.\n", (long long)(s.synced_ago_ms / 60000), s.server,
               offset);
    }

    if(s.last_error[0]) printf("Last time no server gave the time: %s.\n", s.last_error);

    printf("Next in %lld minutes.\n", (long long)((s.next_in_ms + 59999) / 60000));
    return 0;
}

// ----- The program

int main(int argc, char **argv)
{
    bool     resident = false, status = false, unload = false;
    uint32_t minutes      = 0;
    char     servers[256] = "";
    int      named        = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            named++;
            continue;
        }

        char letter = (char)toupper((unsigned char)a[1]);

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(letter == 'N' && !a[2])
            ntp.set_clock = false;
        else if(letter == 'Q' && !a[2])
            ntp.quiet = true;
        else if(letter == 'S' && !a[2])
            status = true;
        else if(letter == 'U' && !a[2])
            unload = true;
        else if(letter == 'R' && (!a[2] || a[2] == ':'))
        {
            resident = true;

            if(a[2])
            {
                char         *end;
                unsigned long m = strtoul(a + 3, &end, 10);

                if(*end || !m || m > MOST_EVERY)
                {
                    printf("Invalid interval - %s: from 1 to %u minutes.\n", a + 3, MOST_EVERY);
                    return 2;
                }

                minutes = (uint32_t)m;
            }
        }
        else
        {
            printf("Invalid switch - %s\n", a);
            return 2;
        }
    }

    bool installed = dos64_service_call(SERVICE, NTP_INSTALLED, 0) == SIGNATURE;

    if(status) return show_status();

    if(unload)
    {
        if(!installed)
        {
            printf("NTP is not resident.\n");
            return 1;
        }

        dos64_service_call(SERVICE, NTP_UNLOAD, 0);
        printf("NTP is unloaded.\n");
        return 0;
    }

    if(resident && installed)
    {
        printf("NTP is already resident: NTP /S shows it, NTP /U unloads it.\n");
        return 1;
    }

    // The zone CONFIG.SYS gave.
    dos64_config_info config = {.size = sizeof(config)};

    tz_utc(&ntp.zone);

    if(dos64_syscall(DOS64_SYS_CONFIG_INFO, (uint64_t)&config, 0, 0, 0, 0, 0) >= 0 && config.time_zone[0] &&
       !tz_parse(config.time_zone, &ntp.zone))
        printf("CONFIG.SYS's time zone, TZ=%s, is not one: the clock is set to UTC.\n", config.time_zone);

    if(!network_up())
    {
        printf("No network card has an address: load its driver, and see IPCONFIG.\n");
        return 2;
    }

    // Without NTP.INI, the servers it comes with.
    if(!read_settings(servers, sizeof(servers), &minutes)) snprintf(servers, sizeof(servers), "%s", DEFAULT_SERVERS);

    if(named)
    {
        for(int i = 1; i < argc; i++)
            if(argv[i][0] != '/' && !add_server(argv[i])) printf("%s cannot be found.\n", argv[i]);
    }
    else
    {
        // The lease's first, which are usually the nearest, then the list's.
        char *list = servers, *token;

        add_dhcp_servers();

        while((token = strtok(list, " ,\t")))
        {
            list = NULL;

            if(!add_server(token) && !ntp.quiet) printf("%s cannot be found.\n", token);
        }
    }

    if(!ntp.count)
    {
        printf("No time server can be found.\n");
        return 1;
    }

    if(!open_socket())
    {
        printf("A socket cannot be opened.\n");
        return 2;
    }

    step_result r;

    while((r = step()) == STEP_GOING) dos64_sleep(10);

    char when[40], offset[48];

    if(r == STEP_SET)
    {
        // The zone's name in force at the server's time: summer time's when it is.
        const char *zone = tz_is_dst(&ntp.zone, ntp.server_time_us / 1000000) ? ntp.zone.dst_name : ntp.zone.std_name;

        format_time(local_of(ntp.server_time_us), when, sizeof(when));
        format_offset(ntp.offset_us, offset, sizeof(offset));

        if(!ntp.set_clock)
            printf("%s gives %s %s: the clock is %s, and is not changed.\n", ntp.answered, when, zone, offset);
        else if(!ntp.quiet)
            printf("Clock set to %s %s from %s; it was %s.\n", when, zone, ntp.answered, offset);
    }
    else
        printf("No server gave the time: %s.\n", ntp.error);

    if(!resident)
    {
        dos64_close_socket(ntp.socket);
        return r == STEP_SET ? 0 : 1;
    }

    ntp.minutes  = minutes ? (minutes > MOST_EVERY ? MOST_EVERY : minutes) : DEFAULT_EVERY;
    ntp.at       = 0;
    ntp.waiting  = false;
    ntp.error[0] = '\0';
    ntp.next_ms =
        dos64_ticks() +
        (int64_t)(r == STEP_SET || (uint64_t)ntp.minutes * 60000 < RETRY_MS ? (uint64_t)ntp.minutes * 60000 : RETRY_MS);

    if(dos64_hook(DOS64_HOOK_TIMER, (void *)timer_hook, NULL) <= 0 ||
       dos64_service_add(SERVICE, (void *)service, NULL) < 0)
    {
        printf("NTP cannot stay resident.\n");
        return 2;
    }

    if(!ntp.quiet) printf("NTP is resident: it sets the clock every %u minutes.\n", ntp.minutes);

    dos64_log("ntp", "resident");
    dos64_keep_resident(r == STEP_SET ? 0 : 1, 0);
}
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
 * @file serial.c
 * @brief CONFIGURE's Serial ports category: each serial port's speed, framing, flow control and timeout, MODE COMn in
 * AUTOEXEC.BAT; and QEMU's guest agent, QEMUGA in AUTOEXEC.BAT, on the virtio console port or a serial port (D401).
 *
 * A page for each port the kernel finds, but COM1 while the kernel's log is to write to it (D068, D262), as the Loader
 * category chooses. A port's values come
 * from its MODE line, or without one from what it is set to now; a MODE line is written only when they change, with
 * the switches CONFIGURE does not ask for, as RETRY=, kept.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "configure.h"

#define PORTS 4

/** A port's settings, as typed: fields of one size, as the page edits them. */
typedef struct
{
    char baud[8], parity[8], data[8], stop[8], flow[8], timeout[8];
} port_settings;

static struct
{
    bool          present[PORTS];
    port_settings ports[PORTS], was[PORTS];
    char          rest[PORTS][80];   ///< The MODE line's other switches.
    unsigned      agent, was_agent;  ///< QEMUGA: 0 none, 1 on the virtio console port, 2 to 5 on COM1 to COM4.
} c;

static void from_port(unsigned n, const dos64_port_settings *p)
{
    static const char parity[] = "NOEMS";
    port_settings    *s        = &c.ports[n];

    snprintf(s->baud, sizeof(s->baud), "%u", (unsigned)p->baud);
    snprintf(s->parity, sizeof(s->parity), "%c", p->parity < 5 ? parity[p->parity] : 'N');
    snprintf(s->data, sizeof(s->data), "%u", p->data_bits);
    snprintf(s->stop, sizeof(s->stop), "%s", p->stop_halves == 3 ? "1.5" : p->stop_halves == 4 ? "2" : "1");
    snprintf(s->flow, sizeof(s->flow), "%s",
             p->flow & DOS64_FLOW_XON           ? "X"
             : p->rts == DOS64_SIGNAL_HANDSHAKE ? "H"
                                                : "N");

    if(p->timeout)
        snprintf(s->timeout, sizeof(s->timeout), "%u", p->timeout);
    else
        s->timeout[0] = 0;
}

/** Whether @p token is KEY=value: its value, or NULL. */
static const char *value_of(const char *token, const char *key)
{
    size_t length = strlen(key);

    return !dos64_strnicmp(token, key, length) && token[length] == '=' ? token + length + 1 : NULL;
}

/** A port's MODE line: its settings over what the port has, and the switches CONFIGURE leaves alone. */
static void from_line(unsigned n, const char *line)
{
    port_settings *s = &c.ports[n];
    char           copy[200];

    // MODE, then COMn or COMn:, then the settings.
    while(*line == ' ' || *line == '\t' || *line == '@') line++;

    line += strcspn(line, " \t");
    line += strspn(line, " \t");
    line += strcspn(line, " \t");
    snprintf(copy, sizeof(copy), "%s", line);

    for(char *token = strtok(copy, " \t"); token; token = strtok(NULL, " \t"))
    {
        const char *v;

        if((v = value_of(token, "BAUD")))
            snprintf(s->baud, sizeof(s->baud), "%s", v);
        else if((v = value_of(token, "PARITY")))
            snprintf(s->parity, sizeof(s->parity), "%c", toupper((unsigned char)*v));
        else if((v = value_of(token, "DATA")))
            snprintf(s->data, sizeof(s->data), "%s", v);
        else if((v = value_of(token, "STOP")))
            snprintf(s->stop, sizeof(s->stop), "%s", v);
        else if((v = value_of(token, "TO")))
            snprintf(s->timeout, sizeof(s->timeout), "%s", dos64_stricmp(v, "OFF") ? v : "");
        else if((v = value_of(token, "XON")))
            snprintf(s->flow, sizeof(s->flow), "%s", !dos64_stricmp(v, "ON") ? "X" : "N");
        else if((v = value_of(token, "RTS")) && !dos64_stricmp(v, "HS"))
            snprintf(s->flow, sizeof(s->flow), "H");
        else if(isdigit((unsigned char)*token) && !strchr(token, '='))
        {
            // The old form: baud,parity,data,stop,retry.
            char *fields[5] = {0};
            int   count     = 0;

            for(char *p = token; count < 5; count++)
            {
                fields[count] = p;
                p             = strchr(p, ',');

                if(!p) break;

                *p++ = 0;
            }

            if(fields[0] && *fields[0]) snprintf(s->baud, sizeof(s->baud), "%s", fields[0]);

            if(fields[1] && *fields[1])
                snprintf(s->parity, sizeof(s->parity), "%c", toupper((unsigned char)*fields[1]));

            if(fields[2] && *fields[2]) snprintf(s->data, sizeof(s->data), "%s", fields[2]);

            if(fields[3] && *fields[3]) snprintf(s->stop, sizeof(s->stop), "%s", fields[3]);

            if(fields[4] && *fields[4])
            {
                size_t used = strlen(c.rest[n]);

                snprintf(c.rest[n] + used, sizeof(c.rest[n]) - used, "%sRETRY=%s", used ? " " : "", fields[4]);
            }
        }
        else if(!value_of(token, "OCTS") && !value_of(token, "RTS"))
        {
            size_t used = strlen(c.rest[n]);

            snprintf(c.rest[n] + used, sizeof(c.rest[n]) - used, "%s%s", used ? " " : "", token);
        }
    }

    // MODE takes 96 for 9600 and the like: the first two digits.
    static const char *const speeds[] = {"110",  "150",  "300",   "600",   "1200",  "2400",
                                         "4800", "9600", "19200", "38400", "57600", "115200"};

    if(strlen(s->baud) == 2)
        for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
            if(!strncmp(speeds[i], s->baud, 2)) snprintf(s->baud, sizeof(s->baud), "%s", speeds[i]);
}

static void read(void)
{
    for(unsigned n = 0; n < PORTS; n++)
    {
        dos64_port_settings port;
        char                name[8];

        c.present[n] = dos64_port_get(DOS64_PORT_COM1 + n, &port) >= 0 && port.present;

        if(!c.present[n]) continue;

        from_port(n, &port);
        snprintf(name, sizeof(name), "COM%u", n + 1);

        long line = config_find_command_for(configure_original(FILE_AUTOEXEC), "MODE", name);

        if(line >= 0) from_line(n, configure_original(FILE_AUTOEXEC)->lines[line]);

        c.was[n] = c.ports[n];
    }

    long agent = config_find_command(configure_original(FILE_AUTOEXEC), "QEMUGA");

    if(agent >= 0)
    {
        const char *line = configure_original(FILE_AUTOEXEC)->lines[agent];
        const char *com  = strstr(line, "/COM:");

        if(!com) com = strstr(line, "/com:");

        c.agent = com && com[5] >= '1' && com[5] <= '4' ? 2u + (unsigned)(com[5] - '1') : 1;
    }

    c.was_agent = c.agent;
}

static bool valid_settings(char **v, char *why, size_t size)
{
    static const char *const speeds[] = {"110",  "150",  "300",   "600",   "1200",  "2400",
                                         "4800", "9600", "19200", "38400", "57600", "115200"};
    bool                     speed    = false;

    for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
        if(!strcmp(v[0], speeds[i])) speed = true;

    long data = strtol(v[2], NULL, 10), timeout = strtol(v[5], NULL, 10);

    if(!speed)
        snprintf(why, size, "The speed must be one of 110, 150, 300, 600, 1200 ... 38400, 57600 or 115200.");
    else if(strlen(v[1]) != 1 || !strchr("NEOMSneoms", v[1][0]))
        snprintf(why, size, "The parity must be N, E, O, M or S.");
    else if(strlen(v[2]) != 1 || data < 5 || data > 8)
        snprintf(why, size, "The data bits must be 5, 6, 7 or 8.");
    else if(strcmp(v[3], "1") && strcmp(v[3], "1.5") && strcmp(v[3], "2"))
        snprintf(why, size, "The stop bits must be 1, 1.5 or 2.");
    else if(!strcmp(v[3], "1.5") && data != 5)
        snprintf(why, size, "1.5 stop bits go with 5 data bits only.");
    else if(strlen(v[4]) != 1 || !strchr("NXHnxh", v[4][0]))
        snprintf(why, size, "The flow control must be N, X or H.");
    else if(v[5][0] && (timeout < 1 || timeout > 3600 || strspn(v[5], "0123456789") != strlen(v[5])))
        snprintf(why, size, "The timeout must be from 1 to 3600 seconds, or nothing.");
    else
    {
        v[1][0] = (char)toupper((unsigned char)v[1][0]);
        v[4][0] = (char)toupper((unsigned char)v[4][0]);
        return true;
    }

    return false;
}

static int port_page(unsigned n, bool first)
{
    static const char *const labels[] = {"&Speed (baud):",          "&Parity (N, E, O, M, S):", "&Data bits (5 to 8):",
                                         "S&top bits (1, 1.5, 2):", "&Flow (N, X, H):",         "T&imeout (seconds):"};
    port_settings           *s        = &c.ports[n];
    char                    *values[] = {s->baud, s->parity, s->data, s->stop, s->flow, s->timeout};
    char                     title[16], explanation[600];

    snprintf(title, sizeof(title), "COM%u", n + 1);
    snprintf(explanation, sizeof(explanation),
             "COM%u's line, as the device on it, a modem, a mouse or another computer, expects it: 9600,N,8,1 is the "
             "commonest. Flow control holds the data back while the other end is not ready: N none, X with XON and "
             "XOFF characters, H with the RTS and CTS lines. The timeout is how long a read or write waits; empty, "
             "reads wait for ever and writes a second. MODE COM%u in AUTOEXEC.BAT sets it at each start.",
             n + 1, n + 1);

    return configure_fields_page(title, explanation, labels, values, sizeof(s->baud), 6, valid_settings, false, first);
}

static bool same(const port_settings *a, const port_settings *b)
{
    return !strcmp(a->baud, b->baud) && !strcmp(a->parity, b->parity) && !strcmp(a->data, b->data) &&
           !strcmp(a->stop, b->stop) && !strcmp(a->flow, b->flow) && !strcmp(a->timeout, b->timeout);
}

static void apply_agent(void);

static void apply(void)
{
    for(unsigned n = 0; n < PORTS; n++)
    {
        const port_settings *s = &c.ports[n];
        char                 name[8], line[240];

        if(!c.present[n] || same(s, &c.was[n])) continue;

        snprintf(name, sizeof(name), "COM%u", n + 1);

        int length = snprintf(line, sizeof(line), "MODE %s BAUD=%s PARITY=%s DATA=%s STOP=%s", name, s->baud, s->parity,
                              s->data, s->stop);

        // Flow control: XON/XOFF, or RTS and CTS; N turns both off.
        if(s->flow[0] == 'X')
            length += snprintf(line + length, sizeof(line) - (size_t)length, " XON=ON OCTS=OFF RTS=ON");
        else if(s->flow[0] == 'H')
            length += snprintf(line + length, sizeof(line) - (size_t)length, " XON=OFF OCTS=ON RTS=HS");
        else
            length += snprintf(line + length, sizeof(line) - (size_t)length, " XON=OFF OCTS=OFF RTS=ON");

        length += snprintf(line + length, sizeof(line) - (size_t)length, " TO=%s", s->timeout[0] ? s->timeout : "OFF");

        if(c.rest[n][0]) snprintf(line + length, sizeof(line) - (size_t)length, " %s", c.rest[n]);

        config_set_command_for(configure_text(FILE_AUTOEXEC), "MODE", name, line);
    }

    apply_agent();
}

static int agent_page(bool first)
{
    static const char *const choices[] = {"&Do not answer the host", "On the &virtio console port: QEMUGA",
                                          "On COM&1: QEMUGA /COM:1", "On COM&2: QEMUGA /COM:2",
                                          "On COM&3: QEMUGA /COM:3", "On COM&4: QEMUGA /COM:4"};

    return configure_choice_page(
        "QEMU guest agent",
        "In a virtual machine of QEMU, libvirt or Proxmox, QEMUGA answers the host's guest agent: it gives the time, "
        "the computer's name, its drives and network cards, reads and writes files, runs programs, and switches the "
        "computer off or restarts it when the host asks. Run from AUTOEXEC.BAT, it stays resident. The host reaches "
        "it through the virtio console port it names org.qemu.guest_agent.0, which libvirt and Proxmox add, and "
        "which needs VIOCON.SYS (the Hardware category offers it when the port is there); or through a serial port "
        "the host joins to the agent's socket. COM1 carries the kernel's log unless the Loader category sends it "
        "elsewhere.",
        "QEMU's guest agent:", choices, 6, &c.agent, first);
}

static void apply_agent(void)
{
    if(c.agent == c.was_agent) return;

    char line[40];

    if(!c.agent)
    {
        config_remove_command(configure_text(FILE_AUTOEXEC), "QEMUGA");
        return;
    }

    if(c.agent == 1)
        snprintf(line, sizeof(line), "QEMUGA /Q");
    else
        snprintf(line, sizeof(line), "QEMUGA /COM:%u /Q", c.agent - 1);

    config_set_command(configure_text(FILE_AUTOEXEC), "QEMUGA", line);
}

/// COM1 is the kernel log's, which writes to it without the port's buffers (D068), unless LOADER.INI sends it
/// elsewhere.
static bool port_shown(unsigned n) { return c.present[n] && !(n == 0 && configure_log_serial()); }

#define PORT_PAGES(n)                                                     \
    static int  port_page_##n(bool first) { return port_page(n, first); } \
    static bool port_shown_##n(void) { return port_shown(n); }

PORT_PAGES(0)
PORT_PAGES(1)
PORT_PAGES(2)
PORT_PAGES(3)

static const configure_page pages[] = {
    {            "COM1", port_page_0, port_shown_0},
    {            "COM2", port_page_1, port_shown_1},
    {            "COM3", port_page_2, port_shown_2},
    {            "COM4", port_page_3, port_shown_3},
    {"QEMU guest agent",  agent_page,         NULL},
};

const configure_subject configure_serial = {"Serial ports", read, apply, pages, sizeof(pages) / sizeof(pages[0])};
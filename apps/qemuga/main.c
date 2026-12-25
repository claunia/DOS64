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
 * @brief QEMUGA.EXE: QEMU's guest agent for DOS64, a resident program that answers the host's requests (D401).
 *
 *     QEMUGA [/VIRTIO | /COM:n] [/Q]
 *     QEMUGA /S | /U
 *
 * The host's side, QEMU with libvirt, Proxmox or a script, talks to the agent through the virtio console port it names
 * org.qemu.guest_agent.0, which VIOCON.SYS makes the device QEMUGA$, or through a serial port, COMn, as qemu-ga's
 * isa-serial mode does. Resident, the timer and idle hooks read what the host sent, without waiting, and answer each
 * request (agent.c); the QEMUGA multiplex service gives /S its state and unloads it for /U.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#include "agent.h"
#include "system.h"

#define SERVICE   "QEMUGA"
#define SIGNATURE 0x5147        ///< "QG".
#define TURN_MAX  (256u << 10)  ///< Bytes a hook reads at most in one turn, so that the program in front goes on.
#define TURN_MS   2000          ///< And milliseconds.
#define PART_MS   100           ///< How long a turn waits for the rest of a request.

enum
{
    QEMUGA_INSTALLED,  ///< Returns SIGNATURE.
    QEMUGA_STATUS,     ///< Fills the qemuga_status the argument points at.
    QEMUGA_UNLOAD,
};

/** What the resident part tells /S. */
typedef struct
{
    char     device[16];
    uint64_t requests, errors, received, sent, lost;
    char     last[48];
} qemuga_status;

static struct
{
    qga           agent;
    qga_system    system;
    qga_transport transport;
    char          device[16];
    uint64_t      received;
    int64_t       last_ms;
    bool          busy;
    uint8_t       buffer[4096];
} q;

static void usage(void)
{
    printf("Answers QEMU's guest agent requests from the computer running DOS64, as a\n"
           "resident program.\n\n"
           "QEMUGA [/VIRTIO | /COM:n] [/Q]\n"
           "QEMUGA /S | /U\n\n"
           "  /VIRTIO  Talks to the host through the virtio console port QEMU names\n"
           "           org.qemu.guest_agent.0, which VIOCON.SYS makes QEMUGA$: the\n"
           "           default.\n"
           "  /COM:n   Talks to the host through serial port COMn, 1 to 4.\n"
           "  /Q       Says only what went wrong.\n"
           "  /S       Shows what the resident QEMUGA has done.\n"
           "  /U       Unloads the resident QEMUGA.\n");
}

/** A turn: what the host sent is read, without waiting, and its requests answered. */
static void turn(void)
{
    if(q.busy) return;

    q.busy        = true;
    size_t  taken = 0;
    int64_t start = dos64_ticks(), last = start;

    while(taken < TURN_MAX)
    {
        if(dos64_ioctl(q.transport.handle, DOS64_IOCTL_INPUT, 0) != 1)
        {
            // In the middle of a request, the rest is waited for, a little: a serial port's ring holds only a few
            // KiB, which a large request, as guest-file-write's, would overflow between two ticks.
            int64_t now = dos64_ticks();

            if(!qga_reading(&q.agent) || now - last > PART_MS || now - start > TURN_MS) break;

            dos64_sleep(1);
            continue;
        }

        int64_t n = dos64_read(q.transport.handle, q.buffer, sizeof(q.buffer));

        if(n <= 0) break;

        q.received += (uint64_t)n;
        taken += (size_t)n;
        last = dos64_ticks();
        qga_receive(&q.agent, q.buffer, (size_t)n);
    }

    q.busy = false;
}

static uint64_t timer_hook(void *context, uint64_t tick)
{
    (void)context;
    (void)tick;
    turn();
    return 0;
}

static uint64_t idle_hook(void *context, uint64_t unused)
{
    (void)context;
    (void)unused;

    // While the system waits for a key, a turn each millisecond at most.
    int64_t now = dos64_ticks();

    if(now != q.last_ms)
    {
        q.last_ms = now;
        turn();
    }

    return 0;
}

static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;

    switch(function)
    {
        case QEMUGA_INSTALLED:
            return SIGNATURE;
        case QEMUGA_STATUS:
        {
            qemuga_status *s = (qemuga_status *)argument;

            memset(s, 0, sizeof(*s));
            snprintf(s->device, sizeof(s->device), "%s", q.device);
            snprintf(s->last, sizeof(s->last), "%s", q.agent.last);
            s->requests = q.agent.requests;
            s->errors   = q.agent.errors;
            s->received = q.received;
            s->sent     = q.transport.sent;
            s->lost     = q.transport.lost;
            return 0;
        }
        case QEMUGA_UNLOAD:
            qga_close_all(&q.agent);
            dos64_close(q.transport.handle);
            dos64_log("qemuga", "unloaded");
            return dos64_release_resident();
        default:
            return -1;
    }
}

static int show_status(void)
{
    qemuga_status s;

    if(dos64_service_call(SERVICE, QEMUGA_STATUS, (uint64_t)&s) < 0)
    {
        printf("QEMUGA is not resident.\n");
        return 1;
    }

    printf("QEMUGA is resident, talking to the host through %s.\n", s.device);
    printf("%llu request%s answered, %llu of them with an error.\n", (unsigned long long)s.requests,
           s.requests == 1 ? "" : "s", (unsigned long long)s.errors);
    printf("%llu bytes received, %llu sent", (unsigned long long)s.received, (unsigned long long)s.sent);

    if(s.lost) printf(", %llu lost as the host took none", (unsigned long long)s.lost);

    printf(".\n");

    if(s.last[0]) printf("Last command: %s\n", s.last);

    return 0;
}

int main(int argc, char **argv)
{
    bool     status = false, unload = false, quiet = false;
    unsigned com = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(a[0] != '/')
        {
            printf("Invalid parameter - %s\n", a);
            return 2;
        }

        if(!dos64_stricmp(a, "/S"))
            status = true;
        else if(!dos64_stricmp(a, "/U"))
            unload = true;
        else if(!dos64_stricmp(a, "/Q"))
            quiet = true;
        else if(!dos64_stricmp(a, "/VIRTIO"))
            com = 0;
        else if(!dos64_strnicmp(a, "/COM:", 5) && a[5] >= '1' && a[5] <= '4' && !a[6])
            com = (unsigned)(a[5] - '0');
        else
        {
            printf("Invalid switch - %s\n", a);
            return 2;
        }
    }

    bool installed = dos64_service_call(SERVICE, QEMUGA_INSTALLED, 0) == SIGNATURE;

    if(status) return show_status();

    if(unload)
    {
        if(!installed)
        {
            printf("QEMUGA is not resident.\n");
            return 1;
        }

        dos64_service_call(SERVICE, QEMUGA_UNLOAD, 0);

        if(!quiet) printf("QEMUGA is unloaded.\n");

        return 0;
    }

    if(installed)
    {
        printf("QEMUGA is already resident: QEMUGA /S shows it, QEMUGA /U unloads it.\n");
        return 1;
    }

    if(com)
        snprintf(q.device, sizeof(q.device), "COM%u", com);
    else
        snprintf(q.device, sizeof(q.device), "QEMUGA$");

    if(com)
    {
        dos64_port_settings settings;

        if(dos64_port_get(DOS64_PORT_COM1 + com - 1, &settings) < 0 || !settings.present)
        {
            printf("The computer has no COM%u.\n", com);
            return 2;
        }
    }

    // The device must be there: a file of its name would be opened otherwise.
    int64_t handle = dos64_open(q.device, DOS64_OPEN_READ_WRITE | DOS64_OPEN_NO_INHERIT, 0);

    if(handle < 0 || !(dos64_ioctl(handle, DOS64_IOCTL_GET_INFO, 0) & DOS64_DEVICE_CHAR))
    {
        if(handle >= 0) dos64_close(handle);

        if(com)
            printf("COM%u cannot be opened.\n", com);
        else
            printf("There is no QEMUGA$ device: the virtual machine needs a virtio console port named\n"
                   "org.qemu.guest_agent.0, and VIOCON.SYS loaded, or use /COM:n.\n");

        return 2;
    }

    dos64_ioctl(handle, DOS64_IOCTL_SET_INFO, DOS64_DEVICE_RAW);

    // What waited in the device before the agent listened is thrown away: the host starts with guest-sync.
    while(dos64_ioctl(handle, DOS64_IOCTL_INPUT, 0) == 1 && dos64_read(handle, q.buffer, sizeof(q.buffer)) > 0) {}

    q.transport.handle = handle;
    qga_system_init(&q.system, &q.transport);
    qga_init(&q.agent, &q.system);

    if(dos64_hook(DOS64_HOOK_TIMER, (void *)timer_hook, NULL) <= 0 ||
       dos64_hook(DOS64_HOOK_IDLE, (void *)idle_hook, NULL) <= 0 ||
       dos64_service_add(SERVICE, (void *)service, NULL) < 0)
    {
        printf("QEMUGA cannot stay resident.\n");
        return 2;
    }

    if(!quiet) printf("QEMUGA is resident, answering the host through %s.\n", q.device);

    dos64_log("qemuga", "resident");
    dos64_keep_resident(0, 0);
}
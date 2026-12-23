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
 * @file redirect.c
 * @brief What the kernel gives a loadable network redirector, such as SMB.SYS (D147): NET's system calls, network
 * drives, and TCP connections.
 *
 * NET's system calls (DOS64_SYS_NET_USE to DOS64_SYS_NET_PASSWORD) are the kernel's, and go to the redirector a driver
 * registered; without one they fail with DOS64_E_NO_REDIRECTOR, which NET explains. The redirector reaches the
 * program's memory through dos64k_user_read() and its kin, gives its volumes drive letters, and talks to servers
 * through the kernel's TCP, whose calls wait as the kernel's own do. The kernel carries no redirector of its own.
 * Network printers are LPTn's, with their jobs in printers.c: the redirector gives a printer share's job calls, and
 * DOS64_SYS_NET_PRINTER, the kernel's own, sets how jobs go (D266).
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <fs/fs.h>

#include "core/clock.h"
#include "core/ipstack.h"
#include "core/log.h"
#include "core/printers.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/random.h"
#include "dev/rtc.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "proc/syscalls.h"

static dos64_redirector redirector;
static void            *redirector_context;
static const char      *redirector_name;

static int64_t net_call(syscall_frame *frame)
{
    if(!redirector) return SYSCALL_ERROR(DOS64_E_NO_REDIRECTOR);

    const uint64_t args[6] = {SYSCALL_ARG0(frame), SYSCALL_ARG1(frame), SYSCALL_ARG2(frame),
                              SYSCALL_ARG3(frame), SYSCALL_ARG4(frame), SYSCALL_ARG5(frame)};

    return redirector(redirector_context, (uint32_t)frame->rax, args);
}

/** DOS64_SYS_NET_PRINTER: how network printers' jobs go, as INT 21h AX=5D07h to 5D09h and 5E02h to 5E05h set it. */
static int64_t net_printer(syscall_frame *frame)
{
    uint64_t printer = SYSCALL_ARG0(frame), op = SYSCALL_ARG1(frame), value = SYSCALL_ARG2(frame);
    uint64_t length = SYSCALL_ARG3(frame);
    int      index  = (int)printer - 1;
    char     setup[DOS64_PRINTER_SETUP_MAX];

    if(op == DOS64_PRINTER_GET_JOBS) return printers_jobs();

    if(op == DOS64_PRINTER_SET_JOBS)
    {
        if(value > DOS64_PRINTER_SEPARATE) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

        printers_set_jobs((unsigned)value);
        return 0;
    }

    if(op == DOS64_PRINTER_FLUSH && printer == 0)
    {
        printers_flush(-1);
        return 0;
    }

    if(printer > PRINTERS || !printers_network(index, NULL, 0)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    switch(op)
    {
        case DOS64_PRINTER_FLUSH:
            printers_flush(index);
            return 0;
        case DOS64_PRINTER_GET_SETUP:
        {
            size_t  n = printers_setup(index, setup, sizeof(setup));
            int64_t r = n ? user_write((void *)value, setup, n < length ? n : (size_t)length) : 0;

            return r < 0 ? r : (int64_t)n;
        }
        case DOS64_PRINTER_SET_SETUP:
        {
            if(length > sizeof(setup)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

            int64_t r = length ? user_read(setup, (const void *)value, (size_t)length) : 0;

            return r < 0 ? r : printers_set_setup(index, setup, (size_t)length);
        }
        case DOS64_PRINTER_GET_MODE:
            return printers_mode(index);
        case DOS64_PRINTER_SET_MODE:
            return printers_set_mode(index, (unsigned)value);
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

void redirect_syscalls_init(void)
{
    for(uint16_t number = DOS64_SYS_NET_USE; number <= DOS64_SYS_NET_PASSWORD; number++)
        syscall_register(number, net_call);

    syscall_register(DOS64_SYS_NET_PRINTER, net_printer);
}

DOS64_KERNEL_API int dos64k_redirector_register(const char *name, dos64_redirector handler, void *context)
{
    if(!handler) return -DOS64_E_INVALID_PARAMETER;

    name = name && *name ? name : "a driver";

    // There is one redirector, for as long as DOS64 runs: drivers are never unloaded, so none is unregistered.
    if(redirector)
    {
        klog("net", "%s cannot be the network redirector: %s is", name, redirector_name);
        return -DOS64_E_ACCESS_DENIED;
    }

    redirector_context = context;
    redirector_name    = name;
    redirector         = handler;
    klog("net", "%s is the network redirector", name);
    return 0;
}

DOS64_KERNEL_API int64_t dos64k_user_read(void *to, const void *user, size_t bytes)
{ return user_read(to, user, bytes); }

DOS64_KERNEL_API int64_t dos64k_user_write(void *user, const void *from, size_t bytes)
{ return user_write(user, from, bytes); }

DOS64_KERNEL_API int64_t dos64k_user_string(char *to, const char *user, size_t size)
{ return user_string(to, user, size); }

DOS64_KERNEL_API int64_t dos64k_network_drive_add(int index, const char *unc, void *volume)
{
    if(!unc || !volume || base_strlen(unc) >= FS_PATH_MAX) return -DOS64_E_INVALID_PARAMETER;

    // A letter DOS has room for (LASTDRIVE), and never A: or B:, which are the floppies' even without a drive.
    if(index >= 0 && (index < 2 || index >= drive_last())) return -DOS64_E_INVALID_DRIVE;

    if(index >= 0 && drives_get(index)) return -DOS64_E_ALREADY_ASSIGNED;

    // NET USE *: the highest free letter, leaving alone a lost one, whose disk may come back (D249). INT 21h AX=5F03h
    // answers 12h, no more files, when there is none.
    if(index < 0)
    {
        for(index = drive_last() - 1; index >= 2 && (drives_get(index) || drives_lost(index)); index--) {}

        if(index < 2) return -DOS64_E_NO_MORE_FILES;
    }

    if(drives_add_network(index, unc) < 0) return -DOS64_E_ALREADY_ASSIGNED;

    if(vfs_add_network(index, volume) != FS_OK)
    {
        drives_remove_network(index);
        return -DOS64_E_NO_MEMORY;
    }

    return index;
}

DOS64_KERNEL_API int64_t dos64k_network_drive_remove(int index, bool force)
{
    const drive *d = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;

    if(!d || d->kind != DRIVE_NETWORK) return -DOS64_E_INVALID_DRIVE;

    // Unmounting the volume, now or when its last file is closed, lets the redirector end its connection.
    if(vfs_remove_network(index, force) != FS_OK) return -DOS64_E_SHARING_VIOLATION;

    drives_remove_network(index);
    return 0;
}

DOS64_KERNEL_API bool dos64k_network_drive(int index, char *unc, size_t size, bool *busy)
{
    const drive *d = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;

    if(!d || d->kind != DRIVE_NETWORK) return false;

    if(unc) base_strlcpy(unc, d->path, size);

    if(busy) *busy = vfs_network_busy(index);

    return true;
}

/// Network printers (D266): LPTn's output in the redirector's print jobs.

DOS64_KERNEL_API int64_t dos64k_network_printer_add(int index, const char *unc, const dos64_network_printer *printer,
                                                    void *context)
{
    if(!printer) return -DOS64_E_INVALID_PARAMETER;

    printer_job_ops ops = {printer->begin, printer->write, printer->end, context};

    return printers_add(index, unc, &ops);
}

DOS64_KERNEL_API int64_t dos64k_network_printer_remove(int index) { return printers_remove(index); }

DOS64_KERNEL_API bool dos64k_network_printer(int index, char *unc, size_t size)
{ return printers_network(index, unc, size); }

/// TCP: a connection is the stack's index of it.

/** Waits for the network in a network drive's operation: TSR hooks do not run meanwhile (D156). */
static void wait_busy(void)
{
    work_busy_enter();
    kernel_wait();
    work_busy_leave();
}

static net_tcp_conn *tcp_of(int64_t tcp)
{
    net_stack *s = ipstack_stack();

    return tcp >= 0 && tcp < NET_TCP_CONNECTIONS && s->tcp[tcp].used ? &s->tcp[tcp] : NULL;
}

DOS64_KERNEL_API int64_t dos64k_tcp_connect(const char *host, uint16_t port, uint32_t milliseconds)
{
    uint32_t   address, next_hop;
    net_stack *s = ipstack_stack();

    if(ipstack_resolve(host, &address, 1) != 1 || net_route(s, address, &next_hop) < 0)
        return -DOS64_E_BAD_NETWORK_PATH;

    int tcp = net_tcp_connect(s, address, port);

    if(tcp < 0) return -DOS64_E_NO_MEMORY;

    for(uint64_t until = timer_ticks() + milliseconds; tcp_of(tcp) && tcp_of(tcp)->state == TCP_SYN_SENT;)
    {
        if(timer_ticks() >= until) break;

        wait_busy();
    }

    if(!tcp_of(tcp) || tcp_of(tcp)->state != TCP_ESTABLISHED)
    {
        net_tcp_close(s, tcp);
        return -DOS64_E_BAD_NETWORK_PATH;
    }

    return tcp;
}

DOS64_KERNEL_API bool dos64k_tcp_send(int64_t tcp, const void *data, size_t length, uint32_t milliseconds)
{
    const uint8_t *p     = data;
    uint64_t       until = timer_ticks() + milliseconds;

    while(length)
    {
        net_tcp_conn *t = tcp_of(tcp);

        if(!t || t->state == TCP_CLOSED || timer_ticks() >= until) return false;

        int n = net_tcp_send(ipstack_stack(), (int)tcp, p, length);

        if(n < 0) return false;

        if(n == 0)
        {
            wait_busy();
            continue;
        }

        p += n;
        length -= (size_t)n;
        until = timer_ticks() + milliseconds;
    }

    return true;
}

DOS64_KERNEL_API bool dos64k_tcp_receive(int64_t tcp, void *data, size_t length, uint32_t milliseconds)
{
    uint8_t *p     = data;
    uint64_t until = timer_ticks() + milliseconds;

    while(length)
    {
        if(!tcp_of(tcp)) return false;

        int n = net_tcp_receive(ipstack_stack(), (int)tcp, p, length);

        if(n == 0) return false;  // The other end closed the connection.

        if(n < 0)
        {
            net_tcp_conn *t = tcp_of(tcp);

            if(!t || t->state == TCP_CLOSED || timer_ticks() >= until) return false;

            wait_busy();
            continue;
        }

        p += n;
        length -= (size_t)n;
        until = timer_ticks() + milliseconds;
    }

    return true;
}

DOS64_KERNEL_API void dos64k_tcp_close(int64_t tcp)
{
    if(tcp_of(tcp)) net_tcp_close(ipstack_stack(), (int)tcp);
}

DOS64_KERNEL_API const char *dos64k_host_name(void) { return startup_host_name(); }

DOS64_KERNEL_API void dos64k_random(void *buffer, size_t length) { random_bytes(buffer, length); }

DOS64_KERNEL_API bool dos64k_date_time(dos64_date_time *now)
{
    rtc_time t;

    if(!now) return false;

    // The clock's local time, which the RTC holds only with RTC=LOCAL (D255).
    clock_local(&t, NULL);

    // A clock before 1980, which DOS cannot date, was never set: the RTC could not be read, and nobody set the time.
    if(t.year < 1980) return false;

    *now = (dos64_date_time){t.year, t.month, t.day, t.hour, t.minute, t.second};
    return true;
}

DOS64_KERNEL_API int64_t dos64k_local_time(int64_t utc) { return tz_local(clock_zone(), utc); }

DOS64_KERNEL_API int64_t dos64k_utc_time(int64_t local) { return tz_utc_of(clock_zone(), local); }
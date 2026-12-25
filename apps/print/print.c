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
 * @file print.c
 * @brief PRINT: prints files in the background while other programs run, as MS-DOS's print spooler did (D206).
 *
 *     PRINT [/D:device] [/B:size] [/U:ticks] [/M:ticks] [/S:ticks] [/Q:files] [/T] [[drive:][path]filename ...]
 *           [/C] [/P]
 *
 * The first PRINT stays resident with the queue: its timer hook, every /S ticks, and its idle hook, while the
 * system waits for input, send the file being printed to the device /B bytes at a time, for /M ticks at most, and
 * when the device is busy wait /U ticks before trying again. On a network printer, which NET USE LPTn: connected,
 * each file ends its print job, which then prints. Later PRINTs reach it through its PRINT service: they add
 * files, cancel them (/C), cancel them all (/T), or list the queue. A file canceled while it prints ends on the
 * paper with a note and a form feed.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/listing.h>

#define SERVICE    "PRINT"
#define QUEUE_MAX  32
#define PATH_BYTES 260
#define TICK_MS    55  ///< A DOS tick.

/** The service's functions. */
enum
{
    PRINT_INSTALLED = 1,  ///< Returns PRINT_SIGNATURE.
    PRINT_ADD,            ///< (const char *path): 0, or -1 when the queue is full.
    PRINT_CANCEL,         ///< (const char *pattern): the files canceled.
    PRINT_CANCEL_ALL,     ///< (): the files canceled.
    PRINT_STATUS,         ///< (print_status *): 0.
};

#define PRINT_SIGNATURE 0x5052

/** The queue as the service gives it. */
typedef struct
{
    char     device[16];
    unsigned count;
    char     files[QUEUE_MAX][PATH_BYTES];
    uint64_t printed, size;  ///< Of the first file.
    bool     not_ready;      ///< The device did not take the last bytes.
} print_status;

// ----- The resident part

static char     device_name[16] = "PRN";
static unsigned network_printer;  ///< The LPTn the device is, 1 for LPT1 and PRN, for its jobs; 0 for another.
static int64_t  device     = -1;
static unsigned queue_size = 10, buffer_size = 512;
static unsigned busy_ticks = 1, max_ticks = 2, slice_ticks = 8;
static char     queue[QUEUE_MAX][PATH_BYTES];
static unsigned queued;
static int64_t  file = -1;           ///< The first file, once it is open.
static uint64_t printed, file_size;  ///< Of the first file.
static uint8_t *buffer;
static unsigned buffered, sent;  ///< Bytes read into the buffer, and of them sent.
static uint64_t wait_until;      ///< The tick before which the device is not tried again.
static bool     not_ready, printing;

static void remove_at(unsigned index)
{
    memmove(queue[index], queue[index + 1], (size_t)(queued - index - 1) * PATH_BYTES);
    queued--;
}

/** Ends the first file: closes it, and when it was canceled, says so on the paper. */
static void finish(bool canceled)
{
    if(file >= 0) dos64_close(file);

    if(canceled && (file >= 0 || printed))
    {
        char note[PATH_BYTES + 48];
        int  n = snprintf(note, sizeof(note), "\r\n%s canceled by operator\r\n\f", queue[0]);

        dos64_write(device, note, (size_t)n);
    }

    file    = -1;
    printed = file_size = 0;
    buffered = sent = 0;

    // On a network printer, each file is a job of its own, which prints now (D266); other devices ignore it.
    if(network_printer) dos64_net_printer(network_printer, DOS64_PRINTER_FLUSH, 0, 0);

    if(queued) remove_at(0);
}

/** Sends the first file to the device until @p until_ms; false when there is nothing more to do now. */
static bool print_some(uint64_t until_ms)
{
    while(queued && (uint64_t)dos64_ticks() < until_ms)
    {
        if(file < 0)
        {
            if((file = dos64_open(queue[0], DOS64_OPEN_READ, 0)) < 0)
            {
                finish(false);
                continue;
            }

            int64_t end = dos64_seek(file, 0, DOS64_SEEK_END);

            file_size = end > 0 ? (uint64_t)end : 0;
            dos64_seek(file, 0, DOS64_SEEK_SET);
        }

        if(sent == buffered)
        {
            int64_t n = dos64_read(file, buffer, buffer_size);

            if(n <= 0)
            {
                finish(false);
                continue;
            }

            buffered = (unsigned)n;
            sent     = 0;
        }

        // A busy printer takes part of it, or none: the rest waits.
        int64_t n = dos64_write(device, buffer + sent, buffered - sent);

        if(n <= 0)
        {
            not_ready  = true;
            wait_until = (uint64_t)dos64_ticks() + busy_ticks * TICK_MS;
            return false;
        }

        not_ready = false;
        sent += (unsigned)n;
        printed += (uint64_t)n;

        if(sent < buffered)
        {
            wait_until = (uint64_t)dos64_ticks() + busy_ticks * TICK_MS;
            return false;
        }
    }

    return queued != 0;
}

/** A turn at the device: not while one runs, nor while a busy device is waited for. */
static void turn(void)
{
    uint64_t now = (uint64_t)dos64_ticks();

    if(printing || !queued || now < wait_until) return;

    printing = true;
    print_some(now + max_ticks * TICK_MS);
    printing = false;
}

static uint64_t timer_hook(void *context, uint64_t tick)
{
    (void)context;

    if(!(tick % slice_ticks)) turn();

    return 0;
}

static uint64_t idle_hook(void *context, uint64_t unused)
{
    (void)context;
    (void)unused;
    turn();
    return 0;
}

/** Whether @p path matches @p pattern: the same directory, and the name matched with wildcards. */
static bool matches(const char *pattern, const char *path)
{
    const char *ps = strrchr(pattern, '\\'), *fs = strrchr(path, '\\');

    if(!ps || !fs || ps - pattern != fs - path || dos64_strnicmp(pattern, path, (size_t)(ps - pattern))) return false;

    return dos64_match_name(ps + 1, fs + 1) > 0;
}

static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;

    switch(function)
    {
        case PRINT_INSTALLED:
            return PRINT_SIGNATURE;
        case PRINT_ADD:
            if(queued >= queue_size) return -1;

            snprintf(queue[queued++], PATH_BYTES, "%s", (const char *)argument);
            return 0;
        case PRINT_CANCEL:
        {
            int64_t canceled = 0;

            for(unsigned i = queued; i-- > 0;)
                if(matches((const char *)argument, queue[i]))
                {
                    if(i == 0)
                        finish(true);
                    else
                        remove_at(i);

                    canceled++;
                }

            return canceled;
        }
        case PRINT_CANCEL_ALL:
        {
            int64_t canceled = queued;

            if(queued) finish(true);

            queued = 0;
            return canceled;
        }
        case PRINT_STATUS:
        {
            print_status *s = (print_status *)argument;

            memset(s, 0, sizeof(*s));
            snprintf(s->device, sizeof(s->device), "%s", device_name);
            s->count = queued;
            memcpy(s->files, queue, (size_t)queued * PATH_BYTES);
            s->printed   = printed;
            s->size      = file_size;
            s->not_ready = not_ready;
            return 0;
        }
        default:
            return -1;
    }
}

// ----- The command

static void usage(void)
{
    printf("Prints files in the background while you go on working.\n\n"
           "PRINT [/D:device] [/B:size] [/U:ticks1] [/M:ticks2] [/S:ticks3] [/Q:qsize]\n"
           "      [/T] [[drive:][path]filename ...] [/C] [/P]\n\n"
           "  /D:device  The device to print on: PRN, LPT1 to LPT3, COM1 to COM4.\n"
           "  /B:size    The bytes sent at a time, 512 to 16384.\n"
           "  /U:ticks1  The ticks to wait for a busy printer, 1 to 255.\n"
           "  /M:ticks2  The ticks a turn may take at most, 1 to 255.\n"
           "  /S:ticks3  The ticks between turns, 1 to 255.\n"
           "  /Q:qsize   The files the queue holds, 4 to 32.\n"
           "  /T         Cancels every file in the queue.\n"
           "  /C         Cancels the file before it and those after it.\n"
           "  /P         Adds the file before it and those after it.\n\n"
           "/D, /B, /U, /M, /S and /Q are taken the first time PRINT runs. PRINT alone\n"
           "lists the queue. A tick is about 55 ms.\n");
}

static void list(void)
{
    print_status *s = malloc(sizeof(print_status));

    if(!s || dos64_service_call(SERVICE, PRINT_STATUS, (uint64_t)s) < 0)
    {
        free(s);
        return;
    }

    if(s->not_ready) printf("%s is not taking what is printed: it may be off line or out of paper.\n", s->device);

    if(!s->count) printf("The PRINT queue is empty.\n");

    for(unsigned i = 0; i < s->count; i++)
    {
        // A name the code page does not spell by its alias, which can be typed back to cancel it.
        char listed[PATH_BYTES];

        shell_list_path(s->files[i], listed, sizeof(listed));

        if(i == 0 && s->size)
            printf("    %s is being printed, %llu%% done\n", listed, (unsigned long long)(s->printed * 100 / s->size));
        else if(i == 0)
            printf("    %s is being printed\n", listed);
        else
            printf("    %s is in the queue\n", listed);
    }

    free(s);
}

/** Adds or cancels the files @p spec names: one, or with wildcards each that matches. Returns false on an error. */
static bool queue_files(const char *spec, bool cancel)
{
    char full[PATH_BYTES];

    if(dos64_truename(spec, full, sizeof(full)) < 0 || strlen(full) >= PATH_BYTES - 1)
    {
        printf("Path name too long or invalid - %s\n", spec);
        return false;
    }

    if(cancel)
    {
        if(dos64_service_call(SERVICE, PRINT_CANCEL, (uint64_t)full) <= 0)
            printf("File not in the PRINT queue - %s\n", full);

        return true;
    }

    dos64_find_data found;
    int64_t         search = dos64_find_first(full, 0, &found);

    if(search < 0)
    {
        printf("File not found - %s\n", full);
        return false;
    }

    char *slash = strrchr(full, '\\');

    do
    {
        char path[PATH_BYTES];

        if(snprintf(path, sizeof(path), "%.*s\\%s", (int)(slash - full), full, found.name) >= (int)sizeof(path))
            continue;

        if(dos64_service_call(SERVICE, PRINT_ADD, (uint64_t)path) < 0)
        {
            printf("The PRINT queue is full.\n");
            dos64_find_close(search);
            return false;
        }
    } while(dos64_find_next(search, &found) >= 0);

    dos64_find_close(search);
    return true;
}

/** A /X:n switch's number within @p low and @p high; false when it is not one. */
static bool number_of(const char *value, unsigned low, unsigned high, unsigned *out)
{
    char         *end;
    unsigned long n = strtoul(value, &end, 10);

    if(*end || n < low || n > high) return false;

    *out = (unsigned)n;
    return true;
}

/** Installs the resident part: the device, the buffer, the hooks and the service. */
static bool install(bool device_given)
{
    char line[32];

    // MS-DOS asked for the device when no /D gave it.
    if(!device_given)
    {
        printf("Name of list device [PRN]: ");
        fflush(stdout);

        if(fgets(line, sizeof(line), stdin))
        {
            line[strcspn(line, "\r\n")] = '\0';

            if(line[0]) snprintf(device_name, sizeof(device_name), "%s", line);
        }
    }

    for(char *c = device_name; *c; c++) *c = (char)toupper((unsigned char)*c);

    // A device's name may end with a colon, as LPT1:.
    size_t n = strlen(device_name);

    if(n && device_name[n - 1] == ':') device_name[n - 1] = '\0';

    network_printer =
        !strcmp(device_name, "PRN") ? 1
        : !strncmp(device_name, "LPT", 3) && device_name[3] >= '1' && device_name[3] <= '3' && !device_name[4]
            ? (unsigned)(device_name[3] - '0')
            : 0;

    if((device = dos64_open(device_name, DOS64_OPEN_WRITE, 0)) < 0 ||
       !(dos64_ioctl(device, DOS64_IOCTL_GET_INFO, 0) & DOS64_DEVICE_CHAR))
    {
        printf("Invalid device - %s\n", device_name);
        return false;
    }

    if(!(buffer = malloc(buffer_size)) || dos64_hook(DOS64_HOOK_TIMER, (void *)timer_hook, NULL) <= 0 ||
       dos64_hook(DOS64_HOOK_IDLE, (void *)idle_hook, NULL) <= 0 ||
       dos64_service_add(SERVICE, (void *)service, NULL) < 0)
    {
        printf("PRINT cannot stay resident.\n");
        return false;
    }

    printf("Resident part of PRINT installed, printing on %s.\n", device_name);
    return true;
}

int main(int argc, char **argv)
{
    bool installed    = dos64_service_call(SERVICE, PRINT_INSTALLED, 0) == PRINT_SIGNATURE;
    bool device_given = false, setup = false, cancel = false, any_files = false;
    int  code = 0;

    // The switches that set up the resident part, and /T, first.
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/') continue;

        char     letter = (char)toupper((unsigned char)a[1]);
        unsigned n;

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(letter == 'T' && !a[2])
        {
            if(installed)
            {
                int64_t canceled = dos64_service_call(SERVICE, PRINT_CANCEL_ALL, 0);

                if(canceled > 0) printf("All files canceled by operator.\n");
            }

            continue;
        }

        if(letter == 'C' || letter == 'P')
        {
            if(a[2]) goto invalid;

            continue;
        }

        if(a[2] != ':' || !strchr("DBUMSQ", letter)) goto invalid;

        setup = true;

        if(installed) continue;

        bool ok = true;

        switch(letter)
        {
            case 'D':
                snprintf(device_name, sizeof(device_name), "%s", a + 3);
                device_given = true;
                ok           = a[3] != '\0';
                break;
            case 'B':
                ok = number_of(a + 3, 512, 16384, &buffer_size);
                break;
            case 'U':
                ok = number_of(a + 3, 1, 255, &busy_ticks);
                break;
            case 'M':
                ok = number_of(a + 3, 1, 255, &max_ticks);
                break;
            case 'S':
                ok = number_of(a + 3, 1, 255, &slice_ticks);
                break;
            case 'Q':
                ok         = number_of(a + 3, 4, QUEUE_MAX, &n);
                queue_size = n;
                break;
        }

        if(!ok) goto invalid;

        continue;

    invalid:
        printf("Invalid parameter - %s\n", a);
        return 1;
    }

    if(installed && setup) printf("PRINT is already installed: /D, /B, /U, /M, /S and /Q are ignored.\n");

    if(!installed)
    {
        if(!install(device_given)) return 1;

        installed = true;
    }

    // The files, each added or canceled as the last /P or /C before or after it says.
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] == '/')
        {
            char letter = (char)toupper((unsigned char)a[1]);

            if(letter == 'C' || letter == 'P')
            {
                cancel = letter == 'C';

                // It applies to the file before it too.
                if(i > 1 && argv[i - 1][0] != '/' && !queue_files(argv[i - 1], cancel)) code = 1;
            }

            continue;
        }

        any_files = true;

        // A file followed by /C or /P takes it from there.
        if(i + 1 < argc && argv[i + 1][0] == '/' && strchr("CcPp", argv[i + 1][1]) && !argv[i + 1][2]) continue;

        if(!queue_files(a, cancel)) code = 1;
    }

    if(!any_files || code == 0) list();

    // The first PRINT stays: its hooks and its queue go on.
    if(buffer) dos64_keep_resident(code, 0);

    return code;
}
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
 * @file mode.c
 * @brief MODE: sets up the console, the serial ports and the parallel ports, and shows how they are set.
 *
 * The console's modes and lines go through the video calls and its key repeat through the keyboard's; the ports'
 * settings through DOS64's port calls, so they last until DOS64 restarts without anything staying resident.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

#include <mode/parse.h>

static void heading(const char *device)
{
    size_t length = printf("Status for device %s:\n", device) - 1;

    for(size_t i = 0; i < length; i++) putchar('-');

    putchar('\n');
}

static const char *retry_name(unsigned retry)
{
    static const char *const names[] = {"NONE", "E", "B", "P", "R"};

    return retry < 5 ? names[retry] : "NONE";
}

static int console_status(void)
{
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) < 0) return 1;

    int64_t typematic = dos64_keyboard_typematic(0, 0);

    heading("CON");
    printf("Columns=%u\nLines=%u\n", mode.columns, mode.rows);

    if(typematic >= 0) printf("Rate=%u\nDelay=%u\n", (unsigned)(typematic & 0xFF), (unsigned)(typematic >> 8 & 0xFF));

    putchar('\n');

    return 0;
}

static unsigned port_number(bool serial, unsigned n) { return (serial ? DOS64_PORT_COM1 : DOS64_PORT_LPT1) + n - 1; }

static const char stop_names[5][4] = {"", "", "1", "1.5", "2"};

static void serial_status(unsigned n, const dos64_port_settings *s)
{
    static const char *const parities[] = {"NONE", "ODD", "EVEN", "MARK", "SPACE"};
    char                     name[8];

    snprintf(name, sizeof(name), "COM%u", n);
    heading(name);
    printf("Baud=%lu\nParity=%s\nData=%u\nStop=%s\nRetry=%s\n\n", (unsigned long)s->baud,
           parities[s->parity <= DOS64_PARITY_SPACE ? s->parity : 0], s->data_bits,
           stop_names[s->stop_halves <= 4 ? s->stop_halves : 2], retry_name(s->retry));
}

static void rerouted(unsigned n, unsigned to)
{
    if(to)
        printf("LPT%u: rerouted to COM%u:\n", n, to - DOS64_PORT_COM1 + 1);
    else
        printf("LPT%u: not rerouted\n", n);
}

static void parallel_status(unsigned n, const dos64_port_settings *s)
{
    char name[8];

    snprintf(name, sizeof(name), "LPT%u", n);
    heading(name);
    rerouted(n, s->redirect);
    printf("Retry=%s\n", retry_name(s->retry));

    if(!s->present)
        printf("Printer port not present\n");
    else if(!(s->status & DOS64_PRINTER_SELECTED))
        printf("Printer off line\n");
    else if(s->status & DOS64_PRINTER_PAPER_OUT)
        printf("Printer out of paper\n");
    else if(s->status & DOS64_PRINTER_IO_ERROR)
        printf("Printer error\n");
    else
        printf("Printer %s\n", s->status & DOS64_PRINTER_NOT_BUSY ? "ready" : "busy");

    putchar('\n');
}

/** Every device there is, as MS-DOS's MODE listed them: the printers, the console, then the serial ports. */
static int status_all(void)
{
    dos64_port_settings s;

    for(unsigned n = 1; n <= 3; n++)
        if(dos64_port_get(port_number(false, n), &s) >= 0 && (s.present || s.redirect)) parallel_status(n, &s);

    console_status();

    for(unsigned n = 1; n <= 4; n++)
        if(dos64_port_get(port_number(true, n), &s) >= 0 && s.present) serial_status(n, &s);

    return 0;
}

static int not_supported(const char *what)
{
    printf("Function not supported on this computer - %s\n", what);

    return 1;
}

static int display(const mode_request *r)
{
    dos64_video_mode now;

    if(dos64_video_get_mode(&now) < 0) return 1;

    bool     text   = !now.graphics;
    bool     mono   = text && now.number == DOS64_VIDEO_TEXT_MONO;
    unsigned target = text ? now.number : DOS64_VIDEO_TEXT_80X25;
    bool     set    = !text;

    switch(r->adapter)
    {
        case MODE_ADAPTER_KEEP:
            break;
        case MODE_ADAPTER_40:
        case MODE_ADAPTER_CO40:
            target = DOS64_VIDEO_TEXT_40X25;
            break;
        case MODE_ADAPTER_BW40:
            target = 0x00;
            break;
        case MODE_ADAPTER_80:
            target = mono ? DOS64_VIDEO_TEXT_MONO : DOS64_VIDEO_TEXT_80X25;
            break;
        case MODE_ADAPTER_BW80:
            target = 0x02;
            break;
        case MODE_ADAPTER_CO80:
            target = DOS64_VIDEO_TEXT_80X25;
            break;
        case MODE_ADAPTER_MONO:
            target = DOS64_VIDEO_TEXT_MONO;
            break;
    }

    if(r->columns == 40) target = DOS64_VIDEO_TEXT_40X25;

    if(r->columns == 80 && (target == DOS64_VIDEO_TEXT_40X25 || target == 0x00))
        target = mono ? DOS64_VIDEO_TEXT_MONO : DOS64_VIDEO_TEXT_80X25;

    set = set || r->adapter || r->columns;

    // Only the colour 80-column mode has 43 and 50 lines.
    bool eighty = target == DOS64_VIDEO_TEXT_80X25 || target == 0x02;
    char what[16];

    if(r->lines && r->lines != 25 && !eighty)
    {
        snprintf(what, sizeof(what), "%u", r->lines);
        return not_supported(what);
    }

    if(r->shift) return not_supported(r->shift == 'R' ? "R" : "L");

    if(r->test) return not_supported("T");

    if(set && dos64_video_set_mode(target, 0) < 0)
    {
        snprintf(what, sizeof(what), "%u", target);
        return not_supported(what);
    }

    // A new mode starts with 25 lines; LINES= alone keeps the mode.
    unsigned lines = r->lines ? r->lines : set ? 25 : 0;

    if(lines && (set ? lines != 25 : lines != now.rows) && dos64_video_text_rows(lines) < 0)
    {
        snprintf(what, sizeof(what), "%u", lines);
        return not_supported(what);
    }

    if((r->rate || r->delay) && dos64_keyboard_typematic(r->rate, r->delay) < 0) return not_supported("RATE");

    return 0;
}

static int illegal_device(const char *kind, unsigned n)
{
    printf("Illegal device name - %s%u\n", kind, n);

    return 1;
}

static int serial(const mode_request *r)
{
    dos64_port_settings s;
    unsigned            number = port_number(true, r->port);

    if(dos64_port_get(number, &s) < 0 || !s.present) return illegal_device("COM", r->port);

    if(!r->baud && !r->parity && !r->data_bits && !r->stop_halves && !r->retry)
    {
        serial_status(r->port, &s);
        return 0;
    }

    if(r->baud) s.baud = (uint32_t)r->baud;

    if(r->parity) s.parity = (uint8_t)(strchr("NOEMS", r->parity) - "NOEMS");

    if(r->data_bits) s.data_bits = (uint8_t)r->data_bits;

    if(r->retry) s.retry = (uint8_t)(strchr("NEBPR", r->retry) - "NEBPR");

    if(r->stop_halves) s.stop_halves = (uint8_t)r->stop_halves;

    // Two stop bits are one and a half with five data bits, as on the UART.
    if(s.data_bits == 5 && s.stop_halves == 4) s.stop_halves = 3;

    if(s.data_bits > 5 && s.stop_halves == 3)
    {
        if(r->stop_halves)
        {
            printf("Invalid parameter - 1.5\n");
            return 1;
        }

        s.stop_halves = 4;
    }

    if(dos64_port_set(number, &s) < 0)
    {
        printf("Invalid parameter\n");
        return 1;
    }

    dos64_port_get(number, &s);
    printf("COM%u: %lu,%c,%u,%s,%c\n", r->port, (unsigned long)s.baud, "noems"[s.parity], s.data_bits,
           stop_names[s.stop_halves], s.retry ? "-ebpr"[s.retry] : '-');

    return 0;
}

/** A printer that is not ready is MODE's "Printer error", not a question to the user. */
static int fail_critical(const dos64_critical_error *error)
{
    (void)error;

    return DOS64_CRITICAL_FAIL;
}

/** Sends printer control codes, as IBM and Epson printers take them. */
static bool send_to_printer(unsigned n, const char *codes, size_t length)
{
    char name[8];

    snprintf(name, sizeof(name), "LPT%u", n);

    int64_t handle = dos64_open(name, DOS64_OPEN_WRITE, 0);

    if(handle < 0) return false;

    int64_t old = dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)fail_critical);
    bool    ok  = dos64_write(handle, codes, length) == (int64_t)length;

    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)old);
    dos64_close(handle);

    return ok;
}

static int parallel(const mode_request *r)
{
    dos64_port_settings s;
    unsigned            number = port_number(false, r->port);

    if(dos64_port_get(number, &s) < 0) return illegal_device("LPT", r->port);

    bool asked = r->printer_columns || r->printer_lines || r->retry;

    if(!asked && r->status)
    {
        parallel_status(r->port, &s);
        return 0;
    }

    // MODE LPTn alone ends its redirection.
    if(!asked)
    {
        s.redirect = 0;
        dos64_port_set(number, &s);
        rerouted(r->port, 0);
        return 0;
    }

    if(r->retry)
    {
        s.retry = (uint8_t)(strchr("NEBPR", r->retry) - "NEBPR");

        if(dos64_port_set(number, &s) < 0) return illegal_device("LPT", r->port);
    }

    if(r->printer_columns)
    {
        if(!send_to_printer(r->port, r->printer_columns == 132 ? "\x0F" : "\x12", 1))
        {
            printf("Printer error\n");
            return 1;
        }

        printf("LPT%u: set for %u\n", r->port, r->printer_columns);
    }

    if(r->printer_lines)
    {
        if(!send_to_printer(r->port,
                            r->printer_lines == 8 ? "\x1B"
                                                    "0"
                                                  : "\x1B"
                                                    "2",
                            2))
        {
            printf("Printer error\n");
            return 1;
        }

        printf("Printer lines per inch set\n");
    }

    if(r->retry == 'P')
        printf("Infinite retry on parallel printer time-out\n");
    else if(r->retry == 'N')
        printf("No retry on parallel printer time-out\n");

    return 0;
}

static int redirect(const mode_request *r)
{
    dos64_port_settings target, s;

    if(dos64_port_get(port_number(true, r->redirect), &target) < 0 || !target.present)
        return illegal_device("COM", r->redirect);

    if(dos64_port_get(port_number(false, r->port), &s) < 0) return illegal_device("LPT", r->port);

    s.redirect = (uint8_t)port_number(true, r->redirect);

    if(dos64_port_set(port_number(false, r->port), &s) < 0) return illegal_device("LPT", r->port);

    rerouted(r->port, s.redirect);

    return 0;
}

static void help(void)
{
    printf("Configures system devices.\n\n"
           "Display:       MODE [display-adapter][,n][,R|L][,T]\n"
           "               MODE CON[:] [COLS=c] [LINES=n]\n"
           "Typematic:     MODE CON[:] [RATE=r] [DELAY=d]\n"
           "Serial port:   MODE COMm[:] [b[,p[,d[,s[,r]]]]]\n"
           "               MODE COMm[:] [BAUD=b] [PARITY=p] [DATA=d] [STOP=s] [RETRY=r]\n"
           "Printer port:  MODE LPTn[:] [c][,[l][,r]]\n"
           "               MODE LPTn[:] [COLS=c] [LINES=l] [RETRY=r]\n"
           "Redirection:   MODE LPTn[:]=COMm[:]\n"
           "Code pages:    MODE device CP PREPARE|SELECT|REFRESH|/STATUS\n"
           "Status:        MODE [device] [/STATUS]\n\n"
           "  display-adapter  40, 80, BW40, BW80, CO40, CO80 or MONO.\n"
           "  n, LINES=n       Lines on the screen: 25, 43 or 50.\n"
           "  COLS=c           Columns on the screen (40 or 80) or the printer (80 or 132).\n"
           "  RATE=r           Key repeat rate, from 1 (2 a second) to 32 (30 a second).\n"
           "  DELAY=d          Delay before keys repeat: 1 to 4 quarters of a second.\n"
           "  b, BAUD=b        110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600\n"
           "                   or 115200; the first two digits are enough.\n"
           "  p, PARITY=p      N (none), E (even), O (odd), M (mark) or S (space).\n"
           "  d, DATA=d        Data bits, 5 to 8.\n"
           "  s, STOP=s        Stop bits: 1, 1.5 or 2.\n"
           "  r, RETRY=r       On a time-out: E (error), B (busy), P (retry until accepted),\n"
           "                   R (ready, dropping the output) or N (none).\n"
           "  l, LINES=l       Printer lines an inch, 6 or 8.\n\n"
           "Settings left out keep their current values.\n");
}

int main(int argc, char **argv)
{
    char arguments[512] = "";

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            help();
            return 0;
        }

        size_t used = strlen(arguments);

        snprintf(arguments + used, sizeof(arguments) - used, "%s%s", used ? " " : "", argv[i]);
    }

    mode_request r;

    switch(mode_parse(arguments, &r))
    {
        case MODE_OK:
            break;
        case MODE_INVALID_PARAMETER:
            printf("Invalid parameter - %s\n", r.bad);
            return 1;
        case MODE_INVALID_DEVICE:
            printf("Illegal device name - %s\n", r.bad);
            return 1;
        case MODE_INVALID_BAUD:
            printf("Invalid baud rate specified\n");
            return 1;
        case MODE_TOO_MANY:
            printf("Too many parameters - %s\n", r.bad);
            return 1;
    }

    switch(r.action)
    {
        case MODE_STATUS_ALL:
            return status_all();
        case MODE_CON_STATUS:
            return console_status();
        case MODE_DISPLAY:
            return display(&r);
        case MODE_SERIAL:
            return serial(&r);
        case MODE_PARALLEL:
            return parallel(&r);
        case MODE_REDIRECT:
            return redirect(&r);
        case MODE_CODEPAGE:
            break;
    }

    printf("Code page operation not supported on this device\n");

    return 1;
}
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file terminal.c
 * @brief A terminal for a serial port: its speed, parity, data and stop bits and flow control set, what comes in
 * shown and what is typed sent, a break sent, and a Hayes modem's commands for dialling and hanging up.
 *
 * TERMINAL [COMn] [speed] [/P:N|O|E|M|S] [/D:5-8] [/S:1|2] [/F:NONE|XON|RTS] opens COM1 at 9600 bits a second, with
 * no parity, 8 data bits, 1 stop bit and no flow control, unless told otherwise. The port is opened as a file, by its
 * device name, read only when the system says bytes are waiting, and set up as MODE COMn sets it up. Its settings are
 * put back as they were at the end.
 *
 * The keys: Alt+D dials a number (ATDT), Alt+H hangs up (+++ then ATH0), Alt+I resets the modem (ATZ), Alt+B sends a
 * break, Alt+S changes the speed, Alt+E turns the local echo on and off, and Alt+X ends; any other key is sent.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/// The scan codes of the Alt keys TERMINAL answers, as the key word's high byte has them with no character.
#define ALT_E 0x12
#define ALT_I 0x17
#define ALT_S 0x1F
#define ALT_D 0x20
#define ALT_H 0x23
#define ALT_X 0x2D
#define ALT_B 0x30

/// The modem status register's lines.
#define MSR_CTS 0x10
#define MSR_DSR 0x20
#define MSR_RI  0x40
#define MSR_DCD 0x80

#define TEXT   0x07  ///< The window's colours.
#define STATUS 0x1F  ///< The status row's.
#define HELP   0x70  ///< The keys' row's.

static unsigned rows = 25;
static unsigned row  = 1, column;  ///< The terminal's cursor, in the window from row 1 to rows - 2.
static int64_t  port_handle;
static unsigned port;
static int      echo;

static const uint32_t speeds[] = {300, 1200, 2400, 9600, 19200, 38400, 57600, 115200};

/**
 * Writes @p text at row @p at, padded to the screen's width with blanks, in @p attribute. The row is written as cells:
 * a string written as INT 10h AH=13h wrote it goes on as a teletype, and its last character on the last row would
 * scroll the screen up.
 */
static void put_row(unsigned at, const char *text, unsigned attribute)
{
    uint16_t cells[80];
    size_t   length = strlen(text);

    for(size_t i = 0; i < 80; i++) cells[i] = (uint16_t)(attribute << 8 | (uint8_t)(i < length ? text[i] : ' '));

    dos64_video_write_cells(at, 0, cells, 80);
}

/** The status row: the port's settings, the modem's lines and the errors counted, read back from the port. */
static void show_status(void)
{
    static const char   parities[] = "NOEMS";
    static const char  *flows[]    = {"no flow control", "XON/XOFF", "RTS/CTS"};
    dos64_port_settings s;
    char                text[96];

    if(dos64_port_get(port, &s) < 0) return;

    unsigned flow = s.flow & DOS64_FLOW_XON ? 1 : s.flow & DOS64_FLOW_OCTS ? 2 : 0;
    unsigned errors =
        s.errors[DOS64_PORT_ERROR_OVERRUN] + s.errors[DOS64_PORT_ERROR_PARITY] + s.errors[DOS64_PORT_ERROR_FRAMING];

    snprintf(text, sizeof(text), " COM%u %lu %c%u%s %s | %s %s %s %s | Echo %s | Errors %u", port,
             (unsigned long)s.baud, parities[s.parity % 5], s.data_bits,
             s.stop_halves == 2   ? "1"
             : s.stop_halves == 3 ? "1.5"
                                  : "2",
             flows[flow], s.modem_status & MSR_DCD ? "DCD" : "dcd", s.modem_status & MSR_CTS ? "CTS" : "cts",
             s.modem_status & MSR_DSR ? "DSR" : "dsr", s.modem_status & MSR_RI ? "RI" : "ri", echo ? "on" : "off",
             errors);
    put_row(0, text, STATUS);
}

static void show_help(void)
{
    put_row(rows - 1, " Alt+D Dial  Alt+H Hang up  Alt+I Reset  Alt+B Break  Alt+S Speed  Alt+E Echo  Alt+X Exit",
            HELP);
}

/** Shows a character in the window, as a teletype: carriage return, line feed, backspace, tab and bell understood. */
static void show_char(uint8_t c)
{
    dos64_rect window = {1, 0, (uint16_t)(rows - 2), 79};

    switch(c)
    {
        case '\r':
            column = 0;
            break;
        case '\n':
            row++;
            break;
        case '\b':
            if(column) column--;
            break;
        case '\t':
            column = (column + 8) & ~7U;
            break;
        case '\a':
            dos64_beep(400, 100);
            break;
        default:
        {
            uint16_t cell = (uint16_t)(TEXT << 8 | c);

            if(column >= 80)
            {
                column = 0;
                row++;
            }

            if(row > window.bottom)
            {
                dos64_video_scroll(&window, 1, TEXT);
                row = window.bottom;
            }

            dos64_video_write_cells(row, column++, &cell, 1);
        }
    }

    if(column > 80) column = 80;

    // A line feed at the bottom scrolls the window up a line.
    if(row > window.bottom)
    {
        dos64_video_scroll(&window, 1, TEXT);
        row = window.bottom;
    }

    dos64_video_set_cursor(row, column < 80 ? column : 79, 0);
}

/** Sends @p length bytes to the port, and shows them too with the local echo on. */
static void send(const char *bytes, size_t length)
{
    dos64_write(port_handle, bytes, length);

    if(echo)
        for(size_t i = 0; i < length; i++) show_char((uint8_t)bytes[i]);
}

/** Shows what the port received: as many bytes as it has waiting, which reading them does not wait for. */
static void receive(void)
{
    dos64_port_settings s;
    uint8_t             buffer[256];

    while(dos64_ioctl(port_handle, DOS64_IOCTL_INPUT, 0) == 1 && dos64_port_get(port, &s) >= 0 && s.unread)
    {
        int64_t got = dos64_read(port_handle, buffer, s.unread < sizeof(buffer) ? s.unread : sizeof(buffer));

        if(got <= 0) break;

        for(int64_t i = 0; i < got; i++) show_char(buffer[i]);
    }
}

/** Waits @p milliseconds, showing what comes in meanwhile: a modem wants a second of quiet around its escape. */
static void pause_receiving(unsigned milliseconds)
{
    for(unsigned waited = 0; waited < milliseconds; waited += 20)
    {
        receive();
        dos64_sleep(20);
    }
}

/** Asks for a line in the keys' row; returns its length, or -1 when Esc was pressed. */
static int ask(const char *prompt, char *answer, size_t size)
{
    size_t length = 0;
    char   text[96];

    answer[0] = 0;

    for(;;)
    {
        snprintf(text, sizeof(text), " %s %s_", prompt, answer);
        put_row(rows - 1, text, HELP);

        int64_t word;

        while((word = dos64_keyboard_read()) < 0)
        {
            receive();
            dos64_sleep(10);
        }

        char c = (char)(word & 0xFF);

        if(c == '\r') break;

        if(c == 0x1B)
        {
            show_help();
            return -1;
        }

        if(c == '\b' && length)
            answer[--length] = 0;
        else if(c >= ' ' && length + 1 < size)
        {
            answer[length++] = c;
            answer[length]   = 0;
        }
    }

    show_help();
    return (int)length;
}

/** The terminal's settings, from the command line. */
typedef struct
{
    unsigned port;
    uint32_t baud;
    uint8_t  parity, data_bits, stop_halves, flow, rts;
} options;

/** Reads the command line's port, speed and switches into @p o; returns 0, or -1 for one that makes no sense. */
static int parse(int argc, char **argv, options *o)
{
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];
        char        v = (char)toupper((unsigned char)(a[0] && a[1] && a[2] ? a[3] : 0));

        if(!dos64_strnicmp(a, "COM", 3) && v >= '1' && v <= '4' && !a[4])
            o->port = (unsigned)(v - '0');
        else if(isdigit((unsigned char)a[0]))
            o->baud = (uint32_t)strtoul(a, NULL, 10);
        else if(!dos64_strnicmp(a, "/P:", 3) && v && strchr("NOEMS", v))
            o->parity = (uint8_t)(strchr("NOEMS", v) - "NOEMS");  // DOS64_PARITY_NONE, _ODD, _EVEN, _MARK, _SPACE.
        else if(!dos64_strnicmp(a, "/D:", 3) && v >= '5' && v <= '8' && !a[4])
            o->data_bits = (uint8_t)(v - '0');
        else if(!dos64_strnicmp(a, "/S:", 3) && (v == '1' || v == '2') && !a[4])
            o->stop_halves = (uint8_t)((v - '0') * 2);
        else if(!dos64_stricmp(a, "/F:NONE"))
        {
            o->flow = 0;
            o->rts  = DOS64_SIGNAL_ON;
        }
        else if(!dos64_stricmp(a, "/F:XON"))
        {
            // Software flow control: XOFF (Ctrl+S) stops the other side, and XON (Ctrl+Q) lets it go on.
            o->flow = DOS64_FLOW_XON;
            o->rts  = DOS64_SIGNAL_ON;
        }
        else if(!dos64_stricmp(a, "/F:RTS"))
        {
            // Hardware handshake: the port sends only while CTS is on, and lowers RTS when its buffer fills.
            o->flow = DOS64_FLOW_OCTS;
            o->rts  = DOS64_SIGNAL_HANDSHAKE;
        }
        else
            return -1;
    }

    return o->baud >= 50 && o->baud <= 115200 ? 0 : -1;
}

int main(int argc, char **argv)
{
    // The terminal's settings unless the command line says otherwise: COM1, 9600 bits a second, N81, no flow control.
    options o = {1, 9600, DOS64_PARITY_NONE, 8, 2, 0, DOS64_SIGNAL_ON};

    if(argc > 1 && !strcmp(argv[1], "/?"))
    {
        printf("A terminal for a serial port.\n\n"
               "TERMINAL [COMn] [speed] [/P:N|O|E|M|S] [/D:5-8] [/S:1|2] [/F:NONE|XON|RTS]\n");
        return 0;
    }

    if(parse(argc, argv, &o) < 0)
    {
        printf("Invalid parameter. TERMINAL /? shows them.\n");
        return 1;
    }

    // The port's settings as they are, kept to be put back at the end.
    dos64_port_settings before, s;

    port = o.port;

    if(dos64_port_get(port, &before) < 0 || !before.present)
    {
        printf("There is no COM%u.\n", port);
        return 1;
    }

    s             = before;
    s.baud        = o.baud;
    s.parity      = o.parity;
    s.data_bits   = o.data_bits;
    s.stop_halves = o.stop_halves;
    s.flow        = o.flow;
    s.rts         = o.rts;
    s.dtr         = DOS64_SIGNAL_ON;  // DTR on tells a modem the terminal is there; off, it hangs up.
    s.retry       = DOS64_RETRY_NONE;
    s.timeout     = 0;

    if(dos64_port_set(port, &s) < 0)
    {
        printf("COM%u does not take these settings.\n", port);
        return 1;
    }

    // The port as a file, by its device name, in raw mode, which passes every byte as it is.
    char name[] = "COM1";

    name[3]     = (char)('0' + port);
    port_handle = dos64_open(name, DOS64_OPEN_READ_WRITE, 0);

    if(port_handle < 0)
    {
        printf("COM%u cannot be opened.\n", port);
        dos64_port_set(port, &before);
        return 1;
    }

    int64_t info = dos64_ioctl(port_handle, DOS64_IOCTL_GET_INFO, 0);

    if(info >= 0) dos64_ioctl(port_handle, DOS64_IOCTL_SET_INFO, (uint64_t)(info | DOS64_DEVICE_RAW) & 0xFF);

    dos64_video_mode mode;
    dos64_rect       all;

    dos64_video_get_mode(&mode);
    rows = mode.rows;
    all  = (dos64_rect){0, 0, (uint16_t)(rows - 1), 79};
    dos64_video_scroll(&all, 0, TEXT);
    show_help();
    dos64_video_set_cursor(row, column, 0);

    unsigned speed = 3;

    for(unsigned i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
        if(speeds[i] == s.baud) speed = i;

    for(int done = 0; !done;)
    {
        receive();
        show_status();

        int64_t word = dos64_keyboard_read();

        if(word < 0)
        {
            dos64_sleep(10);
            continue;
        }

        char number[40];
        char c = (char)(word & 0xFF);

        if(c)
        {
            send(&c, 1);
            continue;
        }

        switch(word >> 8 & 0xFF)
        {
            case ALT_X:
                done = 1;
                break;
            case ALT_E:
                echo = !echo;
                break;
            case ALT_B:
                // A break holds the line at space for longer than a character: a quarter of a second here.
                dos64_port_break(port, 250);
                break;
            case ALT_I:
                send("ATZ\r", 4);
                break;
            case ALT_D:
                // ATDT dials by tones; the modem answers CONNECT, with the speed, or NO CARRIER, BUSY or NO ANSWER.
                if(ask("Number to dial:", number, sizeof(number)) > 0)
                {
                    char command[48];
                    int  length = snprintf(command, sizeof(command), "ATDT%s\r", number);

                    send(command, (size_t)length);
                }
                break;
            case ALT_H:
                // Online, a modem leaves the data for its commands at +++ between a second of quiet each side.
                pause_receiving(1100);
                send("+++", 3);
                pause_receiving(1100);
                send("ATH0\r", 5);
                break;
            case ALT_S:
                speed  = (speed + 1) % (sizeof(speeds) / sizeof(speeds[0]));
                s.baud = speeds[speed];
                dos64_port_set(port, &s);
                break;
        }
    }

    dos64_close(port_handle);
    dos64_port_set(port, &before);
    dos64_video_scroll(&all, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}
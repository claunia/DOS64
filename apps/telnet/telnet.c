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
 * @file telnet.c
 * @brief TELNET: a TELNET client, its screen a terminal emulator for the hosts' programs.
 *
 *     TELNET host [port] [/TERM:type]
 *
 * Connects to @c host's TELNET server (port 23 unless given) and shows what it sends as an xterm would, on the whole
 * text screen, through term.c; protocol.c speaks the protocol. On port 23 the client asks for the server's echo and
 * offers its terminal's type (XTERM, then VT100, then ANSI, or /TERM:'s alone) and size; on other ports it only
 * answers, so that it can talk to other text protocols' servers. Keys go to the host: Enter as CR LF, Backspace as
 * DEL, the arrows, Home, End, Insert, Delete, Page Up and Down, F1 to F12 and Shift+Tab as xterm sends them, Alt+key
 * as ESC and the key, typed characters in UTF-8. Ctrl+] opens the "telnet>" prompt on the bottom row: QUIT (or
 * CLOSE) ends the connection, SEND AYT, BRK, IP, AO, EC, EL or NOP sends that command, STATUS shows the connection,
 * and an empty line goes back. Characters the code page lacks are shown as near as it has them: box drawing as
 * single lines, or as ASCII, and '?' for the rest. When the connection ends, the host's last screen stays, as a
 * Unix terminal's does, and the prompt comes back below its cursor.
 */

#include <ctype.h>
#include <dos64/dos64.h>
#include <nls/codepage.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "protocol.h"
#include "term.h"

#define ESCAPE_KEY 0x1D  ///< Ctrl+], as Unix's telnet.

static term                t;
static telnet              session;
static const nls_codepage *codepage;
static int64_t             sock = -1;
static unsigned            columns, rows;
static char                host_name[256];
static unsigned            host_port;

/** The console's code page, which CHCP set: 437 when lib/nls does not know it. */
static const nls_codepage *active_codepage(void)
{
    int64_t             active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    const nls_codepage *found  = active > 0 ? nls_codepage_find((uint16_t)active) : NULL;

    return found ? found : nls_codepage_find(437);
}

/** The glyphs of bytes 1 to 31 and 127, which every DOS font has: Unicode, from 1. */
static const uint16_t low_glyphs[32] = {
    0,      0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9,
    0x2642, 0x2640, 0x266A, 0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7,
    0x25AC, 0x21A8, 0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
};

/** Characters with a near one: the heavy, rounded and dashed lines as single lines, and typographic marks. */
static const uint16_t near_ones[][2] = {
    {0x2501, 0x2500},
    {0x2503, 0x2502},
    {0x2504, 0x2500},
    {0x2505, 0x2500},
    {0x2506, 0x2502},
    {0x2507, 0x2502},
    {0x2508, 0x2500},
    {0x2509, 0x2500},
    {0x250A, 0x2502},
    {0x250B, 0x2502},
    {0x250F, 0x250C},
    {0x2513, 0x2510},
    {0x2517, 0x2514},
    {0x251B, 0x2518},
    {0x2523, 0x251C},
    {0x252B, 0x2524},
    {0x2533, 0x252C},
    {0x253B, 0x2534},
    {0x254B, 0x253C},
    {0x254C, 0x2500},
    {0x254D, 0x2500},
    {0x254E, 0x2502},
    {0x254F, 0x2502},
    {0x256D, 0x250C},
    {0x256E, 0x2510},
    {0x256F, 0x2518},
    {0x2570, 0x2514},
    {0x2574, 0x2500},
    {0x2576, 0x2500},
    {0x2575, 0x2502},
    {0x2577, 0x2502},
    {0x25B3, 0x25B2},
    {0x25B5, 0x25B2},
    {0x25B4, 0x25B2},
    {0x25B6, 0x25BA},
    {0x25B8, 0x25BA},
    {0x25BD, 0x25BC},
    {0x25BF, 0x25BC},
    {0x25BE, 0x25BC},
    {0x25C0, 0x25C4},
    {0x25C2, 0x25C4},
    {0x2713, 0x221A},
    {0x2714, 0x221A},
    {0x25C6, 0x2666},
    {0x25CF, 0x2022},
    {0x2219, 0x2022},
    {0x23BA, 0x2500},
    {0x23BB, 0x2500},
    {0x23BC, 0x2500},
    {0x23BD, 0x2500},
    {0x00A0, 0x0020},
    {0x2018, 0x0027},
    {0x2019, 0x0027},
    {0x201C, 0x0022},
    {0x201D, 0x0022},
    {0x2010, 0x002D},
    {0x2013, 0x002D},
    {0x2014, 0x002D},
    {0x2026, 0x002E},
    {0x2212, 0x002D},
};

/** Byte @p character shows as, when the code page or the low glyphs have it. */
static bool byte_of(uint32_t character, uint8_t *byte)
{
    if(character >= 0x20 && character < 0x7F)
    {
        *byte = (uint8_t)character;
        return true;
    }

    if(nls_unicode_to_byte(codepage, character, byte) && *byte >= 0x80) return true;

    for(uint8_t i = 1; i < 32; i++)
        if(low_glyphs[i] == character)
        {
            *byte = i;
            return true;
        }

    if(character == 0x2302)
    {
        *byte = 0x7F;
        return true;
    }

    return false;
}

static uint8_t glyph(uint32_t character)
{
    uint8_t byte;

    if(byte_of(character, &byte)) return byte;

    for(size_t i = 0; i < sizeof(near_ones) / sizeof(near_ones[0]); i++)
        if(near_ones[i][0] == character && byte_of(near_ones[i][1], &byte)) return byte;

    // Box drawing the code page lacks altogether, as ASCII.
    if(character >= 0x2500 && character <= 0x257F)
    {
        static const uint16_t across[] = {0x2500, 0x2501, 0x2504, 0x2505, 0x2508, 0x2509, 0x254C, 0x254D, 0x2550};
        static const uint16_t down[]   = {0x2502, 0x2503, 0x2506, 0x2507, 0x250A, 0x250B, 0x254E, 0x254F, 0x2551};

        for(size_t i = 0; i < sizeof(across) / sizeof(across[0]); i++)
            if(character == across[i]) return '-';

        for(size_t i = 0; i < sizeof(down) / sizeof(down[0]); i++)
            if(character == down[i]) return '|';

        return '+';
    }

    return '?';
}

/** The VGA attribute of a cell: ANSI's colour order is BGR where VGA's is RGB. */
static uint8_t attribute_of(const term_cell *cell)
{
    static const uint8_t vga[8] = {0, 4, 2, 6, 1, 5, 3, 7};
    uint8_t              fg = cell->foreground, bg = cell->background;

    if((cell->attributes & TERM_BOLD) && fg < 8) fg += 8;

    if(cell->attributes & TERM_REVERSE)
    {
        uint8_t swap = fg;

        fg = bg;
        bg = swap;
    }

    if(cell->attributes & TERM_INVISIBLE) fg = bg;

    return (uint8_t)((vga[bg & 7] | (bg & 8)) << 4 | vga[fg & 7] | (fg & 8));
}

static void show(void)
{
    uint16_t line[256];

    for(int y = 0; y < t.rows; y++)
    {
        if(!t.dirty[y]) continue;

        const term_cell *cells = term_row(&t, y);

        for(int x = 0; x < t.columns; x++)
            line[x] = (uint16_t)(glyph(cells[x].character) | attribute_of(&cells[x]) << 8);

        dos64_video_write_cells((unsigned)y, 0, line, (size_t)t.columns);
    }

    term_clean(&t);

    int x = t.cursor.x;

    dos64_video_set_cursor((unsigned)t.cursor.y, (unsigned)x, 0);
}

static unsigned visible_shape;

static void cursor_visible(bool visible)
{
    static int shown = -1;

    if(shown == (int)visible) return;

    shown = visible;
    dos64_video_cursor_shape(visible_shape >> 8 & 0xFF, visible_shape & 0xFF, !visible);
}

static bool flush_output(void)
{
    uint8_t buffer[1024];
    char    reply[TERM_REPLY_MAX];
    size_t  n = term_take_reply(&t, reply, sizeof(reply));

    if(n) telnet_send(&session, reply, n);

    while((n = telnet_take_output(&session, buffer, sizeof(buffer))))
        for(size_t sent = 0; sent < n;)
        {
            int64_t r = dos64_send(sock, buffer + sent, n - sent);

            if(r == -DOS64_E_WOULD_BLOCK)
            {
                dos64_net_poll poll = {(int32_t)sock, DOS64_POLL_WRITE, 0};

                dos64_poll(&poll, 1, 100);
                continue;
            }

            if(r < 0) return false;

            sent += (size_t)r;
        }

    return true;
}

/** Data typed for the host: shown here too when the host does not echo it. */
static void type_bytes(const void *data, size_t length)
{
    telnet_send(&session, data, length);

    if(!telnet_remote_echo(&session)) term_write(&t, data, length);
}

/** Writes @p text on the bottom row, in reverse, for the prompt. */
static void prompt_row(const char *text)
{
    uint16_t line[256];
    size_t   length = strlen(text);

    for(unsigned x = 0; x < columns; x++) line[x] = (uint16_t)((x < length ? (uint8_t)text[x] : ' ') | 0x70 << 8);

    dos64_video_write_cells(rows - 1, 0, line, columns);
    dos64_video_set_cursor(rows - 1, length < columns ? (unsigned)length : columns - 1, 0);
}

/** Waits for a key: its word. */
static unsigned wait_key(void)
{
    int64_t key;

    while((key = dos64_keyboard_read()) < 0)
    {
        dos64_net_poll poll = {(int32_t)sock, DOS64_POLL_READ, 0};

        dos64_poll(&poll, 1, 20);
    }

    return (unsigned)key;
}

/** The "telnet>" prompt: false to end the connection. */
static bool escape_prompt(void)
{
    char line[64];
    char text[300];

    cursor_visible(true);

    for(;;)
    {
        size_t length = 0;

        line[0] = '\0';

        for(;;)
        {
            snprintf(text, sizeof(text), "telnet> %s", line);
            prompt_row(text);

            unsigned key = wait_key();
            uint8_t  c   = (uint8_t)key;

            if(c == '\r') break;

            if(c == 27)
            {
                length = 0;
                break;
            }

            if(c == 8 && length)
                line[--length] = '\0';
            else if(c >= 0x20 && c < 0x7F && length < sizeof(line) - 1)
            {
                line[length++] = (char)c;
                line[length]   = '\0';
            }
        }

        line[length] = '\0';

        char *word = line, *rest;

        while(*word == ' ') word++;

        for(rest = word; *rest && *rest != ' '; rest++) *rest = (char)toupper((unsigned char)*rest);

        while(*rest == ' ') *rest++ = '\0';

        for(char *c = rest; *c; c++) *c = (char)toupper((unsigned char)*c);

        if(!*word) break;

        if(!strcmp(word, "QUIT") || !strcmp(word, "CLOSE") || !strcmp(word, "Q")) return false;

        static const struct
        {
            const char *name;
            uint8_t     command;
        } commands[] = {
            {"AYT", TELNET_AYT},
            {"BRK", TELNET_BRK},
            { "IP",  TELNET_IP},
            { "AO",  TELNET_AO},
            { "EC",  TELNET_EC},
            { "EL",  TELNET_EL},
            {"NOP", TELNET_NOP},
        };

        bool done = false;

        if(!strcmp(word, "SEND"))
            for(size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
                if(!strcmp(rest, commands[i].name))
                {
                    telnet_send_command(&session, commands[i].command);
                    done = true;
                }

        if(done) break;

        if(!strcmp(word, "STATUS"))
            snprintf(text, sizeof(text), "Connected to %s port %u; terminal %ux%u, %s echo, %s. Press a key.",
                     host_name, host_port, columns, rows, telnet_remote_echo(&session) ? "remote" : "local",
                     telnet_his(&session, TELNET_BINARY) ? "binary" : "text");
        else
            snprintf(text, sizeof(text),
                     "QUIT, SEND AYT|BRK|IP|AO|EC|EL|NOP, STATUS, or Enter to go back. Press a key.");

        prompt_row(text);
        wait_key();
    }

    term_touch(&t);
    return true;
}

/** The letter of an Alt key's scan code, or 0. */
static char alt_letter(uint8_t scan)
{
    static const char top[] = "qwertyuiop", middle[] = "asdfghjkl", bottom[] = "zxcvbnm";

    if(scan >= 0x10 && scan <= 0x19) return top[scan - 0x10];
    if(scan >= 0x1E && scan <= 0x26) return middle[scan - 0x1E];
    if(scan >= 0x2C && scan <= 0x32) return bottom[scan - 0x2C];
    if(scan >= 0x78 && scan <= 0x80) return (char)('1' + scan - 0x78);
    if(scan == 0x81) return '0';
    return 0;
}

/** Sends key word @p key: false when the user ends the connection. */
static bool key_pressed(unsigned key)
{
    uint8_t c = (uint8_t)key, scan = (uint8_t)(key >> 8);
    char    bytes[8];
    size_t  n = 0;

    if(c == ESCAPE_KEY) return escape_prompt();

    if(c && c != 0xE0)
    {
        if(c == '\r')
        {
            telnet_send_enter(&session);

            if(!telnet_remote_echo(&session)) term_write(&t, "\r\n", 2);

            return true;
        }

        if(c == 8 && scan == 0x0E)
        {
            telnet_send(&session, "\x7F", 1);

            if(!telnet_remote_echo(&session)) term_write(&t, "\b \b", 3);

            return true;
        }

        if(c < 0x80)
            bytes[n++] = (char)c;
        else
            n = nls_utf8_encode(nls_byte_to_unicode(codepage, c), bytes);

        type_bytes(bytes, n);
        return true;
    }

    static const struct
    {
        uint8_t       scan;
        term_key_code key;
    } keys[] = {
        {0x48,        TERM_KEY_UP},
        {0x50,      TERM_KEY_DOWN},
        {0x4D,     TERM_KEY_RIGHT},
        {0x4B,      TERM_KEY_LEFT},
        {0x47,      TERM_KEY_HOME},
        {0x4F,       TERM_KEY_END},
        {0x52,    TERM_KEY_INSERT},
        {0x53,    TERM_KEY_DELETE},
        {0x49,   TERM_KEY_PAGE_UP},
        {0x51, TERM_KEY_PAGE_DOWN},
        {0x85,   TERM_KEY_F1 + 10},
        {0x86,   TERM_KEY_F1 + 11},
    };

    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if(keys[i].scan == scan) n = term_key(&t, keys[i].key, bytes);

    if(scan >= 0x3B && scan <= 0x44) n = term_key(&t, (term_key_code)(TERM_KEY_F1 + scan - 0x3B), bytes);

    if(scan == 0x0F) n = (size_t)snprintf(bytes, sizeof(bytes), "\033[Z");

    char letter = alt_letter(scan);

    if(!n && letter)
    {
        bytes[n++] = '\033';
        bytes[n++] = letter;
    }

    if(n) telnet_send(&session, bytes, n);

    return true;
}

static int on_ctrl_c(void)
{
    // Ctrl+C is a key for the host, which gets it as typed.
    return 1;
}

static int usage(void)
{
    printf("Connects to a host's TELNET server.\n\n"
           "TELNET host [port] [/TERM:type]\n\n"
           "  host        The host's name or address.\n"
           "  port        The server's port: 23 unless given.\n"
           "  /TERM:type  The terminal type to tell the host: XTERM, VT100 and ANSI unless\n"
           "              given.\n\n"
           "Ctrl+] opens the telnet> prompt: QUIT ends the connection.\n");
    return 1;
}

int main(int argc, char **argv)
{
    const char *host = NULL, *type = NULL;
    unsigned    port = 23;

    for(int i = 1; i < argc; i++)
        if((argv[i][0] == '/' || argv[i][0] == '-') && argv[i][1] == '?')
            return usage(), 0;
        else if(dos64_strnicmp(argv[i], "/TERM:", 6) == 0 && argv[i][6])
            type = argv[i] + 6;
        else if(!host && argv[i][0] != '/')
            host = argv[i];
        else if(host && isdigit((unsigned char)argv[i][0]))
            port = (unsigned)strtoul(argv[i], NULL, 10);
        else
        {
            printf("Invalid parameter - %s\n", argv[i]);
            return 1;
        }

    if(!host || !port || port > 65535) return usage();

    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) < 0 || mode.graphics)
    {
        printf("TELNET needs a text mode.\n");
        return 1;
    }

    columns = mode.columns > 256 ? 256 : mode.columns;
    rows    = mode.rows;

    uint32_t address;

    if(dos64_net_resolve(host, &address, 1) < 1)
    {
        printf("Unknown host %s.\n", host);
        return 1;
    }

    printf("Connecting to %s (%u.%u.%u.%u) port %u...\n", host, address >> 24, address >> 16 & 0xFF,
           address >> 8 & 0xFF, address & 0xFF, port);

    sock = dos64_socket(DOS64_SOCKET_STREAM);

    if(sock < 0 || dos64_set_socket_option(sock, DOS64_SOCKET_TIMEOUT, 20000) < 0 ||
       dos64_connect(sock, address, (uint16_t)port) < 0)
    {
        printf("Cannot connect to %s port %u.\n", host, port);

        if(sock >= 0) dos64_close_socket(sock);

        return 1;
    }

    // Receiving takes what came: no call waits.
    dos64_set_socket_option(sock, DOS64_SOCKET_NONBLOCKING, 1);

    static const char *const types[] = {"XTERM", "VT100", "ANSI"};
    const char *const        mine[]  = {type};

    if(!term_init(&t, (int)columns, (int)rows))
    {
        printf("Not enough memory.\n");
        dos64_close_socket(sock);
        return 1;
    }

    snprintf(host_name, sizeof(host_name), "%s", host);
    host_port = port;
    codepage  = active_codepage();
    telnet_init(&session, type ? mine : types, type ? 1 : 3, (uint16_t)columns, (uint16_t)rows);

    if(port == 23) telnet_negotiate(&session);

    unsigned row = 0, column = 0;

    dos64_video_get_cursor(0, &row, &column, &visible_shape);

    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_ctrl_c);
    dos64_video_blink(0);
    term_touch(&t);

    const char *ending = "Connection closed by the host.";
    bool        going  = flush_output();

    if(!going) ending = "The connection failed.";

    while(going)
    {
        uint8_t        in[4096], data[4096];
        dos64_net_poll poll = {(int32_t)sock, DOS64_POLL_READ, 0};
        int64_t        key;

        show();
        cursor_visible(t.cursor_visible);
        dos64_poll(&poll, 1, 20);

        int64_t got = dos64_receive(sock, in, sizeof(in));

        if(got > 0)
            term_write(&t, data, telnet_receive(&session, in, (size_t)got, data));
        else if(got == 0 || (got < 0 && got != -DOS64_E_WOULD_BLOCK && got != -DOS64_E_TIMED_OUT))
            break;

        while(going && (key = dos64_keyboard_read()) >= 0)
            if(!key_pressed((unsigned)key))
            {
                going  = false;
                ending = "Connection closed.";
            }

        if(going && !flush_output())
        {
            ending = "The connection failed.";
            break;
        }
    }

    // The host's last screen stays; the message goes on the line after its cursor, in the console's colours.
    show();

    int last_row = t.cursor.y, last_column = t.cursor.x;

    dos64_close_socket(sock);
    term_free(&t);
    dos64_video_blink(1);
    dos64_video_cursor_shape(visible_shape >> 8 & 0xFF, visible_shape & 0xFF, 0);
    dos64_video_set_cursor((unsigned)last_row, 0, 0);
    printf("%s%s\n", last_column ? "\n" : "", ending);
    return 0;
}
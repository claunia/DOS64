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
 * @file inputcmds.c
 * @brief COMMAND.COM's input commands: INKEY, INPUT, ESET, KEYBD and KEYSTACK.
 *
 * INKEY and INPUT read standard input when it is not the keyboard, a key or a line of it. KEYSTACK puts its keys in
 * the keyboard's type-ahead buffer, which programs read as DOS64 runs them; it needs no KSTACK.COM, and /W, a delay
 * between keys, is accepted and passed over.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <shell/edit.h>
#include <shell/keys.h>

#include "command.h"

#define MAX_NAMES 64

/** INKEY's and INPUT's switches, prompt and variable. */
typedef struct
{
    char letters[32];
    long wait;       ///< /W: seconds to wait for the first key, or -1.
    long length;     ///< /L: the most characters INPUT takes.
    char keys[256];  ///< /K: the keys INKEY takes.
    char prompt[LINE_MAX_BYTES];
    char variable[128];
} input_options;

static bool option(const input_options *o, char letter) { return strchr(o->letters, letter) != NULL; }

/**
 * Reads switches, the letters of @p allowed, then the prompt, then %%var or %var at the end. False after saying why
 * it is not valid.
 */
static bool read_options(const char *arguments, input_options *o, const char *allowed)
{
    const char *p = arguments;
    size_t      n = 0;

    *o = (input_options){.wait = -1};

    for(;;)
    {
        while(*p == ' ' || *p == '\t') p++;

        if(*p != '/' || !isalpha((unsigned char)p[1])) break;

        char letter = (char)toupper((unsigned char)p[1]);

        p += 2;

        if(!strchr(allowed, letter) || (letter == 'K' && *p != '"'))
        {
            err_print("Invalid option: /%c\n", p[-1]);
            return false;
        }

        if(letter == 'W')
            o->wait = strtol(p, (char **)&p, 10);
        else if(letter == 'L')
            o->length = strtol(p, (char **)&p, 10);
        else if(letter == 'K' && *p == '"')
        {
            const char *close = strchr(p + 1, '"');

            if(!close) break;

            snprintf(o->keys, sizeof(o->keys), "%.*s", (int)(close - p - 1), p + 1);
            p = close + 1;
        }
        else if(n + 1 < sizeof(o->letters))
        {
            o->letters[n++] = letter;
            o->letters[n]   = '\0';
        }
    }

    // The variable is the last word, after its percent signs.
    const char *end = p + strlen(p);

    while(end > p && (end[-1] == ' ' || end[-1] == '\t')) end--;

    const char *name = end;

    while(name > p && name[-1] != ' ' && name[-1] != '\t') name--;

    if(*name != '%')
    {
        err_print("Syntax error: the variable must come last, as %%%%name\n");
        return false;
    }

    const char *start = name;

    while(*start == '%') start++;

    snprintf(o->variable, sizeof(o->variable), "%.*s", (int)(end - start), start);

    // The prompt is what comes between, as it is written: a blank before the variable is part of it.
    snprintf(o->prompt, sizeof(o->prompt), "%.*s", (int)(name - p), p);

    return o->variable[0] != '\0';
}

/** Waits up to @p seconds for a key; false when none came. */
static bool wait_for_key(long seconds)
{
    if(seconds < 0) return true;

    int64_t until = dos64_ticks() + seconds * 1000;

    for(;;)
    {
        if(dos64_console_status()) return true;

        if(dos64_ticks() >= until || break_check()) return false;

        dos64_sleep(20);
    }
}

/**
 * A key from the keyboard, raw, so that Ctrl-C comes as a key; false after Ctrl-C. @p text gets the character's UTF-8,
 * of which the key's code is the first byte, or is left empty for a key without a character.
 */
static bool read_key(shell_key *key, char text[5])
{
    int64_t old = dos64_console_mode(DOS64_CONSOLE_RAW);
    int     c = (int)(dos64_console_read(0) & 0xFF), scan = 0;

    text[0] = (char)c;
    text[1] = '\0';

    if(!c) scan = (int)(dos64_console_read(0) & 0xFF);

    // A character beyond ASCII comes as its UTF-8: the rest of it follows.
    if(c >= 0xC2 && c <= 0xF4)
    {
        size_t length = c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;

        for(size_t i = 1; i < length; i++) text[i] = (char)(dos64_console_read(0) & 0xFF);

        text[length] = '\0';
    }

    dos64_console_mode(old > 0 ? DOS64_CONSOLE_RAW : 0);

    if(c == 3)
    {
        shell.interrupted = true;
        return false;
    }

    // Enter is the extended key @28, as 4DOS gives it.
    *key = c == '\r' ? (shell_key){SHELL_KEY_EXTENDED + 28, 0x1C0D} : shell_key_typed((unsigned)c, (unsigned)scan);

    return true;
}

/** Whether INKEY /K takes @p key: its characters, without regard to case, and [names]. */
static bool key_allowed(const char *keys, const shell_key *key, const char *text)
{
    // A character beyond ASCII, as it was typed.
    if(key->code >= 0x80 && key->code < 256 && strstr(keys, text)) return true;

    for(const char *p = keys; *p; p++)
    {
        if(*p == '[')
        {
            const char *close = strchr(p, ']');
            shell_key   named;
            size_t      used;
            char        name[64];

            if(!close) return false;

            snprintf(name, sizeof(name), "%.*s", (int)(close - p - 1), p + 1);

            if(shell_key_parse(name, &named, &used) && named.code == key->code) return true;

            p = close;
            continue;
        }

        if(key->code < 0x80 && toupper((unsigned char)*p) == toupper((int)key->code)) return true;
    }

    return false;
}

static int cmd_inkey(const char *arguments)
{
    input_options o;
    char          value[16], text[5] = "";
    shell_key     key = {0};

    if(!read_options(arguments, &o, "CDKPWX")) return 1;

    out_print("%s", o.prompt);

    if(!dos64_is_console(0))
    {
        // A key of standard input.
        char c;

        if(dos64_read(0, &c, 1) != 1) return 1;

        key = shell_key_typed((unsigned char)c, 0);
    }
    else
    {
        if(option(&o, 'C')) dos64_console_flush();

        if(!wait_for_key(o.wait))
        {
            if(!option(&o, 'X')) out_print("\n");

            return 0;
        }

        for(;;)
        {
            if(!read_key(&key, text)) return 1;

            bool digit = key.code < 256 && isdigit((int)key.code);

            if((!o.keys[0] || key_allowed(o.keys, &key, text)) && (!option(&o, 'D') || digit)) break;

            // Not one of the keys asked for: a bell, and another key.
            dos64_console_write("\a", 1);
        }

        if(!option(&o, 'P') && key.code >= 32 && key.code < 256) out_print("%s", text);
    }

    if(key.code >= SHELL_KEY_EXTENDED)
        snprintf(value, sizeof(value), "@%u", key.code - SHELL_KEY_EXTENDED);
    else
        snprintf(value, sizeof(value), "%s", text);

    if(!option(&o, 'X')) out_print("\n");

    env_set(o.variable, strlen(o.variable), value);

    return 0;
}

/**
 * INPUT's own line reading, for /D, /L and /P: printable keys, Backspace, Esc and Enter. It starts with @p initial,
 * /E's value, as far as it fits.
 */
static bool read_restricted(const input_options *o, const char *initial, char *out, size_t size)
{
    size_t n = 0, most = o->length > 0 && (size_t)o->length < size ? (size_t)o->length : size - 1;
    size_t length = initial ? strlen(initial) : 0;

    for(size_t at = 0; at < length;)
    {
        size_t next = shell_text_next(initial, length, at), bytes = next - at;

        if(shell_text_cells(out, n) >= most || n + bytes >= size ||
           (option(o, 'D') && !isdigit((unsigned char)initial[at])))
            break;

        memcpy(out + n, initial + at, bytes);
        n += bytes;

        if(option(o, 'P'))
            out_print("*");
        else
            out_print("%.*s", (int)bytes, initial + at);

        at = next;
    }

    for(;;)
    {
        shell_key key;
        char      text[5];

        if(!read_key(&key, text)) return false;

        size_t bytes = strlen(text);

        if(key.code == SHELL_KEY_EXTENDED + 28) break;

        if(key.code == 8 && n)
        {
            n = shell_text_previous(out, n);
            out_print("\b \b");
        }
        else if(key.code == 27)
        {
            for(; n; n = shell_text_previous(out, n)) out_print("\b \b");
        }
        else if(key.code >= 32 && key.code < 256 && shell_text_cells(out, n) < most && n + bytes < size &&
                (!option(o, 'D') || isdigit((int)key.code)))
        {
            memcpy(out + n, text, bytes);
            n += bytes;
            out_print("%s", option(o, 'P') ? "*" : text);
        }
        else
            dos64_console_write("\a", 1);
    }

    out[n] = '\0';
    return true;
}

static int cmd_input(const char *arguments)
{
    input_options o;
    char          line[LINE_MAX_BYTES];

    if(!read_options(arguments, &o, "CDELPWX")) return 1;

    out_print("%s", o.prompt);

    if(!dos64_is_console(0))
    {
        // The first line of standard input.
        size_t n = 0;
        char   c;

        while(n + 1 < sizeof(line) && dos64_read(0, &c, 1) == 1 && c != '\n')
            if(c != '\r') line[n++] = c;

        line[n] = '\0';
        line_to_utf8(line, sizeof(line));
    }
    else
    {
        if(option(&o, 'C')) dos64_console_flush();

        if(!wait_for_key(o.wait))
        {
            if(!option(&o, 'X')) out_print("\n");

            return 0;
        }

        const char *current = option(&o, 'E') ? env_get(o.variable, strlen(o.variable)) : NULL;

        if(option(&o, 'D') || option(&o, 'L') || option(&o, 'P') || o.length > 0)
        {
            if(!read_restricted(&o, current, line, sizeof(line))) return 1;

            if(!option(&o, 'X')) out_print("\n");
        }
        else if(!read_input_line(current ? current : "", line, sizeof(line)) || shell.interrupted)
            return 1;
    }

    env_set(o.variable, strlen(o.variable), line[0] ? line : NULL);

    return 0;
}

static int cmd_eset(const char *arguments)
{
    char  storage[LINE_MAX_BYTES], line[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    bool  alias = false, function = false;
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true), result = 0;

    for(int i = 0; i < argc; i++)
    {
        if(argv[i][0] == '/')
        {
            alias    = alias || toupper((unsigned char)argv[i][1]) == 'A';
            function = function || toupper((unsigned char)argv[i][1]) == 'F';
            continue;
        }

        const char *name = argv[i];
        const char *value;

        // The variable first, then the alias, unless /A or /F says which.
        if(!alias && !function && (value = env_get(name, strlen(name))))
        {
            out_print("%s=", name);

            if(read_input_line(value, line, sizeof(line)) && !shell.interrupted)
                env_set(name, strlen(name), line[0] ? line : NULL);
        }
        else if(!function && (value = alias_find(name, strlen(name))))
        {
            out_print("%s=", name);

            if(read_input_line(value, line, sizeof(line)) && !shell.interrupted) alias_define(name, line);
        }
        else if(!alias && (value = user_function_find(name, strlen(name))))
        {
            out_print("%s=", name);

            if(read_input_line(value, line, sizeof(line)) && !shell.interrupted) user_function_define(name, line);
        }
        else
        {
            err_print("%s \"%s\"\n", function ? "Not a function" : alias ? "Not an alias" : "Not in environment", name);
            result = 1;
        }
    }

    return result;
}

static int cmd_keybd(const char *arguments)
{
    int64_t state = dos64_keyboard_state(-1);
    int     locks = (int)(state & (DOS64_KEY_CAPS_LOCK | DOS64_KEY_NUM_LOCK | DOS64_KEY_SCROLL_LOCK));
    bool    any   = false;

    for(const char *p = arguments; (p = strchr(p, '/')); p++)
    {
        int bit = 0;

        switch(toupper((unsigned char)p[1]))
        {
            case 'C':
                bit = DOS64_KEY_CAPS_LOCK;
                break;
            case 'N':
                bit = DOS64_KEY_NUM_LOCK;
                break;
            case 'S':
                bit = DOS64_KEY_SCROLL_LOCK;
                break;
            default:
                err_print("Invalid parameter \"%s\"\n", p);
                return 1;
        }

        locks = p[2] == '1' ? locks | bit : locks & ~bit;
        any   = true;
    }

    if(any)
    {
        dos64_keyboard_state(locks);
        return 0;
    }

    out_print("Caps lock: %s  Num lock: %s  Scroll lock: %s\n", locks & DOS64_KEY_CAPS_LOCK ? "on" : "off",
              locks & DOS64_KEY_NUM_LOCK ? "on" : "off", locks & DOS64_KEY_SCROLL_LOCK ? "on" : "off");

    return 0;
}

static bool stuff(unsigned word)
{
    if(dos64_keyboard_stuff(word) >= 0) return true;

    err_print("KEYSTACK buffer full\n");
    return false;
}

static int cmd_keystack(const char *arguments)
{
    for(const char *p = arguments; *p;)
    {
        while(*p == ' ' || *p == '\t') p++;

        if(!*p) break;

        if(*p == '!')
        {
            // ! empties what is waiting.
            dos64_console_flush();
            p++;
        }
        else if(*p == '/' && toupper((unsigned char)p[1]) == 'W')
        {
            // A delay between keys: the type-ahead buffer has no room for one.
            p += 2;
            p += strspn(p, "0123456789");
        }
        else if(*p == '"')
        {
            const char *close = strchr(p + 1, '"');

            if(!close)
            {
                err_print("No closing quote\n");
                return 1;
            }

            for(const char *c = p + 1; c < close; c++)
            {
                shell_key key     = shell_key_typed((unsigned char)*c, 0);
                char      name[2] = {*c, 0};
                size_t    used;

                // Letters and digits get their scan codes too.
                if(isalnum((unsigned char)*c)) shell_key_parse(name, &key, &used);

                if(!stuff(key.word)) return 1;
            }

            p = close + 1;
        }
        else
        {
            shell_key key;
            size_t    used;

            // 0 told KSTACK a program had emptied the buffer: there is nothing to do for it here.
            if(p[0] == '0' && (!p[1] || p[1] == ' ' || p[1] == '\t'))
            {
                p++;
                continue;
            }

            if(!shell_key_parse(p, &key, &used))
            {
                err_print("Invalid key name \"%.*s\"\n", (int)strcspn(p, " \t"), p);
                return 1;
            }

            p += used;

            // name [n]: the key n times.
            long count = 1;

            while(*p == ' ') p++;

            if(*p == '[')
            {
                count = strtol(p + 1, (char **)&p, 10);

                if(*p == ']') p++;
            }

            for(long i = 0; i < count; i++)
                if(!stuff(key.word)) return 1;
        }
    }

    return 0;
}

const builtin input_builtins[] = {
    {    "ESET",     cmd_eset},
    {   "INKEY",    cmd_inkey},
    {   "INPUT",    cmd_input},
    {   "KEYBD",    cmd_keybd},
    {"KEYSTACK", cmd_keystack},
    {      NULL,         NULL},
};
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
 * @file parse.c
 * @brief MODE's command line: what device it names and what it asks of it.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <mode/parse.h>

static bool blank(char c) { return c == ' ' || c == '\t'; }

static char *skip_blanks(char *p)
{
    while(blank(*p)) p++;

    return p;
}

static void upper(char *text)
{
    for(; *text; text++) *text = (char)toupper((unsigned char)*text);
}

static mode_error fail(mode_request *request, mode_error error, const char *bad)
{
    size_t length = strlen(bad);

    if(length >= sizeof(request->bad)) length = sizeof(request->bad) - 1;

    memcpy(request->bad, bad, length);
    request->bad[length] = '\0';

    return error;
}

/** A decimal number from @p low to @p high, the whole of @p text; 0 when it is not one. */
static unsigned long number(const char *text, unsigned long low, unsigned long high)
{
    char         *end;
    unsigned long value;

    if(!isdigit((unsigned char)*text)) return 0;

    value = strtoul(text, &end, 10);

    return *end || value < low || value > high ? 0 : value;
}

/** A baud rate, whole or as its first two digits (three for 115200); 0 when it is not one. */
static unsigned long baud_rate(const char *text)
{
    static const unsigned long rates[]     = {110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200};
    static const char *const short_forms[] = {"11", "15", "30", "60", "12", "24", "48", "96", "19", "38", "57", "115"};

    for(size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
        if(!strcmp(text, short_forms[i]) || number(text, 1, 1000000) == rates[i]) return rates[i];

    return 0;
}

static char parity(const char *text)
{
    static const char *const names[] = {"NONE", "EVEN", "ODD", "MARK", "SPACE"};

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if((!text[1] && text[0] == names[i][0]) || !strcmp(text, names[i])) return names[i][0];

    return '\0';
}

static unsigned stop_bits(const char *text)
{
    if(!strcmp(text, "1")) return 2;

    if(!strcmp(text, "1.5")) return 3;

    if(!strcmp(text, "2")) return 4;

    return 0;
}

static char retry(const char *text)
{
    if(!strcmp(text, "NONE")) return 'N';

    return text[0] && !text[1] && strchr("EBPRN", text[0]) ? text[0] : '\0';
}

/** ON or OFF, as 'Y' or 'N', and HS as 'H' when @p handshake allows it; '\0' when it is none of them. */
static char switch_value(const char *text, bool handshake)
{
    if(!strcmp(text, "ON")) return 'Y';

    if(!strcmp(text, "OFF")) return 'N';

    return handshake && !strcmp(text, "HS") ? 'H' : '\0';
}

/** Windows NT's KEY=value settings of a serial port, and DOS64's BREAK; false when @p key is none of them. */
static bool serial_extra(mode_request *request, const char *key, const char *text, bool *ok)
{
    static const char *const switches[] = {"XON", "OCTS", "ODSR", "IDSR", "DTR", "RTS"};
    char *const              targets[]  = {&request->xon,  &request->octs, &request->odsr,
                                           &request->idsr, &request->dtr,  &request->rts};

    for(size_t i = 0; i < sizeof(switches) / sizeof(switches[0]); i++)
        if(!strcmp(key, switches[i]))
        {
            *ok = (*targets[i] = switch_value(text, i >= 4)) != '\0';
            return true;
        }

    if(!strcmp(key, "TO"))
    {
        request->timeout_given = true;
        request->timeout       = (unsigned)number(text, 1, 3600);
        *ok                    = request->timeout || !strcmp(text, "OFF");
        return true;
    }

    if(!strcmp(key, "BREAK"))
    {
        *ok = (request->break_ms = (unsigned)number(text, 1, 10000)) != 0;
        return true;
    }

    return false;
}

typedef enum
{
    DEVICE_CON,
    DEVICE_DISPLAY,
    DEVICE_SERIAL,
    DEVICE_PARALLEL,
} device_kind;

/** One value, by its position (@p position >= 0) or as KEY=value (@p key). */
static mode_error value(mode_request *request, device_kind kind, int position, const char *key, char *text)
{
    bool ok = false;

    if(kind == DEVICE_DISPLAY && !key)
    {
        if(!strcmp(text, "R") || !strcmp(text, "L"))
            ok = (request->shift = text[0]) != '\0';
        else if(!strcmp(text, "T"))
            ok = request->test = true;
        else
            ok =
                (request->lines = (unsigned)number(text, 25, 50)) == 25 || request->lines == 43 || request->lines == 50;
    }
    else if(kind == DEVICE_CON && key)
    {
        if(!strcmp(key, "COLS"))
            ok = (request->columns = (unsigned)number(text, 40, 80)) == 40 || request->columns == 80;
        else if(!strcmp(key, "LINES"))
            ok =
                (request->lines = (unsigned)number(text, 25, 50)) == 25 || request->lines == 43 || request->lines == 50;
        else if(!strcmp(key, "RATE"))
            ok = (request->rate = (unsigned)number(text, 1, 32)) != 0;
        else if(!strcmp(key, "DELAY"))
            ok = (request->delay = (unsigned)number(text, 1, 4)) != 0;
    }
    else if(kind == DEVICE_SERIAL && !key && !strcmp(text, "BREAK"))
        ok = (request->break_ms = 250) != 0;
    else if(kind == DEVICE_SERIAL && key && serial_extra(request, key, text, &ok)) {}
    else if(kind == DEVICE_SERIAL)
    {
        if(position > 4) return fail(request, MODE_TOO_MANY, text);

        const char *what = key ? key : (const char *[]){"BAUD", "PARITY", "DATA", "STOP", "RETRY"}[position];

        if(!strcmp(what, "BAUD"))
        {
            if(!(request->baud = baud_rate(text))) return fail(request, MODE_INVALID_BAUD, text);

            ok = true;
        }
        else if(!strcmp(what, "PARITY"))
            ok = (request->parity = parity(text)) != '\0';
        else if(!strcmp(what, "DATA"))
            ok = (request->data_bits = (unsigned)number(text, 5, 8)) != 0;
        else if(!strcmp(what, "STOP"))
            ok = (request->stop_halves = stop_bits(text)) != 0;
        else if(!strcmp(what, "RETRY"))
            ok = (request->retry = retry(text)) != '\0';
    }
    else if(kind == DEVICE_PARALLEL)
    {
        if(position > 2) return fail(request, MODE_TOO_MANY, text);

        const char *what = key ? key : (const char *[]){"COLS", "LINES", "RETRY"}[position];

        if(!strcmp(what, "COLS"))
            ok = (request->printer_columns = (unsigned)number(text, 80, 132)) == 80 || request->printer_columns == 132;
        else if(!strcmp(what, "LINES"))
            ok = (request->printer_lines = (unsigned)number(text, 6, 8)) == 6 || request->printer_lines == 8;
        else if(!strcmp(what, "RETRY"))
            ok = (request->retry = retry(text)) != '\0';
    }

    if(ok) return MODE_OK;

    // The whole KEY=value, as the user typed it.
    if(key) text[-1] = '=';

    return fail(request, MODE_INVALID_PARAMETER, key ? key : text);
}

static bool is_status(const char *word) { return !strcmp(word, "/STATUS") || !strcmp(word, "/STA"); }

/** Whether the @p length characters at @p word are @p full or @p brief. */
static bool keyword(const char *word, size_t length, const char *full, const char *brief)
{
    return (length == strlen(full) && !strncmp(word, full, length)) ||
           (length == strlen(brief) && !strncmp(word, brief, length));
}

/** A code page number at @p *p, which moves past its digits; 0 when it is not one. */
static unsigned codepage_number(char **p)
{
    unsigned long value = 0;
    char         *start = *p;

    while(isdigit((unsigned char)**p) && *p - start < 6) value = value * 10 + (unsigned long)(*(*p)++ - '0');

    return *p == start || isdigit((unsigned char)**p) || value < 1 || value > 65535 ? 0 : (unsigned)value;
}

/** What follows PREPARE=: ((cp[,cp...]) file), commas or blanks between the code pages, empty places skipped. */
static mode_error prepare(char *p, mode_request *request)
{
    char *value = p;

    if(*p++ != '(') return fail(request, MODE_INVALID_PARAMETER, value);

    p = skip_blanks(p);

    if(*p++ != '(') return fail(request, MODE_INVALID_PARAMETER, value);

    for(;;)
    {
        p = skip_blanks(p);

        if(*p == ')') break;

        if(*p == ',')
        {
            p++;
            continue;
        }

        char    *start    = p;
        unsigned codepage = codepage_number(&p);

        if(!codepage || (*p && !blank(*p) && *p != ',' && *p != ')'))
        {
            while(*p && !blank(*p) && *p != ',' && *p != ')') p++;

            *p = '\0';
            return fail(request, MODE_INVALID_PARAMETER, start);
        }

        if(request->codepage_count == MODE_CP_MAX)
        {
            *p = '\0';
            return fail(request, MODE_TOO_MANY, start);
        }

        request->codepages[request->codepage_count++] = codepage;
    }

    // The file runs to the closing parenthesis, the last character.
    char *file = skip_blanks(p + 1);
    char *end  = file + strlen(file);

    while(end > file && blank(end[-1])) end--;

    if(end == file || end[-1] != ')' || !request->codepage_count) return fail(request, MODE_INVALID_PARAMETER, value);

    end--;

    while(end > file && blank(end[-1])) end--;

    size_t length = (size_t)(end - file);

    if(!length || length >= sizeof(request->cp_file) || memchr(file, '(', length) || memchr(file, ')', length))
        return fail(request, MODE_INVALID_PARAMETER, value);

    memcpy(request->cp_file, file, length);
    request->cp_file[length] = '\0';

    return MODE_OK;
}

/** What follows CP or CODEPAGE. */
static mode_error codepage_operation(char *p, mode_request *request)
{
    p = skip_blanks(p);

    if(!*p) return MODE_OK;

    char *word = p;

    while(*p && !blank(*p) && *p != '=') p++;

    size_t length = (size_t)(p - word);

    if(*word == '/')
    {
        char *rest = skip_blanks(p);

        *p = '\0';

        if(!is_status(word)) return fail(request, MODE_INVALID_PARAMETER, word);

        request->status = true;

        return *rest ? fail(request, MODE_INVALID_PARAMETER, rest) : MODE_OK;
    }

    if(keyword(word, length, "REFRESH", "REF"))
    {
        request->cp_operation = MODE_CP_REFRESH;
        p                     = skip_blanks(p);

        return *p ? fail(request, MODE_INVALID_PARAMETER, p) : MODE_OK;
    }

    bool is_prepare = keyword(word, length, "PREPARE", "PREP");

    if(!is_prepare && !keyword(word, length, "SELECT", "SEL"))
    {
        *p = '\0';
        return fail(request, MODE_INVALID_PARAMETER, word);
    }

    char *word_end = p;

    p = skip_blanks(p);

    if(*p != '=')
    {
        *word_end = '\0';
        return fail(request, MODE_INVALID_PARAMETER, word);
    }

    p = skip_blanks(p + 1);

    if(is_prepare)
    {
        request->cp_operation = MODE_CP_PREPARE;
        return prepare(p, request);
    }

    char    *value    = p;
    unsigned codepage = codepage_number(&p);
    char    *rest     = skip_blanks(p);

    if(!codepage || (*p && !blank(*p)))
    {
        while(*p && !blank(*p)) p++;

        *p = '\0';
        return fail(request, MODE_INVALID_PARAMETER, value);
    }

    if(*rest) return fail(request, MODE_INVALID_PARAMETER, rest);

    request->cp_operation   = MODE_CP_SELECT;
    request->codepages[0]   = codepage;
    request->codepage_count = 1;

    return MODE_OK;
}

/** Whether anything was asked beyond the status. */
static bool asks(const mode_request *r)
{
    return r->adapter || r->columns || r->lines || r->shift || r->test || r->rate || r->delay || r->baud || r->parity ||
           r->data_bits || r->stop_halves || r->retry || r->printer_columns || r->printer_lines || r->xon || r->octs ||
           r->odsr || r->idsr || r->dtr || r->rts || r->timeout_given || r->break_ms;
}

mode_error mode_parse(char *arguments, mode_request *request)
{
    memset(request, 0, sizeof(*request));
    upper(arguments);

    char *p = skip_blanks(arguments);

    if(!*p) return MODE_OK;

    // The device: a name up to a separator.
    char  *name = p;
    size_t length;

    while(*p && !blank(*p) && !strchr(",:=/", *p)) p++;

    length = (size_t)(p - name);

    char device[16];

    if(length >= sizeof(device)) return fail(request, MODE_INVALID_PARAMETER, name);

    memcpy(device, name, length);
    device[length] = '\0';

    static const struct
    {
        const char  *name;
        mode_adapter adapter;
    } adapters[] = {
        {  "40",   MODE_ADAPTER_40},
        {  "80",   MODE_ADAPTER_80},
        {"BW40", MODE_ADAPTER_BW40},
        {"BW80", MODE_ADAPTER_BW80},
        {"CO40", MODE_ADAPTER_CO40},
        {"CO80", MODE_ADAPTER_CO80},
        {"MONO", MODE_ADAPTER_MONO},
    };

    device_kind kind = DEVICE_DISPLAY;

    if(!length)
    {
        // MODE /STATUS, or MODE ,43 for the adapter as it is.
        if(*p != ',')
        {
            char *word = p;

            while(*p && !blank(*p)) p++;

            if(*p) *p++ = '\0';

            if(!is_status(word)) return fail(request, MODE_INVALID_PARAMETER, word);

            request->status = true;

            if(*skip_blanks(p)) return fail(request, MODE_INVALID_PARAMETER, skip_blanks(p));

            return MODE_OK;
        }
    }
    else if(!strcmp(device, "CON"))
        kind = DEVICE_CON;
    else if((!strncmp(device, "COM", 3) || !strcmp(device, "AUX")) && length <= 4)
    {
        kind          = DEVICE_SERIAL;
        request->port = device[0] == 'A' ? 1 : (unsigned)number(device + 3, 1, 4);
    }
    else if((!strncmp(device, "LPT", 3) || !strcmp(device, "PRN")) && length <= 4)
    {
        kind          = DEVICE_PARALLEL;
        request->port = device[0] == 'P' ? 1 : (unsigned)number(device + 3, 1, 3);
    }
    else
    {
        for(size_t i = 0; i < sizeof(adapters) / sizeof(adapters[0]); i++)
            if(!strcmp(device, adapters[i].name)) request->adapter = adapters[i].adapter;

        if(!request->adapter) return fail(request, MODE_INVALID_PARAMETER, device);
    }

    if((kind == DEVICE_SERIAL || kind == DEVICE_PARALLEL) && !request->port)
        return fail(request, MODE_INVALID_DEVICE, device);

    if(*p == ':' && kind != DEVICE_DISPLAY) p++;

    p = skip_blanks(p);

    // MODE LPTn=COMm.
    if(kind == DEVICE_PARALLEL && *p == '=')
    {
        char *target = skip_blanks(p + 1);

        p = target;

        while(*p && !blank(*p) && *p != ':') p++;

        char saved = *p;

        *p = '\0';

        if(strncmp(target, "COM", 3) || !(request->redirect = (unsigned)number(target + 3, 1, 4)))
            return fail(request, MODE_INVALID_DEVICE, target);

        *p = saved;

        if(*p == ':') p++;

        if(*skip_blanks(p)) return fail(request, MODE_INVALID_PARAMETER, skip_blanks(p));

        request->action = MODE_REDIRECT;
        return MODE_OK;
    }

    // MODE CON CP ... and MODE LPTn CP ...: the rest is the code page's.
    if(kind == DEVICE_CON || kind == DEVICE_PARALLEL)
    {
        char *word = p;

        while(*p && !blank(*p)) p++;

        size_t word_length = (size_t)(p - word);

        if((word_length == 2 && !strncmp(word, "CP", 2)) || (word_length == 8 && !strncmp(word, "CODEPAGE", 8)))
        {
            request->action   = MODE_CODEPAGE;
            request->codepage = skip_blanks(p);
            return codepage_operation(p, request);
        }

        p = word;
    }

    // A comma right after the adapter only separates it from what follows.
    if(kind == DEVICE_DISPLAY && *p == ',') p++;

    // The values: positional ones counted by commas and blanks, and KEY=value ones.
    int position = 0;

    for(;;)
    {
        p = skip_blanks(p);

        if(!*p) break;

        if(*p == ',')
        {
            position++;
            p++;
            continue;
        }

        char *token = p;

        while(*p && !blank(*p) && *p != ',') p++;

        char *after = p;

        p = skip_blanks(p);

        // A comma after a value only ends it.
        if(*p == ',') p++;

        *after = '\0';

        if(is_status(token))
        {
            request->status = true;
            continue;
        }

        if(*token == '/') return fail(request, MODE_INVALID_PARAMETER, token);

        char      *equals = strchr(token, '=');
        mode_error error;

        if(equals)
        {
            *equals = '\0';
            error   = value(request, kind, -1, token, equals + 1);
        }
        else
            error = kind == DEVICE_CON ? fail(request, MODE_INVALID_PARAMETER, token)
                                       : value(request, kind, position++, NULL, token);

        if(error) return error;
    }

    switch(kind)
    {
        case DEVICE_CON:
            request->action = asks(request) ? MODE_DISPLAY : MODE_CON_STATUS;
            break;
        case DEVICE_DISPLAY:
            request->action = MODE_DISPLAY;
            break;
        case DEVICE_SERIAL:
            request->action = MODE_SERIAL;
            break;
        case DEVICE_PARALLEL:
            request->action = MODE_PARALLEL;
            break;
    }

    return MODE_OK;
}
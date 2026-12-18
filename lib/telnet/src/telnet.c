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
 * @brief The TELNET protocol's client side.
 */

#include <string.h>
#include <telnet/telnet.h>

enum
{
    DATA,
    IAC,
    OPTION,  ///< After WILL, WONT, DO or DONT: the option.
    SB,
    SB_IAC,
};

enum
{
    NO,
    YES,
    WANTNO,
    WANTYES,
};

#define TTYPE_IS   0
#define TTYPE_SEND 1

static bool queue(telnet *t, const uint8_t *bytes, size_t length)
{
    if(t->out_length + length > sizeof(t->out)) return false;

    memcpy(t->out + t->out_length, bytes, length);
    t->out_length += length;
    return true;
}

static void command(telnet *t, uint8_t verb, uint8_t option)
{
    uint8_t bytes[3] = {TELNET_IAC, verb, option};

    queue(t, bytes, sizeof(bytes));
}

/** Queues @p byte of a subnegotiation, doubled when it is IAC. */
static void sb_byte(telnet *t, uint8_t **at, uint8_t byte)
{
    *(*at)++ = byte;

    if(byte == TELNET_IAC) *(*at)++ = TELNET_IAC;
}

static void send_size(telnet *t)
{
    uint8_t bytes[16], *at = bytes;

    *at++ = TELNET_IAC;
    *at++ = TELNET_SB;
    *at++ = TELNET_NAWS;
    sb_byte(t, &at, (uint8_t)(t->columns >> 8));
    sb_byte(t, &at, (uint8_t)t->columns);
    sb_byte(t, &at, (uint8_t)(t->rows >> 8));
    sb_byte(t, &at, (uint8_t)t->rows);
    *at++ = TELNET_IAC;
    *at++ = TELNET_SE;
    queue(t, bytes, (size_t)(at - bytes));
}

static void send_type(telnet *t)
{
    // RFC 1091: each request gives the next type, and the last one again once they are all given.
    const char *type = t->type_count ? t->types[t->type_next] : "UNKNOWN";
    uint8_t     bytes[80];
    size_t      length = strlen(type);

    if(length > sizeof(bytes) - 6) length = sizeof(bytes) - 6;

    if(t->type_next + 1 < t->type_count) t->type_next++;

    bytes[0] = TELNET_IAC;
    bytes[1] = TELNET_SB;
    bytes[2] = TELNET_TTYPE;
    bytes[3] = TTYPE_IS;
    memcpy(bytes + 4, type, length);
    bytes[4 + length] = TELNET_IAC;
    bytes[5 + length] = TELNET_SE;
    queue(t, bytes, length + 6);
}

/** Whether the client agrees to option @p option at its side, or at the server's. */
static bool we_do(uint8_t option)
{ return option == TELNET_TTYPE || option == TELNET_NAWS || option == TELNET_SGA || option == TELNET_BINARY; }

static bool he_may(uint8_t option) { return option == TELNET_ECHO || option == TELNET_SGA || option == TELNET_BINARY; }

/** Option @p option came on at the client's side. */
static void ours_on(telnet *t, uint8_t option)
{
    if(option == TELNET_NAWS) send_size(t);
}

void telnet_init(telnet *t, const char *const *types, unsigned count, uint16_t columns, uint16_t rows)
{
    memset(t, 0, sizeof(*t));

    if(count > TELNET_TYPES_MAX) count = TELNET_TYPES_MAX;

    for(unsigned i = 0; i < count; i++) t->types[i] = types[i];

    t->type_count = count;
    t->columns    = columns;
    t->rows       = rows;
}

/** Asks the server to turn option @p option on at its side (DO). */
static void ask_his(telnet *t, uint8_t option)
{
    if(t->him[option] != NO) return;

    t->him[option] = WANTYES;
    command(t, TELNET_DO, option);
}

/** Offers option @p option at the client's side (WILL). */
static void offer_ours(telnet *t, uint8_t option)
{
    if(t->us[option] != NO) return;

    t->us[option] = WANTYES;
    command(t, TELNET_WILL, option);
}

void telnet_negotiate(telnet *t)
{
    ask_his(t, TELNET_SGA);
    ask_his(t, TELNET_ECHO);
    offer_ours(t, TELNET_TTYPE);
    offer_ours(t, TELNET_NAWS);
}

/** RFC 1143 for a WILL or WONT from the server. */
static void his_answer(telnet *t, uint8_t verb, uint8_t option)
{
    uint8_t *state = &t->him[option];

    if(verb == TELNET_WILL)
    {
        if(*state == NO)
        {
            bool agree = he_may(option);

            *state = agree ? YES : NO;
            command(t, agree ? TELNET_DO : TELNET_DONT, option);
        }
        else if(*state == WANTYES)
            *state = YES;
        else if(*state == WANTNO)
            *state = NO;

        return;
    }

    if(*state == YES)
    {
        *state = NO;
        command(t, TELNET_DONT, option);
    }
    else
        *state = NO;
}

/** RFC 1143 for a DO or DONT from the server. */
static void our_answer(telnet *t, uint8_t verb, uint8_t option)
{
    uint8_t *state = &t->us[option];

    if(verb == TELNET_DO)
    {
        if(*state == NO)
        {
            bool agree = we_do(option);

            *state = agree ? YES : NO;
            command(t, agree ? TELNET_WILL : TELNET_WONT, option);

            if(agree) ours_on(t, option);
        }
        else if(*state == WANTYES)
        {
            *state = YES;
            ours_on(t, option);
        }
        else if(*state == WANTNO)
            *state = NO;

        return;
    }

    if(*state == YES)
    {
        *state = NO;
        command(t, TELNET_WONT, option);
    }
    else
        *state = NO;
}

static void subnegotiation(telnet *t)
{
    if(t->sb_length >= 2 && t->sb[0] == TELNET_TTYPE && t->sb[1] == TTYPE_SEND && t->us[TELNET_TTYPE] == YES)
        send_type(t);
}

size_t telnet_receive(telnet *t, const uint8_t *in, size_t length, uint8_t *data)
{
    size_t out = 0;

    for(size_t i = 0; i < length; i++)
    {
        uint8_t c = in[i];

        switch(t->state)
        {
            case DATA:
                if(c == TELNET_IAC)
                {
                    t->state = IAC;
                    break;
                }

                // Outside binary mode, CR NUL is a CR alone.
                if(c == 0 && t->after_cr && t->him[TELNET_BINARY] != YES)
                {
                    t->after_cr = false;
                    break;
                }

                t->after_cr = c == '\r';
                data[out++] = c;
                break;
            case IAC:
                t->state = DATA;

                if(c == TELNET_IAC)
                {
                    data[out++] = c;
                    t->after_cr = false;
                }
                else if(c >= TELNET_WILL && c <= TELNET_DONT)
                {
                    t->option = c;
                    t->state  = OPTION;
                }
                else if(c == TELNET_SB)
                {
                    t->sb_length = 0;
                    t->state     = SB;
                }
                break;
            case OPTION:
                if(t->option == TELNET_WILL || t->option == TELNET_WONT)
                    his_answer(t, t->option, c);
                else
                    our_answer(t, t->option, c);

                t->state = DATA;
                break;
            case SB:
                if(c == TELNET_IAC)
                    t->state = SB_IAC;
                else if(t->sb_length < sizeof(t->sb))
                    t->sb[t->sb_length++] = c;
                break;
            case SB_IAC:
                if(c == TELNET_SE)
                {
                    subnegotiation(t);
                    t->state = DATA;
                }
                else
                {
                    if(c == TELNET_IAC && t->sb_length < sizeof(t->sb)) t->sb[t->sb_length++] = c;

                    t->state = SB;
                }
                break;
        }
    }

    return out;
}

bool telnet_send(telnet *t, const void *data, size_t length)
{
    const uint8_t *bytes = data;

    for(size_t i = 0; i < length; i++)
    {
        uint8_t pair[2] = {bytes[i], TELNET_IAC};

        if(!queue(t, pair, bytes[i] == TELNET_IAC ? 2 : 1)) return false;
    }

    return true;
}

bool telnet_send_enter(telnet *t) { return queue(t, (const uint8_t *)"\r\n", t->us[TELNET_BINARY] == YES ? 1 : 2); }

bool telnet_send_command(telnet *t, uint8_t verb)
{
    uint8_t bytes[2] = {TELNET_IAC, verb};

    return queue(t, bytes, sizeof(bytes));
}

void telnet_resize(telnet *t, uint16_t columns, uint16_t rows)
{
    t->columns = columns;
    t->rows    = rows;

    if(t->us[TELNET_NAWS] == YES) send_size(t);
}

size_t telnet_take_output(telnet *t, uint8_t *out, size_t size)
{
    size_t n = t->out_length < size ? t->out_length : size;

    memcpy(out, t->out, n);
    memmove(t->out, t->out + n, t->out_length - n);
    t->out_length -= n;
    return n;
}

bool telnet_remote_echo(const telnet *t) { return t->him[TELNET_ECHO] == YES; }

bool telnet_his(const telnet *t, uint8_t option) { return t->him[option] == YES; }

bool telnet_ours(const telnet *t, uint8_t option) { return t->us[option] == YES; }
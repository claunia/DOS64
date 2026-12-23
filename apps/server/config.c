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
 * @file config.c
 * @brief SERVER.INI: the server's name, its shares and its accounts.
 *
 *     [server]
 *     name=DOS64                  NetBIOS name, the computer's (HOSTNAME's) unless given
 *     workgroup=WORKGROUP
 *     port=445
 *     encrypt=yes                 every session encrypted, and clients that cannot refused; no unless given
 *     [shares]
 *     DOCS=C:\DOCS                a share and its directory
 *     [remarks]
 *     DOCS=My documents           what NET VIEW shows beside it
 *     [encrypt]
 *     DOCS=yes                    this share's traffic encrypted, and clients that cannot refused
 *     [users]
 *     alice=A4F49C406510BDCAB6824EE7C30FD852    an account and its password's NT hash, never the password
 *
 * Names compare without case. Lines starting with ';' or '#' are comments. IPC$ is always shared.
 */

#include <stdio.h>
#include <string.h>

#include "server.h"

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

static bool same(const char *a, const char *b)
{
    for(; *a && lower((unsigned char)*a) == lower((unsigned char)*b); a++, b++);

    return lower((unsigned char)*a) == lower((unsigned char)*b);
}

/** Copies @p length bytes at @p text into @p out, its spaces at both ends left out. */
static void trimmed(const char *text, size_t length, char *out, size_t size)
{
    while(length && (*text == ' ' || *text == '\t')) text++, length--;

    while(length && (text[length - 1] == ' ' || text[length - 1] == '\t')) length--;

    if(length >= size) length = size - 1;

    memcpy(out, text, length);
    out[length] = '\0';
}

/** Reads yes or no, as on, off, true, false, 1 or 0 too. */
static bool yes_no(const char *text, bool *value)
{
    static const char *const yes[] = {"yes", "on", "true", "1"}, *const no[] = {"no", "off", "false", "0"};

    for(int i = 0; i < 4; i++)
    {
        if(same(text, yes[i])) return (*value = true);

        if(same(text, no[i])) return !(*value = false);
    }

    return false;
}

static bool hex_hash(const char *text, uint8_t hash[16])
{
    if(strlen(text) != 32) return false;

    for(int i = 0; i < 32; i++)
    {
        int c = lower((unsigned char)text[i]), digit = c >= '0' && c <= '9'   ? c - '0'
                                                       : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                                              : -1;

        if(digit < 0) return false;

        hash[i / 2] = (uint8_t)(i % 2 ? hash[i / 2] | digit : digit << 4);
    }

    return true;
}

bool server_config_parse(const char *text, size_t length, const char *computer, server_config *config,
                         unsigned *bad_line)
{
    char section[32] = "";

    memset(config, 0, sizeof(*config));
    snprintf(config->name, sizeof(config->name), "%s", computer);  // A NetBIOS name: its first 15 characters.
    snprintf(config->workgroup, sizeof(config->workgroup), "WORKGROUP");
    config->port = 445;

    unsigned number = 0;

    for(size_t at = 0; at < length; number++)
    {
        size_t end = at;

        while(end < length && text[end] != '\n' && text[end] != '\r') end++;

        char line[SERVER_PATH_MAX + 64];

        trimmed(text + at, end - at, line, sizeof(line));
        at = end;

        if(at < length && text[at] == '\r') at++;

        if(at < length && text[at] == '\n') at++;

        if(!line[0] || line[0] == ';' || line[0] == '#') continue;

        *bad_line = number + 1;

        if(line[0] == '[')
        {
            char *close = strchr(line, ']');

            if(!close) return false;

            trimmed(line + 1, (size_t)(close - line - 1), section, sizeof(section));
            continue;
        }

        char *equals = strchr(line, '=');

        if(!equals) return false;

        char key[SERVER_NAME_MAX], value[SERVER_PATH_MAX];

        trimmed(line, (size_t)(equals - line), key, sizeof(key));
        trimmed(equals + 1, strlen(equals + 1), value, sizeof(value));

        if(!key[0]) return false;

        if(same(section, "server"))
        {
            if(same(key, "name"))
                snprintf(config->name, sizeof(config->name), "%s", value);
            else if(same(key, "workgroup"))
                snprintf(config->workgroup, sizeof(config->workgroup), "%s", value);
            else if(same(key, "encrypt"))
            {
                if(!yes_no(value, &config->encrypt)) return false;
            }
            else if(same(key, "port"))
            {
                unsigned port = 0;

                if(sscanf(value, "%u", &port) != 1 || !port || port > 65535) return false;

                config->port = (uint16_t)port;
            }
            else
                return false;
        }
        else if(same(section, "shares"))
        {
            if(config->share_count == SERVER_SHARES || same(key, "IPC$") || server_config_share(config, key))
                return false;

            server_share *s = &config->shares[config->share_count++];
            size_t        n = strlen(value);

            // The directory keeps no final separator, but a drive's root keeps its own: "C:\".
            while(n > 3 && (value[n - 1] == '\\' || value[n - 1] == '/')) value[--n] = '\0';

            snprintf(s->name, sizeof(s->name), "%s", key);
            snprintf(s->path, sizeof(s->path), "%s", value);
        }
        else if(same(section, "remarks"))
        {
            server_share *s = (server_share *)server_config_share(config, key);

            if(!s) return false;

            snprintf(s->remark, sizeof(s->remark), "%s", value);
        }
        else if(same(section, "encrypt"))
        {
            server_share *s = (server_share *)server_config_share(config, key);

            if(!s || !yes_no(value, &s->encrypt)) return false;
        }
        else if(same(section, "users"))
        {
            if(config->account_count == SERVER_ACCOUNTS || server_config_account(config, key)) return false;

            server_account *a = &config->accounts[config->account_count];

            if(!hex_hash(value, a->hash)) return false;

            snprintf(a->name, sizeof(a->name), "%s", key);
            config->account_count++;
        }
        else
            return false;
    }

    *bad_line = 0;
    return true;
}

/** Appends @p length bytes at @p text to @p out, which has @p size bytes and *@p used of them used. */
const server_share *server_config_share(const server_config *config, const char *name)
{
    for(unsigned i = 0; i < config->share_count; i++)
        if(same(config->shares[i].name, name)) return &config->shares[i];

    return NULL;
}

const server_account *server_config_account(const server_config *config, const char *name)
{
    for(unsigned i = 0; i < config->account_count; i++)
        if(same(config->accounts[i].name, name)) return &config->accounts[i];

    return NULL;
}
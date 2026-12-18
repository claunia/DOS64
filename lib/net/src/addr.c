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
 * @file addr.c
 * @brief IPv4 and MAC addresses as text.
 */

#include <net/addr.h>

bool net_parse_ipv4(const char *text, size_t length, uint32_t *address)
{
    uint32_t result = 0;
    size_t   i      = 0;

    for(int part = 0; part < 4; part++)
    {
        uint32_t value  = 0;
        size_t   digits = 0;

        if(part > 0)
        {
            if(i >= length || text[i] != '.') return false;

            i++;
        }

        while(i < length && text[i] >= '0' && text[i] <= '9' && digits < 3)
        {
            value = value * 10 + (uint32_t)(text[i] - '0');
            i++;
            digits++;
        }

        if(digits == 0 || value > 255) return false;

        result = result << 8 | value;
    }

    if(i != length) return false;

    *address = result;
    return true;
}

/** Appends @p value in decimal at @p out; returns the end. */
static char *put_decimal(char *out, uint32_t value)
{
    if(value >= 100) *out++ = (char)('0' + value / 100);
    if(value >= 10) *out++ = (char)('0' + value / 10 % 10);

    *out++ = (char)('0' + value % 10);
    return out;
}

char *net_format_ipv4(uint32_t address, char *buffer)
{
    char *out = buffer;

    for(int part = 3; part >= 0; part--)
    {
        out = put_decimal(out, address >> (part * 8) & 0xFF);

        if(part) *out++ = '.';
    }

    *out = '\0';
    return buffer;
}

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

bool net_parse_mac(const char *text, size_t length, uint8_t mac[6])
{
    uint8_t result[6];
    size_t  i         = 0;
    char    separator = 0;

    for(int byte = 0; byte < 6; byte++)
    {
        if(byte > 0 && i < length && (text[i] == ':' || text[i] == '-'))
        {
            // One separator throughout, or none.
            if(byte > 1 && separator != text[i]) return false;

            separator = text[i++];
        }
        else if(byte > 1 && separator)
            return false;

        if(i + 2 > length) return false;

        int high = hex_digit(text[i]), low = hex_digit(text[i + 1]);

        if(high < 0 || low < 0) return false;

        result[byte] = (uint8_t)(high << 4 | low);
        i += 2;
    }

    if(i != length) return false;

    for(int byte = 0; byte < 6; byte++) mac[byte] = result[byte];

    return true;
}

char *net_format_mac(const uint8_t mac[6], char *buffer)
{
    static const char digits[] = "0123456789ABCDEF";

    for(int byte = 0; byte < 6; byte++)
    {
        buffer[byte * 3]     = digits[mac[byte] >> 4];
        buffer[byte * 3 + 1] = digits[mac[byte] & 15];
        buffer[byte * 3 + 2] = byte < 5 ? ':' : '\0';
    }

    return buffer;
}

bool net_netmask_valid(uint32_t netmask)
{
    uint32_t inverted = ~netmask;

    // The zeros are a run at the end: one more than them is a power of two.
    return (inverted & (inverted + 1)) == 0;
}

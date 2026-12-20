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
 * @file security.c
 * @brief DR-DOS 6's system security on disk: secured partitions, the keys' hash, the MBR's Master Key and USER.SYS.
 *
 * The hash was learned from DR DOS 6's LOGIN.EXE and checked against the keys its SETUP set (D241); this code is
 * DOS64's own.
 */

#include <base/string.h>
#include <part/security.h>

static const uint8_t users_magic[5] = {'U', 'S', '0', '\r', '\n'};

// Its first three fields little endian, as GPT stores GUIDs.
const uint8_t part_guid_secured_data[16] = {0xE6, 0x9B, 0x5E, 0x61, 0x9E, 0xE3, 0x49, 0x43,
                                            0xB3, 0x93, 0x35, 0x79, 0x39, 0xF8, 0xAB, 0x2A};

static uint8_t upper(uint8_t c) { return c >= 'a' && c <= 'z' ? (uint8_t)(c - 'a' + 'A') : c; }

bool part_security_valid_key(const char *key)
{
    size_t length = 0;

    for(const char *p = key; *p; p++, length++)
    {
        char c = *p;

        if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '\'' || c == '_' ||
             c == '-'))
            return false;
    }

    return length >= 1 && length <= PART_SECURITY_KEY_CHARS;
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void put32(uint8_t *p, uint32_t value)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(value >> (8 * i));
}

uint32_t part_security_hash(const char *key, uint16_t user)
{
    const uint8_t *p = (const uint8_t *)key;

    if(!*p) return 0;

    // Four bytes, which the key's characters fill four at a time, start as the seed twice: the user's number, or
    // the key's first character.
    uint16_t seed = user ? user : upper(*p);
    uint8_t  x[4] = {(uint8_t)seed, (uint8_t)(seed >> 8), (uint8_t)seed, (uint8_t)(seed >> 8)};
    uint32_t hash = 0;

    for(;;)
    {
        uint32_t t = (get32(x) * 0x7Du) % 0x2AAAABu;

        hash += t;
        t <<= 9;
        hash ^= t;
        t <<= 9;
        hash += t;

        if(!*p) return hash;

        // The last group, when the key ends in it, is filled from its own bytes.
        for(int i = 0; i < 4; i++) x[i] = *p ? upper(*p++) : (uint8_t)(x[i - 1] ^ (uint8_t)(0x5A << (i - 1)));
    }
}

/** The types DR-DOS secures: FAT12, FAT16 and extended, and since DR-DOS 7 FAT32 and the LBA ones. */
static bool securable(uint8_t type)
{
    return type == 0x01 || type == 0x04 || type == 0x05 || type == 0x06 || type == 0x0B || type == 0x0C ||
           type == 0x0E || type == 0x0F;
}

bool part_type_secured(uint8_t type)
{
    uint8_t base = type & 0x0F;

    // Multiuser DOS's are the first four only.
    return ((type & 0xF0) == 0xC0 && securable(base)) ||
           ((type & 0xF0) == 0xD0 && (base == 1 || base == 4 || base == 5 || base == 6));
}

uint8_t part_type_unsecured(uint8_t type) { return part_type_secured(type) ? (uint8_t)(type & 0x0F) : type; }

uint8_t part_type_secure(uint8_t type) { return securable(type) ? (uint8_t)(type | 0xC0) : 0; }

bool part_security_master(const uint8_t mbr[512], uint32_t *hash)
{
    uint32_t low = get32(mbr + PART_SECURITY_MBR), high = get32(mbr + PART_SECURITY_MBR + 4);

    if(!high || low + PART_SECURITY_CHECK != high) return false;

    *hash = high;
    return true;
}

void part_security_set_master(uint8_t mbr[512], uint32_t hash)
{
    put32(mbr + PART_SECURITY_MBR, hash ? hash - PART_SECURITY_CHECK : 0);
    put32(mbr + PART_SECURITY_MBR + 4, hash);
}

size_t part_security_read_users(const uint8_t *data, size_t length, part_security_user *out, size_t max)
{
    if(length < sizeof(users_magic) || base_memcmp(data, users_magic, sizeof(users_magic))) return 0;

    size_t count = 0;

    for(size_t at = sizeof(users_magic); at + 6 <= length; at += 6, count++)
        if(count < max)
            out[count] = (part_security_user){(uint16_t)(data[at] | data[at + 1] << 8), get32(data + at + 2)};

    return count;
}

size_t part_security_write_users(const part_security_user *users, size_t count, uint8_t *out, size_t size)
{
    size_t length = sizeof(users_magic) + 6 * count;

    if(length > size) return 0;

    base_memcpy(out, users_magic, sizeof(users_magic));

    for(size_t i = 0; i < count; i++)
    {
        out[sizeof(users_magic) + 6 * i]     = (uint8_t)users[i].user;
        out[sizeof(users_magic) + 6 * i + 1] = (uint8_t)(users[i].user >> 8);
        put32(out + sizeof(users_magic) + 6 * i + 2, users[i].hash);
    }

    return length;
}
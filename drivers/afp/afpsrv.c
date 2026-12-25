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
 * @file afpsrv.c
 * @brief FPGetSrvrInfo's reply read, and the versions and UAMs chosen (D398).
 */

#include "afpsrv.h"

#include <base/string.h>
#include "afpproto.h"

static const char *const versions[AFP_VERSION_COUNT] = {
    [AFP_VERSION_2_1] = "AFPVersion 2.1", [AFP_VERSION_2_2] = "AFP2.2", [AFP_VERSION_2_3] = "AFP2.3",
    [AFP_VERSION_3_0] = "AFPX03",         [AFP_VERSION_3_1] = "AFP3.1", [AFP_VERSION_3_2] = "AFP3.2",
    [AFP_VERSION_3_3] = "AFP3.3",
};

static const char *const uams[AFP_UAM_COUNT] = {
    [AFP_UAM_GUEST]     = "No User Authent",
    [AFP_UAM_CLEARTEXT] = "Cleartxt Passwrd",
    [AFP_UAM_RANDNUM]   = "Randnum Exchange",
    [AFP_UAM_TWO_WAY]   = "2-Way Randnum",
    [AFP_UAM_MS1]       = "Microsoft V1.0",
    [AFP_UAM_MS2]       = "MS2.0",
    [AFP_UAM_MS3]       = "MS3.0",
    [AFP_UAM_DHCAST128] = "DHCAST128",
    [AFP_UAM_DHX2]      = "DHX2",
};

/// Other spellings servers give: AppleShare's and Netatalk's "2-Way Randnum exchange".
static const struct
{
    afp_uam     uam;
    const char *name;
} aliases[] = {
    {AFP_UAM_TWO_WAY, "2-Way Randnum exchange"}
};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

/** Whether @p a, of @p length bytes, is @p b, without regard to ASCII's case. */
static bool same_name(const char *a, size_t length, const char *b)
{
    size_t i = 0;

    for(; i < length && b[i]; i++)
        if(lower(a[i]) != lower(b[i])) return false;

    return i == length && !b[i];
}

/** Copies the Pascal string at @p at into @p out, cut to @p size - 1 bytes: false when it runs past the reply. */
static bool pascal(const uint8_t *reply, size_t length, size_t at, char *out, size_t size)
{
    if(at >= length || at + 1 + reply[at] > length) return false;

    size_t n = reply[at] < size - 1 ? reply[at] : size - 1;

    base_memcpy(out, reply + at + 1, n);
    out[n] = 0;
    return true;
}

/**
 * Walks a count and packed Pascal strings at @p at: for each version, or each UAM where @p uams, that AFP.IFS knows, a
 * bit is set in @p mask, and a UAM's spelling kept in @p info; @p offered gets the count.
 */
static bool packed(const uint8_t *reply, size_t length, size_t at, bool uam_list, uint32_t *mask, uint8_t *offered,
                   afp_server_info *info)
{
    if(at >= length) return false;

    *offered = reply[at++];

    for(unsigned i = 0; i < *offered; i++)
    {
        if(at >= length || at + 1 + reply[at] > length) return false;

        const char *name = (const char *)reply + at + 1;
        uint8_t     size = reply[at];

        if(uam_list)
        {
            afp_uam uam = afp_uam_from_name(name, size);

            if(uam != AFP_UAM_NONE && size < sizeof(info->uam_names[0]))
            {
                *mask |= 1u << uam;
                base_memcpy(info->uam_names[uam], name, size);
                info->uam_names[uam][size] = 0;
            }
        }
        else
            for(int v = 1; v < AFP_VERSION_COUNT; v++)
                if(same_name(name, size, versions[v])) *mask |= 1u << v;

        at += 1 + (size_t)size;
    }

    return true;
}

bool afp_parse_server_info(const uint8_t *reply, size_t length, afp_server_info *info)
{
    base_memset(info, 0, sizeof(*info));

    if(length < 11) return false;

    uint16_t machine = get16(reply), version_list = get16(reply + 2), uam_list = get16(reply + 4);

    info->flags = get16(reply + 8);

    if(!pascal(reply, length, 10, info->name, sizeof(info->name)) ||
       !pascal(reply, length, machine, info->machine, sizeof(info->machine)) ||
       !packed(reply, length, version_list, false, &info->versions, &info->version_count, info) ||
       !packed(reply, length, uam_list, true, &info->uams, &info->uam_count, info))
        return false;

    // After the name, at an even offset: the signature's offset, the network addresses', then the directory names'
    // and the UTF-8 name's where the flags say they are there.
    size_t at = 11 + (size_t)reply[10];

    at += at & 1;

    if(at + 2 <= length)
    {
        uint16_t signature = get16(reply + at);

        if(signature && signature + 16u <= length && (info->flags & AFP_SRVR_SIGNATURE))
            base_memcpy(info->signature, reply + signature, 16);
    }

    at += 4;  // The signature's and the network addresses' offsets.

    if(info->flags & AFP_SRVR_DIRECTORY) at += 2;

    if((info->flags & AFP_SRVR_UTF8_NAME) && at + 2 <= length)
    {
        // A 16-bit length and UTF-8, as Netatalk sends it; or an AFPName, a text encoding hint before them, as the
        // reference has it, where the first reading runs past the reply.
        size_t name = get16(reply + at), n = 0;

        if(name && name + 2 <= length && name + 2 + (n = get16(reply + name)) <= length)
            name += 2;
        else if(name && name + 6 <= length && name + 6 + (n = get16(reply + name + 4)) <= length)
            name += 6;
        else if(name)
            return false;

        if(n > sizeof(info->utf8_name) - 1) n = sizeof(info->utf8_name) - 1;

        if(name) base_memcpy(info->utf8_name, reply + name, n);

        info->utf8_name[n] = 0;
    }

    return true;
}

afp_version afp_choose_version(uint32_t mask)
{
    for(int v = AFP_VERSION_COUNT - 1; v > AFP_VERSION_NONE; v--)
        if(mask & (1u << v)) return (afp_version)v;

    return AFP_VERSION_NONE;
}

const char *afp_version_string(afp_version version)
{ return version > AFP_VERSION_NONE && version < AFP_VERSION_COUNT ? versions[version] : ""; }

afp_uam afp_uam_from_name(const char *name, size_t length)
{
    for(int u = 1; u < AFP_UAM_COUNT; u++)
        if(same_name(name, length, uams[u])) return (afp_uam)u;

    for(size_t i = 0; i < sizeof(aliases) / sizeof(aliases[0]); i++)
        if(same_name(name, length, aliases[i].name)) return aliases[i].uam;

    return AFP_UAM_NONE;
}

const char *afp_uam_string(afp_uam uam) { return uam > AFP_UAM_NONE && uam < AFP_UAM_COUNT ? uams[uam] : ""; }

size_t afp_uam_password_max(afp_uam uam)
{
    switch(uam)
    {
        case AFP_UAM_CLEARTEXT:
        case AFP_UAM_RANDNUM:
        case AFP_UAM_TWO_WAY:
            return 8;
        case AFP_UAM_MS1:
            return 14;
        case AFP_UAM_MS2:
        case AFP_UAM_MS3:
        case AFP_UAM_DHCAST128:
            return 64;
        case AFP_UAM_DHX2:
            return 256;
        default:
            return 0;
    }
}

afp_uam afp_choose_uam(uint32_t offered, uint32_t tried, bool user, size_t password_length)
{
    static const afp_uam order[] = {AFP_UAM_DHX2, AFP_UAM_DHCAST128, AFP_UAM_MS3,     AFP_UAM_MS2,
                                    AFP_UAM_MS1,  AFP_UAM_TWO_WAY,   AFP_UAM_RANDNUM, AFP_UAM_CLEARTEXT};

    uint32_t left = offered & ~tried;

    if(!user) return left & (1u << AFP_UAM_GUEST) ? AFP_UAM_GUEST : AFP_UAM_NONE;

    for(size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++)
        if((left & (1u << order[i])) && password_length <= afp_uam_password_max(order[i])) return order[i];

    return AFP_UAM_NONE;
}
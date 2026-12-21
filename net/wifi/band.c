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
 * @file band.c
 * @brief The 802.11 layer's bands and regulatory country (D305): channels told apart by their frequency, 6 GHz's
 * preferred scanning channels, the operating classes, and the channels a country's rules allow.
 *
 * Channel numbers repeat from band to band, so the layer keys a channel by its frequency, and a number read from a
 * frame, as the DS Parameter Set's, is taken in the band the frame was heard in (IEEE 802.11-2020 Annex E; IEEE
 * 802.11ax-2021 27.3.23.2 for 6 GHz, whose channel n is at 5950 + 5n MHz and channel 2 at 5935 MHz, and 26.17.2.3.3
 * for its preferred scanning channels).
 *
 * The country is CONFIG.SYS's COUNTRY, a DOS country code, mostly the telephone's, turned into ISO 3166's two letters.
 * A device that does not keep the rules itself has its channels cut to those of its country's rules: Europe's, of
 * ETSI EN 300 328, EN 301 893 and the 6 GHz decision 2021/1067 (5945 to 6425 MHz), for the countries of the European
 * Economic Area, Switzerland and the United Kingdom; the FCC's, of 47 CFR 15.247 and 15.407, for the United States;
 * and elsewhere the world's, which only listen until a network is heard, but on 2.4 GHz's channels 1 to 11.
 */

#include <base/string.h>
#include <net/wifi.h>

#define MHZ_5GHZ 4900  ///< driver.h's DOS64_WIFI_MHZ_5GHZ: 5 GHz's lowest frequency,
#define MHZ_6GHZ 5925  ///< and DOS64_WIFI_MHZ_6GHZ, 6 GHz's.

unsigned wifi_band(unsigned mhz)
{
    if(mhz >= 2400 && mhz < 2500) return WIFI_BAND_2GHZ;
    if(mhz >= MHZ_6GHZ && mhz <= 7125) return WIFI_BAND_6GHZ;
    if(mhz >= MHZ_5GHZ && mhz < MHZ_6GHZ) return WIFI_BAND_5GHZ;

    return WIFI_BAND_NONE;
}

const char *wifi_band_name(unsigned mhz)
{
    switch(wifi_band(mhz))
    {
        case WIFI_BAND_2GHZ:
            return "2.4 GHz";
        case WIFI_BAND_5GHZ:
            return "5 GHz";
        case WIFI_BAND_6GHZ:
            return "6 GHz";
        default:
            return "?";
    }
}

unsigned wifi_mhz(unsigned band, unsigned number)
{
    switch(band)
    {
        case WIFI_BAND_2GHZ:
            if(number == 14) return 2484;
            return number >= 1 && number <= 13 ? 2407 + 5 * number : 0;
        case WIFI_BAND_5GHZ:
            // 32 to 177; 4.9 GHz's channels of Japan, 183 to 196, are 4000 + 5n.
            if(number >= 183 && number <= 196) return 4000 + 5 * number;
            return number >= 1 && number <= 181 ? 5000 + 5 * number : 0;
        case WIFI_BAND_6GHZ:
            if(number == 2) return 5935;
            return number >= 1 && number <= 233 && number % 4 == 1 ? 5950 + 5 * number : 0;
        default:
            return 0;
    }
}

unsigned wifi_channel_of(unsigned mhz)
{
    switch(wifi_band(mhz))
    {
        case WIFI_BAND_2GHZ:
            return mhz == 2484 ? 14 : mhz >= 2412 ? (mhz - 2407) / 5 : 0;
        case WIFI_BAND_5GHZ:
            return mhz < 5000 ? (mhz - 4000) / 5 : (mhz - 5000) / 5;
        case WIFI_BAND_6GHZ:
            return mhz == 5935 ? 2 : mhz >= 5955 ? (mhz - 5950) / 5 : 0;
        default:
            return 0;
    }
}

bool wifi_psc(unsigned mhz)
{
    if(wifi_band(mhz) != WIFI_BAND_6GHZ || mhz == 5935) return false;

    unsigned n = wifi_channel_of(mhz);

    return n >= 5 && n <= 229 && (n - 5) % 16 == 0;
}

unsigned wifi_channel_max_width(uint8_t flags)
{
    return flags & WIFI_CHANNEL_NO_40MHZ    ? 20
           : flags & WIFI_CHANNEL_NO_80MHZ  ? 40
           : flags & WIFI_CHANNEL_NO_160MHZ ? 80
                                            : 160;
}

unsigned wifi_class_band(unsigned op_class)
{
    if(op_class >= 81 && op_class <= 84) return WIFI_BAND_2GHZ;
    if(op_class >= 115 && op_class <= 130) return WIFI_BAND_5GHZ;
    if(op_class >= 131 && op_class <= 137) return WIFI_BAND_6GHZ;

    return WIFI_BAND_NONE;
}

unsigned wifi_6ghz_center(unsigned number, unsigned width)
{
    unsigned span = width / 5;  // Channel numbers a channel of that width spans.

    if(width <= 20 || number < 1) return number;

    return (number - 1) / span * span + 1 + (span - 4) / 2;
}

/// The regulatory country.

typedef struct
{
    uint16_t code;
    char     alpha2[2];
} country_code;

// clang-format off
/// COUNTRY.SYS's countries, and a few more of the telephone's codes; "00" where a code names no one country.
static const country_code countries[] = {
    {  1, {'U', 'S'}}, {  2, {'C', 'A'}}, {  3, {'0', '0'}}, {  7, {'R', 'U'}}, { 20, {'E', 'G'}}, { 27, {'Z', 'A'}},
    { 30, {'G', 'R'}}, { 31, {'N', 'L'}}, { 32, {'B', 'E'}}, { 33, {'F', 'R'}}, { 34, {'E', 'S'}}, { 36, {'H', 'U'}},
    { 38, {'R', 'S'}}, { 39, {'I', 'T'}}, { 40, {'R', 'O'}}, { 41, {'C', 'H'}}, { 42, {'C', 'Z'}}, { 43, {'A', 'T'}},
    { 44, {'G', 'B'}}, { 45, {'D', 'K'}}, { 46, {'S', 'E'}}, { 47, {'N', 'O'}}, { 48, {'P', 'L'}}, { 49, {'D', 'E'}},
    { 51, {'P', 'E'}}, { 52, {'M', 'X'}}, { 54, {'A', 'R'}}, { 55, {'B', 'R'}}, { 56, {'C', 'L'}}, { 57, {'C', 'O'}},
    { 58, {'V', 'E'}}, { 60, {'M', 'Y'}}, { 61, {'0', '0'}}, { 62, {'I', 'D'}}, { 63, {'P', 'H'}}, { 64, {'N', 'Z'}},
    { 65, {'S', 'G'}}, { 66, {'T', 'H'}}, { 81, {'J', 'P'}}, { 82, {'K', 'R'}}, { 84, {'V', 'N'}}, { 86, {'C', 'N'}},
    { 88, {'T', 'W'}}, { 90, {'T', 'R'}}, { 91, {'I', 'N'}}, { 92, {'P', 'K'}}, {212, {'M', 'A'}}, {229, {'B', 'J'}},
    {351, {'P', 'T'}}, {352, {'L', 'U'}}, {353, {'I', 'E'}}, {354, {'I', 'S'}}, {356, {'M', 'T'}}, {357, {'C', 'Y'}},
    {358, {'F', 'I'}}, {359, {'B', 'G'}}, {370, {'L', 'T'}}, {371, {'L', 'V'}}, {372, {'E', 'E'}}, {374, {'A', 'M'}},
    {375, {'B', 'Y'}}, {380, {'U', 'A'}}, {381, {'R', 'S'}}, {385, {'H', 'R'}}, {386, {'S', 'I'}}, {387, {'B', 'A'}},
    {389, {'M', 'K'}}, {420, {'C', 'Z'}}, {421, {'S', 'K'}}, {423, {'L', 'I'}}, {785, {'0', '0'}}, {852, {'H', 'K'}},
    {886, {'T', 'W'}}, {966, {'S', 'A'}}, {971, {'A', 'E'}}, {972, {'I', 'L'}}, {976, {'M', 'N'}}, {992, {'T', 'J'}},
    {993, {'T', 'M'}}, {994, {'A', 'Z'}}, {995, {'G', 'E'}}, {996, {'K', 'G'}}, {997, {'K', 'Z'}}, {998, {'U', 'Z'}},
};
// clang-format on

void wifi_country(uint16_t code, char alpha2[2])
{
    alpha2[0] = '0';
    alpha2[1] = '0';

    for(size_t i = 0; i < sizeof(countries) / sizeof(countries[0]); i++)
        if(countries[i].code == code)
        {
            alpha2[0] = countries[i].alpha2[0];
            alpha2[1] = countries[i].alpha2[1];
            return;
        }
}

/** A range of channels' centre frequencies a country's rules allow, passive or not. */
typedef struct
{
    uint16_t from, to;
    bool     passive;  ///< Only listened to: radar to watch for, or no transmission before a network is heard.
} rule;

// clang-format off
/// ETSI's: 2.4 GHz to channel 13; 5 GHz's U-NII-1 active, the radar channels passive, 5.8 GHz's short range devices
/// only heard; 6 GHz's lower part, 5945 to 6425 MHz, its 20 MHz channels 1 to 93.
static const rule etsi[] = {
    {2412, 2472, false}, {5180, 5240, false}, {5260, 5320, true}, {5500, 5700, true}, {5745, 5825, true},
    {5955, 6415, false},
};

/// The FCC's: 2.4 GHz to channel 11, 12 and 13 only heard; 5 GHz's U-NII-1 and U-NII-3 active, the radar channels
/// passive; 6 GHz whole, its channel 2 included, indoors.
static const rule fcc[] = {
    {2412, 2462, false}, {2467, 2472, true}, {5180, 5240, false}, {5260, 5320, true}, {5500, 5720, true},
    {5745, 5825, false}, {5935, 7115, false},
};

/// The world's: 2.4 GHz's channels 1 to 11 active, every other one only heard.
static const rule world[] = {
    {2412, 2462, false}, {2467, 2484, true}, {4900, 5900, true}, {5935, 7115, true},
};
// clang-format on

/// ETSI's countries: the European Economic Area's, Switzerland and the United Kingdom.
static const char etsi_countries[] = "ATBEBGHRCYCZDKEEFIFRDEGRHUIEITLVLTLUMTNLPLPTROSKSIESSEISLINOCHGB";

/** The rules of a country, and how many. */
static const rule *rules_of(const char country[2], unsigned *count)
{
    for(size_t i = 0; etsi_countries[i]; i += 2)
        if(etsi_countries[i] == country[0] && etsi_countries[i + 1] == country[1])
        {
            *count = sizeof(etsi) / sizeof(etsi[0]);
            return etsi;
        }

    if(country[0] == 'U' && country[1] == 'S')
    {
        *count = sizeof(fcc) / sizeof(fcc[0]);
        return fcc;
    }

    *count = sizeof(world) / sizeof(world[0]);
    return world;
}

const char *wifi_regulatory_name(const char country[2])
{
    unsigned    count;
    const rule *r = rules_of(country, &count);

    return r == etsi ? "ETSI's (Europe)" : r == fcc ? "the FCC's (United States)" : "the world's";
}

unsigned wifi_regulatory_apply(const char country[2], const wifi_channel *in, unsigned count, wifi_channel *out)
{
    unsigned    rule_count, n = 0;
    const rule *rules = rules_of(country, &rule_count);

    for(unsigned i = 0; i < count; i++)
        for(unsigned r = 0; r < rule_count; r++)
        {
            if(in[i].mhz < rules[r].from || in[i].mhz > rules[r].to) continue;

            out[n] = in[i];

            if(rules[r].passive) out[n].flags |= WIFI_CHANNEL_PASSIVE;

            n++;
            break;
        }

    return n;
}
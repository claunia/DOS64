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
 * @file sonypad.c
 * @brief Sony's DualShock 4 and DualSense over Bluetooth (D376): input reports decoded, the output report built.
 */

#include <base/string.h>

#include "sonypad.h"

#define CRC_AT (SONYPAD_FULL_LENGTH - 4)

/// Where the state starts in each report, after the ID and the pad's own bytes.
#define SHORT_AT          1
#define DUALSENSE_FULL_AT 2
#define DS4_FULL_AT       3

/// The battery, in USB's report 1 after its ID: its level in the low nibble, 0 to 10 in tens of percent, and, on a
/// DualShock 4, whether a cable charges it; on a DualSense, the charge's state in the high nibble.
#define DS4_STATUS_AT         29
#define DS4_STATUS_CABLE      0x10
#define DS4_LEVEL_FULL        11  ///< Charged, on a cable.
#define DUALSENSE_STATUS_AT   52
#define DUALSENSE_DISCHARGING 0
#define DUALSENSE_CHARGING    1
#define DUALSENSE_CHARGED     2

/// The DualSense's output report: the tag after the sequence, then the common part's fields.
#define DS_OUTPUT_TAG            0x10
#define DS_VALID1_LIGHTBAR       0x04
#define DS_VALID1_PLAYER_LEDS    0x10
#define DS_VALID2_LIGHTBAR_SETUP 0x02
#define DS_LIGHTBAR_LIGHT_OUT    0x02  ///< Ends the blue light the pad shows as it connects.
#define DS_COMMON_AT             3
#define DS_VALID_FLAG1           1
#define DS_VALID_FLAG2           38
#define DS_LIGHTBAR_SETUP        41
#define DS_PLAYER_LEDS           43
#define DS_LIGHTBAR_RED          44

/// The DualShock 4's: its HID and CRC flags, then the common part.
#define DS4_HW_CONTROL     0xC0
#define DS4_VALID_LIGHTBAR 0x02
#define DS4_VALID_AT       3
#define DS4_RED_AT         8

uint8_t sonypad_model(uint16_t vendor, uint16_t product)
{
    if(vendor != SONYPAD_VENDOR) return SONYPAD_NONE;

    switch(product)
    {
        case 0x05C4:  // DualShock 4, the first model.
        case 0x09CC:  // DualShock 4, the second.
            return SONYPAD_DUALSHOCK4;
        case 0x0CE6:  // DualSense.
        case 0x0DF2:  // DualSense Edge.
            return SONYPAD_DUALSENSE;
        default:
            return SONYPAD_NONE;
    }
}

uint8_t sonypad_buttons(uint8_t model) { return model == SONYPAD_DUALSENSE ? 15 : 14; }

uint8_t sonypad_feature(uint8_t model)
{ return model == SONYPAD_DUALSENSE ? SONYPAD_DUALSENSE_FEATURE : SONYPAD_DS4_FEATURE; }

uint32_t sonypad_crc32(uint8_t seed, const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFu;

    for(size_t i = 0; i <= length; i++)
    {
        crc ^= i ? data[i - 1] : seed;

        for(int bit = 0; bit < 8; bit++) crc = crc & 1 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
    }

    return ~crc;
}

static bool crc_matches(const uint8_t *report)
{
    uint32_t told = (uint32_t)report[CRC_AT] | (uint32_t)report[CRC_AT + 1] << 8 | (uint32_t)report[CRC_AT + 2] << 16 |
                    (uint32_t)report[CRC_AT + 3] << 24;

    return sonypad_crc32(SONYPAD_CRC_INPUT, report, CRC_AT) == told;
}

/** A level in tens of percent, 0 to 10, as percent: the middle of its ten, so that 0 is not an empty battery. */
static uint8_t tens(unsigned level) { return (uint8_t)(level >= 10 ? 100 : level * 10 + 5); }

static uint8_t ds4_battery(uint8_t status)
{
    unsigned level = status & 0x0F;

    if(!(status & DS4_STATUS_CABLE) || level <= 10) return level <= 10 ? tens(level) : 100;

    return level == DS4_LEVEL_FULL ? 100 : SONYPAD_NO_BATTERY;
}

static uint8_t dualsense_battery(uint8_t status)
{
    switch(status >> 4)
    {
        case DUALSENSE_DISCHARGING:
        case DUALSENSE_CHARGING:
            return tens(status & 0x0F);
        case DUALSENSE_CHARGED:
            return 100;
        default:  // A fault, or a temperature out of the battery's range: no level is told.
            return SONYPAD_NO_BATTERY;
    }
}

/**
 * The state in the short report's order: sticks at 0 to 3, the hat and face buttons at 4, the shoulders, Create (or
 * Share), Options and the sticks at 5, PS and the touch pad at 6, the triggers at 7 and 8.
 */
static void decode_short(const uint8_t *r, sonypad_state *out)
{
    out->axes[0] = r[0];
    out->axes[1] = r[1];
    out->axes[2] = r[2];
    out->axes[3] = r[3];
    out->axes[4] = r[7];
    out->axes[5] = r[8];
    out->hat     = (r[4] & 0x0F) < 8 ? r[4] & 0x0F : 0xFF;
    out->buttons = (uint32_t)(r[4] >> 4) | (uint32_t)r[5] << 4 | (uint32_t)(r[6] & 0x03) << 12;
    out->battery = SONYPAD_NO_BATTERY;
}

bool sonypad_decode(uint8_t model, const uint8_t *report, size_t length, sonypad_state *out, bool *full)
{
    if(full) *full = false;

    if(!length || model == SONYPAD_NONE) return false;

    switch(report[0])
    {
        case SONYPAD_SHORT:
            if(length < SHORT_AT + 9) return false;

            decode_short(report + SHORT_AT, out);
            return true;
        case SONYPAD_DS4_FULL:
            if(model != SONYPAD_DUALSHOCK4 || length < SONYPAD_FULL_LENGTH || !crc_matches(report)) return false;

            // USB's report 1, after the ID: laid out as the short report.
            decode_short(report + DS4_FULL_AT, out);
            out->battery = ds4_battery(report[DS4_FULL_AT + DS4_STATUS_AT]);
            break;
        case SONYPAD_DUALSENSE_FULL:
        {
            if(model != SONYPAD_DUALSENSE || length < SONYPAD_FULL_LENGTH || !crc_matches(report)) return false;

            // USB's report 1, after the ID: the sticks, the triggers, a counter, then the hat and the buttons, mute
            // among them.
            const uint8_t *r = report + DUALSENSE_FULL_AT;

            out->axes[0] = r[0];
            out->axes[1] = r[1];
            out->axes[2] = r[2];
            out->axes[3] = r[3];
            out->axes[4] = r[4];
            out->axes[5] = r[5];
            out->hat     = (r[7] & 0x0F) < 8 ? r[7] & 0x0F : 0xFF;
            out->buttons = (uint32_t)(r[7] >> 4) | (uint32_t)r[8] << 4 | (uint32_t)(r[9] & 0x07) << 12;
            out->battery = dualsense_battery(r[DUALSENSE_STATUS_AT]);
            break;
        }
        default:
            return false;
    }

    if(full) *full = true;

    return true;
}

static void put_crc(uint8_t *out)
{
    uint32_t crc = sonypad_crc32(SONYPAD_CRC_OUTPUT, out, CRC_AT);

    out[CRC_AT]     = (uint8_t)crc;
    out[CRC_AT + 1] = (uint8_t)(crc >> 8);
    out[CRC_AT + 2] = (uint8_t)(crc >> 16);
    out[CRC_AT + 3] = (uint8_t)(crc >> 24);
}

size_t sonypad_output(uint8_t model, uint8_t sequence, uint8_t player_leds, uint8_t red, uint8_t green, uint8_t blue,
                      uint8_t *out, size_t room)
{
    if(model == SONYPAD_NONE || room < SONYPAD_FULL_LENGTH) return 0;

    base_memset(out, 0, SONYPAD_FULL_LENGTH);

    if(model == SONYPAD_DUALSENSE)
    {
        uint8_t *common = out + DS_COMMON_AT;

        out[0]                      = SONYPAD_DUALSENSE_FULL;
        out[1]                      = (uint8_t)((sequence & 0x0F) << 4);
        out[2]                      = DS_OUTPUT_TAG;
        common[DS_VALID_FLAG1]      = DS_VALID1_LIGHTBAR | DS_VALID1_PLAYER_LEDS;
        common[DS_VALID_FLAG2]      = DS_VALID2_LIGHTBAR_SETUP;
        common[DS_LIGHTBAR_SETUP]   = DS_LIGHTBAR_LIGHT_OUT;
        common[DS_PLAYER_LEDS]      = (uint8_t)(player_leds & 0x1F);
        common[DS_LIGHTBAR_RED]     = red;
        common[DS_LIGHTBAR_RED + 1] = green;
        common[DS_LIGHTBAR_RED + 2] = blue;
    }
    else
    {
        out[0]              = SONYPAD_DS4_FULL;
        out[1]              = DS4_HW_CONTROL;
        out[DS4_VALID_AT]   = DS4_VALID_LIGHTBAR;
        out[DS4_RED_AT]     = red;
        out[DS4_RED_AT + 1] = green;
        out[DS4_RED_AT + 2] = blue;
    }

    put_crc(out);
    return SONYPAD_FULL_LENGTH;
}
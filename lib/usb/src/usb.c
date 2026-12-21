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
 * @file usb.c
 * @brief Walking USB configuration descriptors.
 */

#include <base/string.h>

#include <usb/usb.h>

/**
 * Fills @p out from the interface descriptor at @p at and the descriptors that follow it, up to the next interface's.
 */
static void parse_interface(const uint8_t *config, size_t length, size_t at, usb_interface *out)
{
    const uint8_t *d = config + at;

    base_memset(out, 0, sizeof(*out));
    out->number          = d[2];
    out->alternate       = d[3];
    out->interface_class = d[5];
    out->subclass        = d[6];
    out->protocol        = d[7];

    for(at += d[0]; at + 2 <= length && config[at] >= 2 && at + config[at] <= length; at += config[at])
    {
        d = config + at;

        uint8_t size = d[0];

        if(d[1] == USB_DESCRIPTOR_INTERFACE) break;

        if(d[1] == USB_DESCRIPTOR_ENDPOINT && size >= 7 && out->endpoint_count < 8)
        {
            usb_endpoint *e = &out->endpoints[out->endpoint_count++];

            e->address    = d[2];
            e->type       = d[3] & 3;
            e->max_packet = (uint16_t)(d[4] | d[5] << 8);
            e->interval   = d[6];
        }
        else if(d[1] == USB_DESCRIPTOR_SS_COMPANION && size >= 6 && out->endpoint_count)
        {
            usb_endpoint *e = &out->endpoints[out->endpoint_count - 1];

            e->max_burst = d[2];

            if(e->type == USB_ENDPOINT_BULK) e->max_streams = d[3] & 0x1F;
        }
        else if(d[1] == USB_DESCRIPTOR_PIPE_USAGE && size >= 4 && out->endpoint_count &&
                out->interface_class == USB_CLASS_STORAGE)
            out->endpoints[out->endpoint_count - 1].pipe = d[2];
        else if(d[1] == USB_DESCRIPTOR_HID && size >= 9)
        {
            // The class descriptors it lists: the report descriptor's length.
            for(unsigned i = 0; i < d[5] && 6 + i * 3 + 2 < size; i++)
                if(d[6 + i * 3] == USB_DESCRIPTOR_REPORT)
                    out->report_length = (uint16_t)(d[7 + i * 3] | d[8 + i * 3] << 8);
        }
    }
}

/**
 * Finds the interface descriptor of interface @p number's setting @p alternate or, when @p number is 0xFFFF, the
 * @p index -th one of alternate setting 0. Its offset, or the configuration's length when there is none.
 */
static size_t find_interface(const uint8_t *config, size_t length, unsigned index, unsigned number, uint8_t alternate)
{
    unsigned seen = 0;

    for(size_t at = 0; at + 2 <= length && config[at] >= 2 && at + config[at] <= length; at += config[at])
    {
        const uint8_t *d = config + at;

        if(d[1] != USB_DESCRIPTOR_INTERFACE || d[0] < 9) continue;

        if(number == 0xFFFF ? d[3] == 0 && seen++ == index : d[2] == number && d[3] == alternate) return at;
    }

    return length;
}

bool usb_config_interface(const uint8_t *config, size_t length, unsigned index, usb_interface *out)
{
    size_t at = find_interface(config, length, index, 0xFFFF, 0);

    base_memset(out, 0, sizeof(*out));

    if(at == length) return false;

    parse_interface(config, length, at, out);
    return true;
}

bool usb_config_setting(const uint8_t *config, size_t length, uint8_t number, uint8_t alternate, usb_interface *out)
{
    size_t at = find_interface(config, length, 0, number, alternate);

    base_memset(out, 0, sizeof(*out));

    if(at == length) return false;

    parse_interface(config, length, at, out);
    return true;
}
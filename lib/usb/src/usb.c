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

bool usb_config_interface(const uint8_t *config, size_t length, unsigned index, usb_interface *out)
{
    unsigned seen  = 0;
    bool     found = false;

    base_memset(out, 0, sizeof(*out));

    for(size_t at = 0; at + 2 <= length && config[at] >= 2;)
    {
        const uint8_t *d    = config + at;
        uint8_t        size = d[0];

        if(at + size > length) break;

        if(d[1] == USB_DESCRIPTOR_INTERFACE && size >= 9)
        {
            // The interface wanted ends at the next one; alternate settings other than 0 are not counted.
            if(found) break;

            if(d[3] == 0 && seen++ == index)
            {
                found                = true;
                out->number          = d[2];
                out->alternate       = d[3];
                out->interface_class = d[5];
                out->subclass        = d[6];
                out->protocol        = d[7];
            }
        }
        else if(found && d[1] == USB_DESCRIPTOR_ENDPOINT && size >= 7 && out->endpoint_count < 8)
        {
            usb_endpoint *e = &out->endpoints[out->endpoint_count++];

            e->address    = d[2];
            e->type       = d[3] & 3;
            e->max_packet = (uint16_t)(d[4] | d[5] << 8);
            e->interval   = d[6];
        }
        else if(found && d[1] == USB_DESCRIPTOR_SS_COMPANION && size >= 6 && out->endpoint_count)
            out->endpoints[out->endpoint_count - 1].max_burst = d[2];
        else if(found && d[1] == USB_DESCRIPTOR_HID && size >= 9)
        {
            // The class descriptors it lists: the report descriptor's length.
            for(unsigned i = 0; i < d[5] && 6 + i * 3 + 2 < size; i++)
                if(d[6 + i * 3] == USB_DESCRIPTOR_REPORT)
                    out->report_length = (uint16_t)(d[7 + i * 3] | d[8 + i * 3] << 8);
        }

        at += size;
    }

    return found;
}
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
 * @file spp.c
 * @brief BTCOM.SYS's Serial Port Profile, its pure half (D385): line settings as RPN, modem lines as MSC, breaks, and
 * the profile's SDP record.
 */

#include "spp.h"

/// RPN's bit rates, by code.
static const uint32_t rates[] = {2400, 4800, 7200, 9600, 19200, 38400, 57600, 115200, 230400};

#define RATES ((uint8_t)(sizeof(rates) / sizeof(rates[0])))

uint8_t spp_rpn_baud_code(uint32_t baud)
{
    if(baud <= rates[0]) return 0;

    for(uint8_t code = 1; code < RATES; code++)
    {
        if(baud > rates[code]) continue;

        // Between two codes: the nearer, the faster when halfway, as a device faster than asked loses nothing.
        return baud - rates[code - 1] < rates[code] - baud ? (uint8_t)(code - 1) : code;
    }

    return RATES - 1;
}

uint32_t spp_rpn_baud(uint8_t code) { return code < RATES ? rates[code] : 0; }

void spp_rpn_from_settings(const dos64_port_settings *settings, spp_rpn *out)
{
    out->baud      = spp_rpn_baud_code(settings->baud);
    out->data_bits = settings->data_bits >= 5 && settings->data_bits <= 8 ? settings->data_bits : 8;
    out->stop_15   = settings->stop_halves > 2;
    out->parity    = settings->parity != DOS64_PARITY_NONE;

    switch(settings->parity)
    {
        case DOS64_PARITY_EVEN:
            out->parity_type = SPP_RPN_PARITY_EVEN;
            break;
        case DOS64_PARITY_MARK:
            out->parity_type = SPP_RPN_PARITY_MARK;
            break;
        case DOS64_PARITY_SPACE:
            out->parity_type = SPP_RPN_PARITY_SPACE;
            break;
        default:
            out->parity_type = SPP_RPN_PARITY_ODD;
            break;
    }

    out->flow = 0;

    if(settings->flow & DOS64_FLOW_XON) out->flow |= SPP_RPN_FLOW_XON_INPUT | SPP_RPN_FLOW_XON_OUTPUT;

    if(settings->rts == DOS64_SIGNAL_HANDSHAKE) out->flow |= SPP_RPN_FLOW_RTR_INPUT;

    if(settings->flow & DOS64_FLOW_OCTS) out->flow |= SPP_RPN_FLOW_RTR_OUTPUT;

    if(settings->dtr == DOS64_SIGNAL_HANDSHAKE) out->flow |= SPP_RPN_FLOW_RTC_INPUT;

    if(settings->flow & DOS64_FLOW_ODSR) out->flow |= SPP_RPN_FLOW_RTC_OUTPUT;

    out->xon  = 0x11;
    out->xoff = 0x13;
    out->mask = SPP_RPN_MASK_ALL;
}

/** A flag of the port's flow control set or cleared as RPN's flags say, when its mask has them. */
static void follow(uint8_t *flags, uint8_t flag, const spp_rpn *rpn, uint8_t rpn_flags)
{
    if(!(rpn->mask & ((uint16_t)rpn_flags << 8))) return;

    if(rpn->flow & rpn_flags)
        *flags |= flag;
    else
        *flags &= (uint8_t)~flag;
}

/** A line, RTS or DTR, handshaking as RPN's input flag says, when its mask has it; an ON line left alone. */
static void follow_signal(uint8_t *signal, const spp_rpn *rpn, uint8_t rpn_flag)
{
    if(!(rpn->mask & ((uint16_t)rpn_flag << 8))) return;

    if(rpn->flow & rpn_flag)
        *signal = DOS64_SIGNAL_HANDSHAKE;
    else if(*signal == DOS64_SIGNAL_HANDSHAKE)
        *signal = DOS64_SIGNAL_ON;
}

void spp_rpn_to_settings(const spp_rpn *rpn, dos64_port_settings *settings)
{
    if((rpn->mask & SPP_RPN_MASK_BAUD) && spp_rpn_baud(rpn->baud)) settings->baud = spp_rpn_baud(rpn->baud);

    if((rpn->mask & SPP_RPN_MASK_DATA_BITS) && rpn->data_bits >= 5 && rpn->data_bits <= 8)
        settings->data_bits = rpn->data_bits;

    if(rpn->mask & SPP_RPN_MASK_STOP_BITS) settings->stop_halves = rpn->stop_15 ? 4 : 2;

    // One and a half stop bits are what five data bits have instead of two.
    if(settings->stop_halves > 2) settings->stop_halves = settings->data_bits == 5 ? 3 : 4;

    if(rpn->mask & (SPP_RPN_MASK_PARITY | SPP_RPN_MASK_PARITY_TYPE))
    {
        bool    on   = rpn->mask & SPP_RPN_MASK_PARITY ? rpn->parity : settings->parity != DOS64_PARITY_NONE;
        uint8_t type = rpn->parity_type;

        if(!(rpn->mask & SPP_RPN_MASK_PARITY_TYPE))
        {
            spp_rpn now;

            spp_rpn_from_settings(settings, &now);
            type = now.parity_type;
        }

        static const uint8_t parities[] = {DOS64_PARITY_ODD, DOS64_PARITY_EVEN, DOS64_PARITY_MARK, DOS64_PARITY_SPACE};

        settings->parity = on ? parities[type & 3] : DOS64_PARITY_NONE;
    }

    uint8_t xon = settings->flow & DOS64_FLOW_XON ? SPP_RPN_FLOW_XON_INPUT | SPP_RPN_FLOW_XON_OUTPUT : 0;

    // DOS64's XON/XOFF goes both ways: either of RPN's turns it on.
    follow(&xon, SPP_RPN_FLOW_XON_INPUT | SPP_RPN_FLOW_XON_OUTPUT, rpn,
           SPP_RPN_FLOW_XON_INPUT | SPP_RPN_FLOW_XON_OUTPUT);

    settings->flow = (uint8_t)((settings->flow & ~DOS64_FLOW_XON) | (xon ? DOS64_FLOW_XON : 0));

    follow(&settings->flow, DOS64_FLOW_OCTS, rpn, SPP_RPN_FLOW_RTR_OUTPUT);
    follow(&settings->flow, DOS64_FLOW_ODSR, rpn, SPP_RPN_FLOW_RTC_OUTPUT);
    follow_signal(&settings->rts, rpn, SPP_RPN_FLOW_RTR_INPUT);
    follow_signal(&settings->dtr, rpn, SPP_RPN_FLOW_RTC_INPUT);
}

void spp_rpn_encode(const spp_rpn *rpn, uint8_t out[SPP_RPN_VALUES])
{
    uint8_t data = rpn->data_bits >= 5 && rpn->data_bits <= 8 ? (uint8_t)(rpn->data_bits - 5) : 3;

    out[0] = rpn->baud;
    out[1] = (uint8_t)(data | (rpn->stop_15 ? 0x04 : 0) | (rpn->parity ? 0x08 : 0) | ((rpn->parity_type & 3) << 4));
    out[2] = rpn->flow & 0x3F;
    out[3] = rpn->xon;
    out[4] = rpn->xoff;
    out[5] = (uint8_t)(rpn->mask & 0x7F);
    out[6] = (uint8_t)((rpn->mask >> 8) & 0x3F);
}

bool spp_rpn_decode(const uint8_t *values, size_t length, spp_rpn *out)
{
    if(length < SPP_RPN_VALUES) return false;

    out->baud        = values[0];
    out->data_bits   = (uint8_t)(5 + (values[1] & 3));
    out->stop_15     = values[1] & 0x04;
    out->parity      = values[1] & 0x08;
    out->parity_type = (values[1] >> 4) & 3;
    out->flow        = values[2] & 0x3F;
    out->xon         = values[3];
    out->xoff        = values[4];
    out->mask        = (uint16_t)((values[5] & 0x7F) | (values[6] & 0x3F) << 8);

    return true;
}

void spp_rpn_answer(const spp_rpn *request, const spp_rpn *current, spp_rpn *out)
{
    *out = *current;

    uint16_t mask = request->mask & SPP_RPN_MASK_ALL;

    if(!spp_rpn_baud(request->baud)) mask &= (uint16_t)~SPP_RPN_MASK_BAUD;

    if(mask & SPP_RPN_MASK_BAUD) out->baud = request->baud;

    if(mask & SPP_RPN_MASK_DATA_BITS) out->data_bits = request->data_bits;

    if(mask & SPP_RPN_MASK_STOP_BITS) out->stop_15 = request->stop_15;

    if(mask & SPP_RPN_MASK_PARITY) out->parity = request->parity;

    if(mask & SPP_RPN_MASK_PARITY_TYPE) out->parity_type = request->parity_type;

    if(mask & SPP_RPN_MASK_XON_CHAR) out->xon = request->xon;

    if(mask & SPP_RPN_MASK_XOFF_CHAR) out->xoff = request->xoff;

    uint8_t flows = (uint8_t)(mask >> 8);

    out->flow = (uint8_t)((out->flow & ~flows) | (request->flow & flows));
    out->mask = mask;
}

uint8_t spp_v24_from_lines(uint8_t mcr)
{
    uint8_t v24 = SPP_V24_EA;

    if(mcr & 0x01) v24 |= SPP_V24_RTC | SPP_V24_DV;

    if(mcr & 0x02) v24 |= SPP_V24_RTR;

    return v24;
}

uint8_t spp_v24_to_msr(uint8_t v24, uint8_t msr)
{
    uint8_t lines   = (uint8_t)((v24 & SPP_V24_RTR ? SPP_MSR_CTS : 0) | (v24 & SPP_V24_RTC ? SPP_MSR_DSR : 0) |
                                (v24 & SPP_V24_IC ? SPP_MSR_RI : 0) | (v24 & SPP_V24_DV ? SPP_MSR_DCD : 0));
    uint8_t changed = (uint8_t)(lines ^ msr);
    uint8_t marks   = msr & 0x0F;

    if(changed & SPP_MSR_CTS) marks |= SPP_MSR_DCTS;

    if(changed & SPP_MSR_DSR) marks |= SPP_MSR_DDSR;

    if(changed & SPP_MSR_DCD) marks |= SPP_MSR_DDCD;

    if((msr & SPP_MSR_RI) && !(lines & SPP_MSR_RI)) marks |= SPP_MSR_TERI;

    return lines | marks;
}

uint8_t spp_break_encode(unsigned milliseconds)
{
    unsigned units = (milliseconds + 199) / 200;

    if(units < 1) units = 1;

    if(units > 15) units = 15;

    return (uint8_t)(0x03 | units << 4);
}

unsigned spp_break_decode(uint8_t octet) { return octet & 0x02 ? (unsigned)(octet >> 4) * 200 : 0; }

/** RFCOMM's server channel in a ProtocolDescriptorList, which must have L2CAP before it; 0 without one. */
static uint8_t rfcomm_channel(const sdp_element *list)
{
    sdp_element protocols = *list, protocol, uuid, parameter;
    size_t      cursor    = 0;
    bool        l2cap     = false;

    // A list of alternative stacks: the first is taken.
    if(protocols.type == SDP_ALTERNATIVE && !sdp_next(list, &cursor, &protocols)) return 0;

    if(protocols.type != SDP_SEQUENCE) return 0;

    cursor = 0;

    while(sdp_next(&protocols, &cursor, &protocol))
    {
        size_t inner = 0;

        if(protocol.type != SDP_SEQUENCE || !sdp_next(&protocol, &inner, &uuid) || uuid.type != SDP_UUID) continue;

        if(sdp_uuid_is(&uuid, SDP_UUID_L2CAP)) l2cap = true;

        if(!sdp_uuid_is(&uuid, SPP_UUID_RFCOMM)) continue;

        uint64_t channel;

        if(l2cap && sdp_next(&protocol, &inner, &parameter) && parameter.type == SDP_UINT &&
           sdp_uint(&parameter, &channel) && channel >= SPP_CHANNEL_MIN && channel <= SPP_CHANNEL_MAX)
            return (uint8_t)channel;

        return 0;
    }

    return 0;
}

bool spp_service_find(const sdp_element *lists, unsigned index, spp_service *out)
{
    sdp_element record, value;
    size_t      cursor = 0;

    if(lists->type != SDP_SEQUENCE) return false;

    while(sdp_next(lists, &cursor, &record))
    {
        if(record.type != SDP_SEQUENCE || !sdp_record_has_class(&record, SPP_UUID_SERIAL_PORT)) continue;

        if(!sdp_attribute(&record, SDP_ATTR_PROTOCOL_DESCRIPTOR_LIST, &value)) continue;

        uint8_t channel = rfcomm_channel(&value);

        if(!channel || index--) continue;

        out->channel     = channel;
        out->version     = sdp_profile_version(&record, SPP_UUID_SERIAL_PORT);
        out->name        = NULL;
        out->name_length = 0;

        if(sdp_attribute(&record, SDP_ATTR_SERVICE_NAME, &value) && value.type == SDP_TEXT)
        {
            out->name        = value.data;
            out->name_length = value.length;
        }

        return true;
    }

    return false;
}

/** Appends bytes to a record being built; false, leaving it, when they do not fit. */
static bool put(uint8_t *out, size_t room, size_t *at, const uint8_t *bytes, size_t length)
{
    if(*at + length > room) return false;

    for(size_t i = 0; i < length; i++) out[*at + i] = bytes[i];

    *at += length;

    return true;
}

size_t spp_record_build(uint8_t *out, size_t room, uint32_t handle, uint8_t channel, const char *name)
{
    size_t name_length = 0;

    while(name && name[name_length]) name_length++;

    if(channel < SPP_CHANNEL_MIN || channel > SPP_CHANNEL_MAX || name_length > SPP_NAME_MAX) return 0;

    const uint8_t head[] = {0x09, 0x00, 0x00, 0x0A, (uint8_t)(handle >> 24), (uint8_t)(handle >> 16),
                            (uint8_t)(handle >> 8), (uint8_t)handle,
                            // ServiceClassIDList: the Serial Port.
                            0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x01,
                            // ProtocolDescriptorList: L2CAP, then RFCOMM on its channel.
                            0x09, 0x00, 0x04, 0x35, 0x0C, 0x35, 0x03, 0x19, 0x01, 0x00, 0x35, 0x05, 0x19, 0x00, 0x03,
                            0x08, channel,
                            // BrowseGroupList: the public browse root.
                            0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02,
                            // LanguageBaseAttributeIDList: English, UTF-8, from 0100h.
                            0x09, 0x00, 0x06, 0x35, 0x09, 0x09, 0x65, 0x6E, 0x09, 0x00, 0x6A, 0x09, 0x01, 0x00,
                            // BluetoothProfileDescriptorList: the Serial Port Profile 1.2.
                            0x09, 0x00, 0x09, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x01, 0x09,
                            (uint8_t)(SPP_VERSION >> 8), (uint8_t)SPP_VERSION,
                            // ServiceName, as text.
                            0x09, 0x01, 0x00, 0x25, (uint8_t)name_length};
    const uint8_t sequence[] = {0x35, (uint8_t)(sizeof(head) + name_length)};
    size_t        at         = 0;

    if(!put(out, room, &at, sequence, sizeof(sequence)) || !put(out, room, &at, head, sizeof(head)) ||
       !put(out, room, &at, (const uint8_t *)name, name_length))
        return 0;

    return at;
}
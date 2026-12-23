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
 * @file smp.c
 * @brief SMP's commands built and taken apart, and the pairing method chosen (D371).
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part H.
 */

#include "smp.h"

/** The length of each command, its code included, by code; 0 for the reserved ones. */
static const uint8_t lengths[] = {
    [SMP_PAIRING_REQUEST] = 7,      [SMP_PAIRING_RESPONSE] = 7,      [SMP_PAIRING_CONFIRM] = 17,
    [SMP_PAIRING_RANDOM] = 17,      [SMP_PAIRING_FAILED] = 2,        [SMP_ENCRYPTION_INFO] = 17,
    [SMP_CENTRAL_ID] = 11,          [SMP_IDENTITY_INFO] = 17,        [SMP_IDENTITY_ADDRESS] = 8,
    [SMP_SIGNING_INFO] = 17,        [SMP_SECURITY_REQUEST] = 2,      [SMP_PAIRING_PUBLIC_KEY] = 65,
    [SMP_PAIRING_DHKEY_CHECK] = 17, [SMP_KEYPRESS_NOTIFICATION] = 2,
};

static size_t length_of(uint8_t code) { return code < sizeof(lengths) ? lengths[code] : 0; }

static void copy(uint8_t *out, const uint8_t *in, size_t length)
{
    for(size_t i = 0; i < length; i++) out[i] = in[i];
}

size_t smp_build(const smp_packet *packet, uint8_t *out, size_t size)
{
    size_t length = length_of(packet->code);

    if(!length || size < length) return 0;

    out[0] = packet->code;

    switch(packet->code)
    {
        case SMP_PAIRING_REQUEST:
        case SMP_PAIRING_RESPONSE:
            out[1] = packet->features.io;
            out[2] = packet->features.oob;
            out[3] = packet->features.auth;
            out[4] = packet->features.key_size;
            out[5] = packet->features.init_dist;
            out[6] = packet->features.resp_dist;
            break;
        case SMP_PAIRING_FAILED:
            out[1] = packet->reason;
            break;
        case SMP_SECURITY_REQUEST:
            out[1] = packet->auth;
            break;
        case SMP_KEYPRESS_NOTIFICATION:
            out[1] = packet->keypress;
            break;
        case SMP_PAIRING_PUBLIC_KEY:
            copy(out + 1, packet->public_key, 64);
            break;
        case SMP_CENTRAL_ID:
            out[1] = (uint8_t)packet->central_id.ediv;
            out[2] = (uint8_t)(packet->central_id.ediv >> 8);
            copy(out + 3, packet->central_id.rand, 8);
            break;
        case SMP_IDENTITY_ADDRESS:
            out[1] = packet->identity.random;
            copy(out + 2, packet->identity.address, 6);
            break;
        default:
            copy(out + 1, packet->value, 16);
            break;
    }

    return length;
}

/** Whether the Pairing Feature Exchange's fields are in their ranges. */
static bool features_valid(const smp_features *f)
{
    return f->io <= SMP_IO_KEYBOARD_DISPLAY && f->oob <= 1 && f->key_size >= SMP_KEY_SIZE_MIN &&
           f->key_size <= SMP_KEY_SIZE_MAX;
}

int smp_parse(const uint8_t *data, size_t length, smp_packet *packet)
{
    size_t expected;

    if(!length) return SMP_ERR_INVALID_PARAMETERS;

    expected     = length_of(data[0]);
    packet->code = data[0];

    if(!expected) return SMP_PARSE_IGNORE;

    if(length != expected) return SMP_ERR_INVALID_PARAMETERS;

    switch(data[0])
    {
        case SMP_PAIRING_REQUEST:
        case SMP_PAIRING_RESPONSE:
            packet->features.io        = data[1];
            packet->features.oob       = data[2];
            packet->features.auth      = data[3];
            packet->features.key_size  = data[4];
            packet->features.init_dist = data[5];
            packet->features.resp_dist = data[6];
            return features_valid(&packet->features) ? SMP_PARSE_OK : SMP_ERR_INVALID_PARAMETERS;
        case SMP_PAIRING_FAILED:
            packet->reason = data[1];
            return SMP_PARSE_OK;
        case SMP_SECURITY_REQUEST:
            packet->auth = data[1];
            return SMP_PARSE_OK;
        case SMP_KEYPRESS_NOTIFICATION:
            packet->keypress = data[1];
            return data[1] <= SMP_KEYPRESS_COMPLETED ? SMP_PARSE_OK : SMP_ERR_INVALID_PARAMETERS;
        case SMP_PAIRING_PUBLIC_KEY:
            copy(packet->public_key, data + 1, 64);
            return SMP_PARSE_OK;
        case SMP_CENTRAL_ID:
            packet->central_id.ediv = (uint16_t)(data[1] | data[2] << 8);
            copy(packet->central_id.rand, data + 3, 8);
            return SMP_PARSE_OK;
        case SMP_IDENTITY_ADDRESS:
            packet->identity.random = data[1];
            copy(packet->identity.address, data + 2, 6);
            return data[1] <= 1 ? SMP_PARSE_OK : SMP_ERR_INVALID_PARAMETERS;
        default:
            copy(packet->value, data + 1, 16);
            return SMP_PARSE_OK;
    }
}

smp_method smp_io_method(uint8_t io_initiator, uint8_t io_responder, bool secure_connections)
{
    // Table 2.8, by the responder's capability (rows) and the initiator's (columns): DisplayOnly, DisplayYesNo,
    // KeyboardOnly, NoInputNoOutput, KeyboardDisplay. NC is Passkey Entry's cell in legacy pairing (the second
    // method below) and Numeric Comparison with Secure Connections.
    enum
    {
        JW,
        PI,  ///< Passkey: the responder displays, the initiator inputs.
        PR,  ///< Passkey: the initiator displays, the responder inputs.
        PB,  ///< Passkey: both input.
        NJ,  ///< Numeric Comparison, Just Works in legacy pairing.
        NR,  ///< Numeric Comparison, PR in legacy pairing.
        NI,  ///< Numeric Comparison, PI in legacy pairing.
    };

    static const uint8_t table[5][5] = {
        {JW, JW, PI, JW, PI}, // DisplayOnly.
        {JW, NJ, PI, JW, NI}, // DisplayYesNo.
        {PR, PR, PB, JW, PR}, // KeyboardOnly.
        {JW, JW, JW, JW, JW}, // NoInputNoOutput.
        {PR, NR, PI, JW, NR}, // KeyboardDisplay.
    };
    uint8_t cell;

    if(io_initiator > SMP_IO_KEYBOARD_DISPLAY || io_responder > SMP_IO_KEYBOARD_DISPLAY) return SMP_METHOD_JUST_WORKS;

    cell = table[io_responder][io_initiator];

    switch(cell)
    {
        case PI:
            return SMP_METHOD_PASSKEY_INITIATOR_INPUTS;
        case PR:
            return SMP_METHOD_PASSKEY_RESPONDER_INPUTS;
        case PB:
            return SMP_METHOD_PASSKEY_BOTH_INPUT;
        case NJ:
            return secure_connections ? SMP_METHOD_NUMERIC_COMPARISON : SMP_METHOD_JUST_WORKS;
        case NR:
            return secure_connections ? SMP_METHOD_NUMERIC_COMPARISON : SMP_METHOD_PASSKEY_RESPONDER_INPUTS;
        case NI:
            return secure_connections ? SMP_METHOD_NUMERIC_COMPARISON : SMP_METHOD_PASSKEY_INITIATOR_INPUTS;
        default:
            return SMP_METHOD_JUST_WORKS;
    }
}

int smp_negotiate(const smp_features *request, const smp_features *response, uint8_t min_key_size, smp_pairing *out)
{
    bool sc   = (request->auth & SMP_AUTH_SC) && (response->auth & SMP_AUTH_SC);
    bool mitm = (request->auth & SMP_AUTH_MITM) || (response->auth & SMP_AUTH_MITM);
    bool oob  = sc ? request->oob || response->oob : request->oob && response->oob;

    out->secure_connections = sc;
    out->bonding            = (request->auth & 3) == SMP_AUTH_BONDING && (response->auth & 3) == SMP_AUTH_BONDING;
    out->keypress           = (request->auth & SMP_AUTH_KEYPRESS) && (response->auth & SMP_AUTH_KEYPRESS);
    out->ct2                = (request->auth & SMP_AUTH_CT2) && (response->auth & SMP_AUTH_CT2);
    out->key_size           = request->key_size < response->key_size ? request->key_size : response->key_size;
    out->init_dist          = request->init_dist & response->init_dist;
    out->resp_dist          = request->resp_dist & response->resp_dist;

    // OOB data decides first (both sides' in legacy pairing, either's with Secure Connections), then MITM: when
    // neither asked for it the IO capabilities are ignored (tables 2.6 and 2.7).
    if(oob)
        out->method = SMP_METHOD_OOB;
    else if(!mitm)
        out->method = SMP_METHOD_JUST_WORKS;
    else
        out->method = smp_io_method(request->io, response->io, sc);

    out->authenticated = out->method != SMP_METHOD_JUST_WORKS;
    return out->key_size < min_key_size ? SMP_ERR_ENCRYPTION_KEY_SIZE : SMP_PARSE_OK;
}

void smp_passkey_value(uint32_t passkey, uint8_t out[16])
{
    for(int i = 0; i < 16; i++) out[i] = i < 4 ? (uint8_t)(passkey >> (8 * i)) : 0;
}
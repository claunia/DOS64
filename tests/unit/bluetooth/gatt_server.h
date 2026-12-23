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
 * @file gatt_server.h
 * @brief A GATT server for the GATT client's and HOGP's tests: an attribute table answering ATT's requests as volume 3,
 * parts F and G, of the Core Specification say a server does, built with the client's own PDU builders.
 */

#ifndef DOS64_TESTS_BLUETOOTH_GATT_SERVER_H
#define DOS64_TESTS_BLUETOOTH_GATT_SERVER_H

#include <algorithm>
#include <cstdint>
#include <vector>

#include "att.h"
#include "gatt.h"

namespace test
{
using bytes = std::vector<uint8_t>;

class GattServer
{
public:
    struct Attribute
    {
        uint16_t handle;
        att_uuid type;
        bytes    value;
        bool     readable      = true;
        bool     authenticated = false;  ///< Reading or writing it needs an authenticated link.
    };

    uint16_t               mtu             = ATT_MTU_DEFAULT;
    uint16_t               server_mtu      = ATT_MTU_DEFAULT;  ///< What it answers an Exchange MTU with.
    bool                   encrypted       = false;            ///< Whether the link is, for authenticated attributes.
    bool                   not_long        = false;  ///< Answers Read Blob at a value's end with Attribute Not Long.
    bool                   corrupt_prepare = false;  ///< Echoes Prepare Write Requests wrongly.
    std::vector<Attribute> attributes;
    std::vector<bytes>     log;  ///< The requests received.

    struct Prepared
    {
        uint16_t handle, offset;
        bytes    value;
    };

    std::vector<Prepared> queue;

    uint16_t next() const { return (uint16_t)(attributes.size() + 1); }

    uint16_t add(uint16_t type16, bytes value)
    {
        attributes.push_back({next(), att_uuid16(type16), std::move(value)});
        return attributes.back().handle;
    }

    uint16_t service(uint16_t uuid16)
    { return add(GATT_UUID_PRIMARY_SERVICE, {(uint8_t)uuid16, (uint8_t)(uuid16 >> 8)}); }

    uint16_t service128(const att_uuid &uuid)
    { return add(GATT_UUID_PRIMARY_SERVICE, bytes(uuid.bytes, uuid.bytes + 16)); }

    /// A characteristic's declaration and value: the value's handle.
    uint16_t characteristic(uint16_t uuid16, uint8_t properties, bytes value)
    {
        uint16_t value_handle = (uint16_t)(next() + 1);

        add(GATT_UUID_CHARACTERISTIC,
            {properties, (uint8_t)value_handle, (uint8_t)(value_handle >> 8), (uint8_t)uuid16, (uint8_t)(uuid16 >> 8)});
        return add(uuid16, std::move(value));
    }

    uint16_t characteristic128(const att_uuid &uuid, uint8_t properties, bytes value)
    {
        uint16_t value_handle = (uint16_t)(next() + 1);
        bytes    declaration  = {properties, (uint8_t)value_handle, (uint8_t)(value_handle >> 8)};

        declaration.insert(declaration.end(), uuid.bytes, uuid.bytes + 16);
        add(GATT_UUID_CHARACTERISTIC, declaration);
        attributes.push_back({next(), uuid, std::move(value)});
        return attributes.back().handle;
    }

    Attribute *find(uint16_t handle)
    { return handle && handle <= attributes.size() ? &attributes[handle - 1] : nullptr; }

    /// The end of the service whose declaration is at @p handle.
    uint16_t service_end(uint16_t handle) const
    {
        for(size_t i = handle; i < attributes.size(); i++)
            if(att_uuid_is(&attributes[i].type, GATT_UUID_PRIMARY_SERVICE) ||
               att_uuid_is(&attributes[i].type, GATT_UUID_SECONDARY_SERVICE))
                return (uint16_t)i;

        return 0xFFFF;
    }

    /// Answers a PDU: the response, empty for a command or a confirmation.
    bytes receive(const uint8_t *pdu, size_t length)
    {
        att_pdu p;
        uint8_t out[ATT_MTU_MAX];

        log.emplace_back(pdu, pdu + length);

        if(!att_parse(pdu, length, &p)) return error(length ? pdu[0] : 0, 0, ATT_ERROR_INVALID_PDU);

        switch(p.opcode)
        {
            case ATT_EXCHANGE_MTU_REQ:
                mtu = std::max<uint16_t>(ATT_MTU_DEFAULT, std::min(p.mtu, server_mtu));
                return make(out, att_exchange_mtu(out, ATT_EXCHANGE_MTU_RSP, server_mtu));
            case ATT_READ_BY_GROUP_TYPE_REQ:
                return groups(p, out);
            case ATT_FIND_BY_TYPE_VALUE_REQ:
                return by_value(p, out);
            case ATT_READ_BY_TYPE_REQ:
                return by_type(p, out);
            case ATT_FIND_INFORMATION_REQ:
                return information(p, out);
            case ATT_READ_REQ:
            case ATT_READ_BLOB_REQ:
                return read(p, out);
            case ATT_WRITE_REQ:
            case ATT_WRITE_CMD:
            {
                Attribute *a = find(p.handle);

                if(!a) return p.opcode == ATT_WRITE_CMD ? bytes() : error(p.opcode, p.handle, ATT_ERROR_INVALID_HANDLE);
                if(a->authenticated && !encrypted)
                    return p.opcode == ATT_WRITE_CMD ? bytes()
                                                     : error(p.opcode, p.handle, ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

                a->value.assign(p.value, p.value + p.value_length);
                return p.opcode == ATT_WRITE_CMD ? bytes() : make(out, att_opcode_only(out, ATT_WRITE_RSP));
            }
            case ATT_PREPARE_WRITE_REQ:
            {
                if(!find(p.handle)) return error(p.opcode, p.handle, ATT_ERROR_INVALID_HANDLE);

                queue.push_back({p.handle, p.offset, bytes(p.value, p.value + p.value_length)});

                bytes echo(p.value, p.value + p.value_length);

                if(corrupt_prepare && !echo.empty()) echo[0] ^= 0xFF;

                return make(out, att_prepare_write(out, mtu, ATT_PREPARE_WRITE_RSP, p.handle, p.offset, echo.data(),
                                                   echo.size()));
            }
            case ATT_EXECUTE_WRITE_REQ:
                if(p.format == ATT_EXECUTE_WRITE)
                    for(const Prepared &w : queue)
                    {
                        Attribute *a = find(w.handle);

                        if(a->value.size() < w.offset + w.value.size()) a->value.resize(w.offset + w.value.size());

                        std::copy(w.value.begin(), w.value.end(), a->value.begin() + w.offset);
                    }
                queue.clear();
                return make(out, att_opcode_only(out, ATT_EXECUTE_WRITE_RSP));
            case ATT_HANDLE_VALUE_CFM:
                return {};
            default:
                return error(p.opcode, 0, ATT_ERROR_REQUEST_NOT_SUPPORTED);
        }
    }

    bytes notify(uint8_t opcode, uint16_t handle, const bytes &value)
    {
        uint8_t out[ATT_MTU_MAX];

        return make(out, att_value(out, mtu, opcode, handle, value.data(), value.size()));
    }

private:
    static bytes make(const uint8_t *out, size_t n) { return bytes(out, out + n); }

    static bytes error(uint8_t request, uint16_t handle, uint8_t code)
    {
        uint8_t out[5];

        return make(out, att_error_rsp(out, request, handle, code));
    }

    bool bad_range(const att_pdu &p) const { return p.start == 0 || p.start > p.end; }

    bytes groups(const att_pdu &p, uint8_t *out)
    {
        if(bad_range(p)) return error(p.opcode, p.start, ATT_ERROR_INVALID_HANDLE);

        size_t n = 0;

        for(const Attribute &a : attributes)
        {
            if(a.handle < p.start || a.handle > p.end || !att_uuid_equal(&a.type, &p.uuid)) continue;

            if(!n) n = att_list_start(out, ATT_READ_BY_GROUP_TYPE_RSP, (uint8_t)(4 + a.value.size()));

            att_entry e = {a.handle, service_end(a.handle), {}, a.value.data(), a.value.size()};
            size_t    m = att_list_add(out, n, mtu, &e);

            if(!m) break;

            n = m;
        }

        return n ? make(out, n) : error(p.opcode, p.start, ATT_ERROR_ATTRIBUTE_NOT_FOUND);
    }

    bytes by_value(const att_pdu &p, uint8_t *out)
    {
        size_t n = 0;

        for(const Attribute &a : attributes)
        {
            if(a.handle < p.start || a.handle > p.end || !att_uuid_is(&a.type, p.type16)) continue;
            if(a.value != bytes(p.value, p.value + p.value_length)) continue;

            if(!n) n = att_list_start(out, ATT_FIND_BY_TYPE_VALUE_RSP, 0);

            att_entry e = {a.handle, service_end(a.handle), {}, nullptr, 0};
            size_t    m = att_list_add(out, n, mtu, &e);

            if(!m) break;

            n = m;
        }

        return n ? make(out, n) : error(p.opcode, p.start, ATT_ERROR_ATTRIBUTE_NOT_FOUND);
    }

    bytes by_type(const att_pdu &p, uint8_t *out)
    {
        if(bad_range(p)) return error(p.opcode, p.start, ATT_ERROR_INVALID_HANDLE);

        size_t n = 0;

        for(const Attribute &a : attributes)
        {
            if(a.handle < p.start || a.handle > p.end || !att_uuid_equal(&a.type, &p.uuid)) continue;

            if(a.authenticated && !encrypted)
                return n ? make(out, n) : error(p.opcode, a.handle, ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

            size_t length = std::min<size_t>(a.value.size(), std::min<size_t>(253, mtu - 4u));

            if(!n) n = att_list_start(out, ATT_READ_BY_TYPE_RSP, (uint8_t)(2 + length));

            att_entry e = {a.handle, 0, {}, a.value.data(), length};
            size_t    m = att_list_add(out, n, mtu, &e);

            if(!m) break;

            n = m;
        }

        return n ? make(out, n) : error(p.opcode, p.start, ATT_ERROR_ATTRIBUTE_NOT_FOUND);
    }

    bytes information(const att_pdu &p, uint8_t *out)
    {
        if(bad_range(p)) return error(p.opcode, p.start, ATT_ERROR_INVALID_HANDLE);

        size_t n = 0;

        for(const Attribute &a : attributes)
        {
            if(a.handle < p.start || a.handle > p.end) continue;

            uint16_t short_uuid;
            uint8_t  format = att_uuid_short(&a.type, &short_uuid) ? ATT_FORMAT_UUID16 : ATT_FORMAT_UUID128;

            if(!n)
                n = att_list_start(out, ATT_FIND_INFORMATION_RSP, format);
            else if(out[1] != format)
                break;

            att_entry e = {a.handle, 0, a.type, nullptr, 0};
            size_t    m = att_list_add(out, n, mtu, &e);

            if(!m) break;

            n = m;
        }

        return n ? make(out, n) : error(p.opcode, p.start, ATT_ERROR_ATTRIBUTE_NOT_FOUND);
    }

    bytes read(const att_pdu &p, uint8_t *out)
    {
        Attribute *a = find(p.handle);

        if(!a) return error(p.opcode, p.handle, ATT_ERROR_INVALID_HANDLE);
        if(!a->readable) return error(p.opcode, p.handle, ATT_ERROR_READ_NOT_PERMITTED);
        if(a->authenticated && !encrypted) return error(p.opcode, p.handle, ATT_ERROR_INSUFFICIENT_AUTHENTICATION);

        if(p.opcode == ATT_READ_REQ)
            return make(out, att_value(out, mtu, ATT_READ_RSP, 0, a->value.data(), a->value.size()));

        if(p.offset > a->value.size()) return error(p.opcode, p.handle, ATT_ERROR_INVALID_OFFSET);
        if(not_long && p.offset == a->value.size()) return error(p.opcode, p.handle, ATT_ERROR_ATTRIBUTE_NOT_LONG);

        return make(out,
                    att_value(out, mtu, ATT_READ_BLOB_RSP, 0, a->value.data() + p.offset, a->value.size() - p.offset));
    }
};
}  // namespace test

#endif  // DOS64_TESTS_BLUETOOTH_GATT_SERVER_H
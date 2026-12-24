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
 * @file fake_transport.h
 * @brief A connection for the tests of ONC RPC: what the client sends is kept, and what it receives is given before.
 */

#ifndef DOS64_TESTS_NFS_FAKE_TRANSPORT_H
#define DOS64_TESTS_NFS_FAKE_TRANSPORT_H

#include <cstring>
#include <vector>

#include "oncrpc.h"

struct FakeTransport
{
    std::vector<uint8_t> sent;      ///< Every byte the client sent.
    std::vector<uint8_t> incoming;  ///< What the server answers, read in order.
    size_t               read = 0;
    oncrpc_transport     transport{Send, Receive, this};

    void Give(const uint8_t *data, size_t length) { incoming.insert(incoming.end(), data, data + length); }

    template <size_t N>
    void Give(const uint8_t (&data)[N])
    { Give(data, N); }

    /** A record of one fragment holding @p words, as XDR's 32-bit items. */
    void GiveRecord(const std::vector<uint32_t> &words)
    {
        std::vector<uint8_t> bytes;

        Put(bytes, ONCRPC_LAST_FRAGMENT | (uint32_t)(words.size() * 4));

        for(uint32_t word : words) Put(bytes, word);

        Give(bytes.data(), bytes.size());
    }

    static void Put(std::vector<uint8_t> &bytes, uint32_t word)
    {
        for(int shift = 24; shift >= 0; shift -= 8) bytes.push_back((uint8_t)(word >> shift));
    }

    static bool Send(void *context, const void *data, size_t length)
    {
        auto *self = static_cast<FakeTransport *>(context);
        auto *from = static_cast<const uint8_t *>(data);

        self->sent.insert(self->sent.end(), from, from + length);
        return true;
    }

    static bool Receive(void *context, void *data, size_t length)
    {
        auto *self = static_cast<FakeTransport *>(context);

        if(self->incoming.size() - self->read < length) return false;

        std::memcpy(data, self->incoming.data() + self->read, length);
        self->read += length;
        return true;
    }
};

#endif  // DOS64_TESTS_NFS_FAKE_TRANSPORT_H
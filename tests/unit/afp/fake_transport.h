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
 * @brief A connection for the tests of DSI and AFP: what the client sends is kept, and what it receives is given
 * before, as a recorded server's stream.
 */

#ifndef DOS64_TESTS_AFP_FAKE_TRANSPORT_H
#define DOS64_TESTS_AFP_FAKE_TRANSPORT_H

#include <cstring>
#include <vector>

#include "dsi.h"

struct FakeTransport
{
    std::vector<uint8_t> sent;      ///< Every byte the client sent.
    std::vector<size_t>  sends;     ///< The length of each send.
    std::vector<uint8_t> incoming;  ///< What the server answers, read in order.
    size_t               read = 0;
    dsi_transport        transport{Send, Receive, this};

    void Give(const uint8_t *data, size_t length) { incoming.insert(incoming.end(), data, data + length); }

    template <size_t N>
    void Give(const uint8_t (&data)[N])
    { Give(data, N); }

    /** A DSI message: its header, then @p data. */
    void GiveMessage(uint8_t flags, uint8_t command, uint16_t id, uint32_t code, const std::vector<uint8_t> &data)
    {
        uint8_t header[DSI_HEADER_SIZE];

        dsi_put_header(header, flags, command, id, code, (uint32_t)data.size());
        Give(header, sizeof(header));
        Give(data.data(), data.size());
    }

    static bool Send(void *context, const void *data, size_t length)
    {
        auto *self = static_cast<FakeTransport *>(context);
        auto *from = static_cast<const uint8_t *>(data);

        self->sent.insert(self->sent.end(), from, from + length);
        self->sends.push_back(length);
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

#endif  // DOS64_TESTS_AFP_FAKE_TRANSPORT_H
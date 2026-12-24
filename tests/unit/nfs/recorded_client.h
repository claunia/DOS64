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
 * @file recorded_client.h
 * @brief A client for the tests of NFS.IFS's protocols on recorded exchanges: each call is checked against the bytes
 * recorded for it, and given the server's reply.
 */

#ifndef DOS64_TESTS_NFS_RECORDED_CLIENT_H
#define DOS64_TESTS_NFS_RECORDED_CLIENT_H

#include <memory>

#include "fake_transport.h"

/** AUTH_SYS as the recordings sent it: stamp 0x12345678, machine "dos64", user and group @p id, and groups. */
inline oncrpc_cred RecordedCred(uint32_t id)
{
    static const uint32_t groups[] = {27, 100};
    oncrpc_cred           cred;

    oncrpc_cred_sys(&cred, 0x12345678, "dos64", id, id, id ? groups : nullptr, id ? 2 : 0);
    return cred;
}

struct RecordedClient
{
    FakeTransport              fake;
    std::unique_ptr<uint8_t[]> send{new uint8_t[70000]}, receive{new uint8_t[70000]};
    oncrpc_client              client;
    std::vector<uint8_t>       expected;

    explicit RecordedClient(uint32_t id = 0)
    {
        oncrpc_cred cred = RecordedCred(id);

        oncrpc_init(&client, &fake.transport, &cred, send.get(), 70000, receive.get(), 70000, 0);
    }

    /** The next call must be @p call, its transaction id taken from it, and @p reply its answer. */
    template <size_t C, size_t R>
    oncrpc_client *Play(const uint8_t (&call)[C], const uint8_t (&reply)[R])
    {
        expected.assign(call, call + C);
        fake.sent.clear();
        fake.incoming.assign(reply, reply + R);
        fake.read  = 0;
        client.xid = (uint32_t)call[4] << 24 | (uint32_t)call[5] << 16 | (uint32_t)call[6] << 8 | call[7];
        return &client;
    }

    /** The call went out byte for byte as recorded, and the whole reply was read. */
    bool AsRecorded() const { return fake.sent == expected && fake.read == fake.incoming.size(); }
};

#endif  // DOS64_TESTS_NFS_RECORDED_CLIENT_H
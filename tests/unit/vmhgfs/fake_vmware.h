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
 * @file fake_vmware.h
 * @brief A fake VMware virtual machine for VMHGFS.IFS's tests: the backdoor's port, its guest RPC channels, and an
 * HGFS server of shared folders held in memory.
 *
 * The port answers the three instructions guestrpc_port gives: GETVERSION, MESSAGE's steps four bytes at a time, and
 * the high-bandwidth port's REP OUTSB and REP INSB when @c high_bandwidth. A test may make the next payload step
 * report a checkpoint, refuse cookies, or close every channel, as a suspended machine does. The guest RPCs are "f "
 * and an HGFS packet, answered "1 " and the reply, or "0 " and why when the shared folders are off.
 *
 * The HGFS server speaks version 3's operations under version 4's header in a session, or under the older header,
 * and refuses CREATE_SESSION_V4 when @c sessions is false. Its folders are a map of paths, components joined by '/',
 * the first a share's name; times are Windows'.
 */

#ifndef DOS64_TESTS_FAKE_VMWARE_H
#define DOS64_TESTS_FAKE_VMWARE_H

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include "guestrpc.h"
#include "hgfs.h"
}

class FakeVmware
{
public:
    struct Node
    {
        bool        directory = false;
        std::string data;
        uint64_t    flags   = 0;  ///< HGFS_ATTR_*.
        uint8_t     owner   = 6;  ///< Owner's permissions.
        uint8_t     group   = 4;
        uint8_t     other   = 4;
        uint64_t    created = 0, accessed = 0, written = 0;
        bool        unix_perms = true;  ///< The host gives permissions, as a Unix host does.
    };

    std::map<std::string, Node> nodes;  ///< By path: "share", "share/dir/file".

    bool high_bandwidth = true;
    bool sessions       = true;
    bool cookies        = true;
    bool enabled        = true;  ///< The shared folders are on.
    int  checkpoint     = 0;     ///< The payload steps until one reports a checkpoint; 0 for none.

    // What the guest did.
    std::vector<uint32_t> ops;  ///< Every HGFS op received.
    size_t                largest_request = 0, largest_reply = 0;
    int                   opened_channels = 0, closed_channels = 0;
    int                   sessions_made = 0, sessions_destroyed = 0;
    int                   bad_cookies = 0;

    static constexpr uint64_t Time = 133800000000000000ull;  ///< 2025-01-01 or so, in Windows' units.

    FakeVmware()
    {
        port.in      = In;
        port.hb_out  = HbOut;
        port.hb_in   = HbIn;
        port.context = this;
    }

    const guestrpc_port *Port() const { return &port; }

    /** Adds a share or a directory. */
    void Dir(const std::string &path, uint64_t flags = 0)
    {
        Node n;

        n.directory = true;
        n.flags     = flags;
        n.created = n.accessed = n.written = Time;
        nodes[path]                        = n;
    }

    /** Adds a file. */
    Node &File(const std::string &path, const std::string &data, uint64_t flags = 0)
    {
        Node n;

        n.data    = data;
        n.flags   = flags;
        n.created = n.accessed = n.written = Time + 10000000;
        return nodes[path]                 = n;
    }

    bool Has(const std::string &path) const { return nodes.count(path) != 0; }

    /** Closes every channel and forgets the sessions and handles, as when the machine was suspended. */
    void Suspend()
    {
        channels.clear();
        handles.clear();
        searches.clear();
        session_ids.clear();
    }

    size_t OpenHandles() const { return handles.size(); }

    size_t Count(uint32_t op) const
    {
        size_t n = 0;

        for(uint32_t o : ops) n += o == op;

        return n;
    }

private:
    struct Channel
    {
        uint32_t             cookie_high, cookie_low;
        std::vector<uint8_t> request, reply;
        size_t               expected = 0, sent = 0;
        bool                 has_reply = false;
    };

    struct Handle
    {
        std::string path;
        uint32_t    mode;
    };

    guestrpc_port                                port;
    std::map<uint16_t, Channel>                  channels;
    uint16_t                                     next_channel = 1;
    std::map<uint32_t, Handle>                   handles;
    std::map<uint32_t, std::vector<std::string>> searches;
    std::vector<uint64_t>                        session_ids;
    uint32_t                                     next_handle  = 100;
    uint64_t                                     next_session = 0x5E55105000000001ull;

    static void In(void *context, guestrpc_regs *r) { static_cast<FakeVmware *>(context)->Step(r); }

    static void HbOut(void *context, guestrpc_regs *r) { static_cast<FakeVmware *>(context)->HighOut(r); }

    static void HbIn(void *context, guestrpc_regs *r) { static_cast<FakeVmware *>(context)->HighIn(r); }

    void Status(guestrpc_regs *r, uint16_t status) { r->cx = (uint64_t)status << 16 | (r->cx & 0xFFFF); }

    Channel *Find(guestrpc_regs *r, uint16_t id, uint32_t high, uint32_t low)
    {
        auto c = channels.find(id);

        if(c == channels.end()) return nullptr;

        if(c->second.cookie_high != high || c->second.cookie_low != low)
        {
            bad_cookies++;
            return nullptr;
        }

        (void)r;
        return &c->second;
    }

    void Step(guestrpc_regs *r)
    {
        if((uint32_t)r->ax != GUESTRPC_MAGIC || (uint16_t)r->dx != GUESTRPC_PORT)
        {
            r->ax = 0xFFFFFFFF;
            return;
        }

        uint16_t command = (uint16_t)r->cx, type = (uint16_t)(r->cx >> 16);

        if(command == GUESTRPC_CMD_VER)
        {
            r->ax = 6;
            r->bx = GUESTRPC_MAGIC;
            r->cx = 4;
            return;
        }

        if(command != GUESTRPC_CMD_MSG) return;

        uint16_t id = (uint16_t)(r->dx >> 16);

        if(type == GUESTRPC_OPEN)
        {
            bool want = r->bx & GUESTRPC_COOKIE;

            if(((uint32_t)r->bx & ~GUESTRPC_COOKIE) != GUESTRPC_RPCI || (want && !cookies))
            {
                Status(r, 0);
                return;
            }

            Channel c;

            c.cookie_high          = want ? 0xC0FFEE00u + next_channel : 0;
            c.cookie_low           = want ? 0x0BADF00Du : 0;
            channels[next_channel] = c;
            r->dx                  = (uint64_t)next_channel << 16;
            r->si                  = c.cookie_high;
            r->di                  = c.cookie_low;
            next_channel++;
            opened_channels++;
            Status(r, GUESTRPC_SUCCESS);
            return;
        }

        Channel *c = Find(r, id, (uint32_t)r->si, (uint32_t)r->di);

        if(!c)
        {
            Status(r, 0);
            return;
        }

        uint16_t hb = high_bandwidth ? GUESTRPC_HB : 0;

        switch(type)
        {
            case GUESTRPC_SENDSIZE:
                c->request.clear();
                c->expected = (uint32_t)r->bx;
                Status(r, GUESTRPC_SUCCESS | hb);

                if(!c->expected) Process(*c);

                return;
            case GUESTRPC_SENDPAYLOAD:
            {
                if(checkpoint && --checkpoint == 0)
                {
                    Status(r, GUESTRPC_CPT);
                    return;
                }

                for(int i = 0; i < 4 && c->request.size() < c->expected; i++)
                    c->request.push_back((uint8_t)(r->bx >> (8 * i)));

                Status(r, GUESTRPC_SUCCESS);

                if(c->request.size() == c->expected) Process(*c);

                return;
            }
            case GUESTRPC_RECVSIZE:
                if(!c->has_reply)
                {
                    Status(r, GUESTRPC_SUCCESS);
                    return;
                }

                c->sent = 0;
                r->bx   = c->reply.size();
                r->dx   = (uint64_t)GUESTRPC_SENDSIZE << 16;
                Status(r, GUESTRPC_SUCCESS | GUESTRPC_DORECV | hb);
                return;
            case GUESTRPC_RECVPAYLOAD:
            {
                if((uint32_t)r->bx != GUESTRPC_SUCCESS)
                {
                    c->has_reply = false;
                    Status(r, GUESTRPC_SUCCESS);
                    return;
                }

                uint32_t piece = 0;

                for(int i = 0; i < 4 && c->sent < c->reply.size(); i++)
                    piece |= (uint32_t)c->reply[c->sent++] << (8 * i);

                r->bx = piece;
                r->dx = (uint64_t)GUESTRPC_SENDPAYLOAD << 16;
                Status(r, GUESTRPC_SUCCESS);
                return;
            }
            case GUESTRPC_RECVSTATUS:
                c->has_reply = false;
                Status(r, GUESTRPC_SUCCESS);
                return;
            case GUESTRPC_CLOSE:
                channels.erase(id);
                closed_channels++;
                Status(r, GUESTRPC_SUCCESS);
                return;
            default:
                Status(r, 0);
        }
    }

    void HighOut(guestrpc_regs *r)
    {
        Channel *c = (uint16_t)r->dx == GUESTRPC_HB_PORT
                         ? Find(r, (uint16_t)(r->dx >> 16), (uint32_t)r->bp, (uint32_t)r->di)
                         : nullptr;

        if(!c || r->cx != c->expected)
        {
            r->bx = 0;
            return;
        }

        const uint8_t *bytes = reinterpret_cast<const uint8_t *>((uintptr_t)r->si);

        c->request.assign(bytes, bytes + r->cx);
        Process(*c);
        r->bx = (uint64_t)GUESTRPC_SUCCESS << 16;
    }

    void HighIn(guestrpc_regs *r)
    {
        Channel *c = (uint16_t)r->dx == GUESTRPC_HB_PORT
                         ? Find(r, (uint16_t)(r->dx >> 16), (uint32_t)r->si, (uint32_t)r->bp)
                         : nullptr;

        if(!c || !c->has_reply || r->cx != c->reply.size())
        {
            r->bx = 0;
            return;
        }

        std::memcpy(reinterpret_cast<void *>((uintptr_t)r->di), c->reply.data(), c->reply.size());
        r->bx = (uint64_t)GUESTRPC_SUCCESS << 16;
    }

    // The guest RPCs.

    void Process(Channel &c)
    {
        largest_request = std::max(largest_request, c.request.size());

        std::string reply;

        if(c.request.size() >= 2 && c.request[0] == 'f' && c.request[1] == ' ')
        {
            if(!enabled)
                reply = "0 Permission denied";
            else
            {
                std::vector<uint8_t> packet(c.request.begin() + 2, c.request.end()), out;

                Hgfs(packet, out);
                reply = "1 " + std::string(out.begin(), out.end());
            }
        }
        else
            reply = "0 Unknown command";

        largest_reply = std::max(largest_reply, reply.size());
        c.reply.assign(reply.begin(), reply.end());
        c.has_reply = true;
    }

    // HGFS.

    static uint32_t U32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

    static uint64_t U64(const uint8_t *p) { return U32(p) | (uint64_t)U32(p + 4) << 32; }

    static void Put32(std::vector<uint8_t> &o, uint32_t v)
    {
        for(int i = 0; i < 4; i++) o.push_back((uint8_t)(v >> (8 * i)));
    }

    static void Put64(std::vector<uint8_t> &o, uint64_t v)
    {
        Put32(o, (uint32_t)v);
        Put32(o, (uint32_t)(v >> 32));
    }

    /** A version 3 name at @p p: the path with '/' between its components, or the handle's. */
    std::string Name(const uint8_t *p, size_t *size, bool *by_handle = nullptr, uint32_t *handle = nullptr)
    {
        uint32_t length = U32(p), flags = U32(p + 4);

        *size = 16 + length + 1;

        if(by_handle) *by_handle = flags & HGFS_FILE_NAME_USE_FILE_DESC;

        if(handle) *handle = U32(p + 12);

        std::string name(reinterpret_cast<const char *>(p + 16), length);

        for(char &ch : name)
            if(ch == '\0') ch = '/';

        return name;
    }

    void Attr(std::vector<uint8_t> &o, const Node &n)
    {
        uint64_t mask  = HGFS_ATTR_VALID_TYPE | HGFS_ATTR_VALID_SIZE | HGFS_ATTR_VALID_CREATE_TIME |
                         HGFS_ATTR_VALID_ACCESS_TIME | HGFS_ATTR_VALID_WRITE_TIME | HGFS_ATTR_VALID_FLAGS;
        uint64_t flags = n.flags;

        if(n.unix_perms)
        {
            mask |= HGFS_ATTR_VALID_OWNER_PERMS | HGFS_ATTR_VALID_GROUP_PERMS | HGFS_ATTR_VALID_OTHER_PERMS;

            // As VMware's server does: no write permission at all is read-only.
            if(!((n.owner | n.group | n.other) & HGFS_PERM_WRITE)) flags |= HGFS_ATTR_READONLY;
        }

        Put64(o, mask);
        Put32(o, n.directory ? HGFS_FILE_TYPE_DIRECTORY : HGFS_FILE_TYPE_REGULAR);
        Put64(o, n.data.size());
        Put64(o, n.created);
        Put64(o, n.accessed);
        Put64(o, n.written);
        Put64(o, n.written);
        o.push_back(0);
        o.push_back(n.owner);
        o.push_back(n.group);
        o.push_back(n.other);
        Put64(o, flags);
        Put64(o, n.data.size());
        Put32(o, 1000);
        Put32(o, 1000);
        Put64(o, 0);
        Put32(o, 0);
        Put32(o, 0);
        Put64(o, 0);
    }

    static std::string Parent(const std::string &path)
    {
        size_t cut = path.rfind('/');

        return cut == std::string::npos ? "" : path.substr(0, cut);
    }

    static std::string Leaf(const std::string &path)
    {
        size_t cut = path.rfind('/');

        return cut == std::string::npos ? path : path.substr(cut + 1);
    }

    bool IsDir(const std::string &path) const
    { return path.empty() || (nodes.count(path) && nodes.at(path).directory); }

    std::vector<std::string> Children(const std::string &path) const
    {
        std::vector<std::string> out;

        for(const auto &[p, n] : nodes)
            if(Parent(p) == path && p != path) out.push_back(Leaf(p));

        return out;
    }

    void Hgfs(const std::vector<uint8_t> &in, std::vector<uint8_t> &out)
    {
        // A request too short for a header, as the probe of whether the folders are on, gets no packet.
        if(in.size() < HGFS_HEADER_V1)
        {
            out.clear();
            return;
        }

        bool     v4 = U32(in.data() + 4) == HGFS_OP_NEW_HEADER;
        size_t   header;
        uint32_t id, op;
        uint64_t session = 0;

        if(v4)
        {
            if(in.size() < HGFS_HEADER_V4 || !sessions)
                return Reply(out, false, 0, 0, HGFS_STATUS_PROTOCOL_ERROR, 0, {});

            header  = U32(in.data() + 12);
            id      = U32(in.data() + 16);
            op      = U32(in.data() + 20);
            session = U64(in.data() + 36);

            EXPECT_EQ(U32(in.data() + 8), in.size());
            EXPECT_EQ(U32(in.data() + 28), 1u);  // A request.
        }
        else
        {
            header = HGFS_HEADER_V1;
            id     = U32(in.data());
            op     = U32(in.data() + 4);
        }

        ops.push_back(op);

        const uint8_t       *p = in.data() + header;
        std::vector<uint8_t> r;
        uint32_t             status = HGFS_STATUS_SUCCESS;

        if(op != HGFS_OP_CREATE_SESSION_V4 && v4 &&
           std::find(session_ids.begin(), session_ids.end(), session) == session_ids.end())
            return Reply(out, v4, id, op, HGFS_STATUS_STALE_SESSION, session, {});

        size_t size;

        switch(op)
        {
            case HGFS_OP_CREATE_SESSION_V4:
            {
                if(!sessions) return Reply(out, false, 0, 0, HGFS_STATUS_PROTOCOL_ERROR, 0, {});

                session = next_session++;
                session_ids.push_back(session);
                sessions_made++;
                Put64(r, session);
                Put32(r, 0);
                Put32(r, std::min<uint32_t>(U32(p + 4), HGFS_LARGE_MAX));
                Put32(r, 0);
                Put32(r, HGFS_SESSION_MAXPACKETSIZE_VALID);
                Put32(r, 0);
                break;
            }
            case HGFS_OP_DESTROY_SESSION_V4:
                session_ids.erase(std::find(session_ids.begin(), session_ids.end(), session));
                sessions_destroyed++;
                Put64(r, 0);
                break;
            case HGFS_OP_OPEN_V3:
            {
                uint32_t    mode = U32(p + 8), flags = U32(p + 12);
                uint8_t     owner = p[17];
                uint64_t    attr  = U64(p + 20);
                std::string path  = Name(p + 64, &size);
                bool        there = nodes.count(path) != 0;

                if(path.find('/') == std::string::npos)
                    status = HGFS_STATUS_ACCESS_DENIED;
                else if(there && nodes[path].directory)
                    status = HGFS_STATUS_ACCESS_DENIED;
                else if(!there && (flags == HGFS_OPEN || flags == HGFS_OPEN_EMPTY))
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                else if(there && flags == HGFS_OPEN_CREATE_SAFE)
                    status = HGFS_STATUS_FILE_EXISTS;
                else if(!IsDir(Parent(path)))
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                else if(there && mode != HGFS_OPEN_MODE_READ_ONLY && !(nodes[path].owner & HGFS_PERM_WRITE))
                    status = HGFS_STATUS_ACCESS_DENIED;
                else
                {
                    if(!there)
                    {
                        Node &n = File(path, "", attr & ~HGFS_ATTR_READONLY);

                        n.created = n.accessed = n.written = Time + 20000000;

                        if(U64(p) & HGFS_OPEN_VALID_OWNER_PERMS) n.owner = owner;
                    }
                    else if(flags == HGFS_OPEN_EMPTY || flags == HGFS_OPEN_CREATE_EMPTY)
                        nodes[path].data.clear();

                    uint32_t h = next_handle++;

                    handles[h] = Handle{path, mode};
                    Put32(r, h);
                    Put32(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                }

                break;
            }
            case HGFS_OP_READ_V3:
            {
                uint32_t h = U32(p), want = U32(p + 12);
                uint64_t offset = U64(p + 4);

                if(!handles.count(h))
                {
                    status = HGFS_STATUS_INVALID_HANDLE;
                    break;
                }

                EXPECT_LE(want, HGFS_LARGE_MAX - 2048u);

                const std::string &data = nodes[handles[h].path].data;
                uint32_t got = offset >= data.size() ? 0 : (uint32_t)std::min<uint64_t>(want, data.size() - offset);

                Put32(r, got);
                Put64(r, 0);
                r.insert(r.end(), data.begin() + (ptrdiff_t)(got ? offset : 0),
                         data.begin() + (ptrdiff_t)(got ? offset + got : 0));
                break;
            }
            case HGFS_OP_WRITE_V3:
            {
                uint32_t h = U32(p), want = U32(p + 13);
                uint64_t offset = U64(p + 5);

                if(!handles.count(h) || handles[h].mode == HGFS_OPEN_MODE_READ_ONLY)
                {
                    status = handles.count(h) ? HGFS_STATUS_ACCESS_DENIED : HGFS_STATUS_INVALID_HANDLE;
                    break;
                }

                std::string &data = nodes[handles[h].path].data;

                if(data.size() < offset + want) data.resize(offset + want);

                std::memcpy(&data[offset], p + 25, want);
                nodes[handles[h].path].written = Time + 30000000;
                Put32(r, want);
                Put64(r, 0);
                break;
            }
            case HGFS_OP_CLOSE_V3:
                if(!handles.erase(U32(p))) status = HGFS_STATUS_INVALID_HANDLE;

                Put64(r, 0);
                break;
            case HGFS_OP_SEARCH_OPEN_V3:
            {
                std::string path = Name(p + 8, &size);

                if(!IsDir(path))
                {
                    status = nodes.count(path) ? HGFS_STATUS_NOT_DIRECTORY : HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                    break;
                }

                std::vector<std::string> names    = {".", ".."};
                std::vector<std::string> children = Children(path);

                names.insert(names.end(), children.begin(), children.end());

                uint32_t h    = next_handle++;
                searches[h]   = names;
                search_dir[h] = path;
                Put32(r, h);
                Put64(r, 0);
                break;
            }
            case HGFS_OP_SEARCH_READ_V3:
            {
                uint32_t h = U32(p), index = U32(p + 4);

                if(!searches.count(h))
                {
                    status = HGFS_STATUS_INVALID_HANDLE;
                    break;
                }

                const std::vector<std::string> &names = searches[h];

                Put64(r, index < names.size() ? 1 : 0);
                Put64(r, 0);
                Put32(r, 0);  // nextEntry

                if(index < names.size())
                {
                    std::string full = names[index] == "." || names[index] == ".."
                                           ? search_dir[h]
                                           : (search_dir[h].empty() ? "" : search_dir[h] + "/") + names[index];
                    Node        dir;

                    dir.directory = true;
                    Attr(r, full.empty() || names[index][0] == '.' && names[index].size() <= 2 ? dir : nodes[full]);
                    Put32(r, (uint32_t)names[index].size());
                    Put32(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                    r.insert(r.end(), names[index].begin(), names[index].end());
                    r.push_back(0);
                }
                else
                {
                    Node none;

                    Attr(r, none);
                    Put32(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                    r.push_back(0);
                }

                break;
            }
            case HGFS_OP_SEARCH_CLOSE_V3:
                if(!searches.erase(U32(p))) status = HGFS_STATUS_INVALID_HANDLE;

                Put64(r, 0);
                break;
            case HGFS_OP_GETATTR_V3:
            {
                std::string path = Name(p + 16, &size);

                if(path.empty() || nodes.count(path))
                {
                    Node root;

                    root.directory = true;
                    Attr(r, path.empty() ? root : nodes[path]);
                    Put64(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                    Put32(r, 0);
                    r.push_back(0);
                }
                else
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;

                break;
            }
            case HGFS_OP_SETATTR_V3:
            {
                uint64_t       hints = U64(p);
                const uint8_t *a     = p + 8;
                bool           by_handle;
                uint32_t       h;
                std::string    path = Name(p + 8 + 104 + 8, &size, &by_handle, &h);

                EXPECT_EQ(by_handle, (hints & HGFS_ATTR_HINT_USE_FILE_DESC) != 0);

                if(by_handle)
                {
                    if(!handles.count(h))
                    {
                        status = HGFS_STATUS_INVALID_HANDLE;
                        break;
                    }

                    path = handles[h].path;
                }

                if(!nodes.count(path))
                {
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                    break;
                }

                Node    &n    = nodes[path];
                uint64_t mask = U64(a);

                if(mask & HGFS_ATTR_VALID_SIZE) n.data.resize(U64(a + 12));

                if(mask & HGFS_ATTR_VALID_CREATE_TIME) n.created = U64(a + 20);

                if(mask & HGFS_ATTR_VALID_ACCESS_TIME) n.accessed = U64(a + 28);

                if(mask & HGFS_ATTR_VALID_WRITE_TIME) n.written = U64(a + 36);

                if(mask & HGFS_ATTR_VALID_OWNER_PERMS) n.owner = a[53];

                if(mask & HGFS_ATTR_VALID_GROUP_PERMS) n.group = a[54];

                if(mask & HGFS_ATTR_VALID_OTHER_PERMS) n.other = a[55];

                // A Unix host keeps the hidden flag alone, and read-only as permissions.
                if(mask & HGFS_ATTR_VALID_FLAGS)
                    n.flags = U64(a + 56) & (n.unix_perms ? HGFS_ATTR_HIDDEN : ~(uint64_t)0);

                Put64(r, 0);
                break;
            }
            case HGFS_OP_CREATE_DIR_V3:
            {
                std::string path = Name(p + 20, &size);

                if(path.find('/') == std::string::npos)
                    status = HGFS_STATUS_ACCESS_DENIED;
                else if(nodes.count(path))
                    status = HGFS_STATUS_FILE_EXISTS;
                else if(!IsDir(Parent(path)))
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                else
                    Dir(path, U64(p + 12) & HGFS_ATTR_HIDDEN);

                Put64(r, 0);
                break;
            }
            case HGFS_OP_DELETE_FILE_V3:
            case HGFS_OP_DELETE_DIR_V3:
            {
                std::string path = Name(p + 16, &size);
                bool        dir  = op == HGFS_OP_DELETE_DIR_V3;

                if(!nodes.count(path))
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                else if(nodes[path].directory != dir)
                    status = dir ? HGFS_STATUS_NOT_DIRECTORY : HGFS_STATUS_ACCESS_DENIED;
                else if(dir && !Children(path).empty())
                    status = HGFS_STATUS_DIR_NOT_EMPTY;
                else
                    nodes.erase(path);

                Put64(r, 0);
                break;
            }
            case HGFS_OP_RENAME_V3:
            {
                uint64_t    hints = U64(p);
                size_t      first;
                std::string from = Name(p + 16, &first);
                std::string to   = Name(p + 16 + first, &size);

                if(!nodes.count(from))
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                else if(nodes.count(to) && (hints & HGFS_RENAME_HINT_NO_REPLACE_EXISTING))
                    status = HGFS_STATUS_FILE_EXISTS;
                else if(!IsDir(Parent(to)))
                    status = HGFS_STATUS_NO_SUCH_FILE_OR_DIR;
                else
                {
                    std::map<std::string, Node> moved;

                    for(auto it = nodes.begin(); it != nodes.end();)
                        if(it->first == from || it->first.rfind(from + "/", 0) == 0)
                        {
                            moved[to + it->first.substr(from.size())] = it->second;
                            it                                        = nodes.erase(it);
                        }
                        else
                            ++it;

                    nodes.insert(moved.begin(), moved.end());
                }

                Put64(r, 0);
                break;
            }
            case HGFS_OP_QUERY_VOLUME_INFO_V3:
                Put64(r, 40ull << 20);
                Put64(r, 100ull << 20);
                Put64(r, 0);
                break;
            default:
                status = HGFS_STATUS_PROTOCOL_ERROR;
        }

        if(status != HGFS_STATUS_SUCCESS) r.clear();

        Reply(out, v4, id, op, status, session, r);
    }

    std::map<uint32_t, std::string> search_dir;

    void Reply(std::vector<uint8_t> &out, bool v4, uint32_t id, uint32_t op, uint32_t status, uint64_t session,
               const std::vector<uint8_t> &results)
    {
        out.clear();

        if(v4)
        {
            out.push_back(1);
            out.push_back(0);
            out.push_back(0);
            out.push_back(0);
            Put32(out, HGFS_OP_NEW_HEADER);
            Put32(out, (uint32_t)(HGFS_HEADER_V4 + results.size()));
            Put32(out, HGFS_HEADER_V4);
            Put32(out, id);
            Put32(out, op);
            Put32(out, status);
            Put32(out, 2);  // A reply.
            Put32(out, 0);
            Put64(out, session);
            Put64(out, 0);
        }
        else
        {
            Put32(out, id);
            Put32(out, status);
        }

        out.insert(out.end(), results.begin(), results.end());
    }
};

#endif  // DOS64_TESTS_FAKE_VMWARE_H
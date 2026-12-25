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
 * @file fake_afp_server.h
 * @brief A fake AFP server for the tests of AFP.IFS: DSI over the kernel's TCP calls, FPGetSrvrInfo, the guest's and
 * Cleartxt Passwrd's logons, and the volume, directory, file and fork calls of AFP 3 or AFP 2, answering from a tree
 * in memory.
 *
 * Written from Apple's AFP Reference as the client is. Its files have data forks, resource forks and Finder
 * information, which the client must leave as they are; its forks keep their deny modes and byte-range locks against
 * each other, as a server does; names are found without regard to case, as on HFS, or with it, as Netatalk on Linux.
 * It gives session tokens and takes them back after a test drops its connections; it can send an attention before a
 * reply, and cut its listings short so that they take several requests.
 */

#ifndef DOS64_TESTS_AFP_FAKE_AFP_SERVER_H
#define DOS64_TESTS_AFP_FAKE_AFP_SERVER_H

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern "C"
{
#include "afpproto.h"
#include "dsi.h"
}

class FakeAfpServer
{
public:
    static constexpr uint16_t kPort = 548;

    struct Node
    {
        uint32_t    parent = 0;
        std::string name;  ///< As the server spells it: decomposed UTF-8 on AFP 3, Mac Roman on AFP 2.
        bool        directory = false;
        std::string data;
        uint32_t    resource   = 0;  ///< The resource fork's length, which the client must never change.
        uint8_t     finder[32] = {};
        uint16_t    attributes = 0;
        int32_t     created = 851428800, modified = 851428800;
        uint32_t    mode = 0100666;
    };

    struct Fork
    {
        uint32_t node;
        uint16_t mode;
        int      session;
    };

    struct Lock
    {
        uint16_t fork;
        uint64_t start, length;
    };

    struct Volume
    {
        std::string name;  ///< As the server spells it.
        std::string password;
        uint16_t    attributes = AFP_VOL_SUPPORTS_UNIX_PRIVS | AFP_VOL_SUPPORTS_UTF8_NAMES;
        uint16_t    signature  = AFP_VOL_FIXED_DIRID;
        uint32_t    root       = 0;
    };

    std::map<uint32_t, Node>           nodes;
    std::vector<Volume>                volumes;
    std::vector<std::string>           versions{"AFP2.2", "AFPX03", "AFP3.1", "AFP3.2", "AFP3.3"};
    std::vector<std::string>           uams{"No User Authent", "Cleartxt Passwrd"};
    std::map<std::string, std::string> users{
        {"alice", "Alice123"}
    };
    uint16_t flags          = AFP_SRVR_CHANGE_PASSWORD | AFP_SRVR_TCP | AFP_SRVR_RECONNECT;
    bool     case_sensitive = false, afp3 = true;
    uint32_t quantum = 0x100000, per_reply = 50;
    uint32_t read_max    = 0xFFFFFFFF;  ///< The most a read gives, fewer than asked and without kFPEOFErr, as SFM does.
    int32_t  server_time = 851426553;   ///< 2026-12-24 11:22:33 UTC, the tests' clock.
    int32_t  user_info_result = 0;      ///< What FPGetUserInfo answers, where not 0.
    std::map<uint16_t, Fork> forks;
    std::vector<Lock>        locks;
    std::vector<std::string> calls;          ///< "FPOpenFork", "DSITickle", "FPLogin Cleartxt Passwrd alice"...
    std::vector<uint16_t>    connected;      ///< The ports connected to, in order.
    std::string              logged_user;    ///< The last logon's user; "" for the guest.
    uint16_t                 attention = 0;  ///< Sent, once, before the next reply.
    std::string              message;        ///< FPGetSrvrMsg's.

    FakeAfpServer()
    {
        Volume v;

        v.name = "Projects";
        v.root = 2;
        volumes.push_back(v);

        Node root;

        root.directory = true;
        root.parent    = 1;
        root.name      = "Projects";
        root.mode      = 040777;
        nodes[2]       = root;
    }

    uint32_t Add(uint32_t parent, const std::string &name, bool directory, const std::string &data = "")
    {
        Node n;

        n.parent    = parent;
        n.name      = name;
        n.directory = directory;
        n.data      = data;
        n.mode      = directory ? 040777 : 0100666;

        uint32_t id = next_id++;

        nodes[id] = n;
        Touch(parent);
        return id;
    }

    /** The node of @p name in @p parent, or 0. */
    uint32_t Find(uint32_t parent, const std::string &name) const
    {
        for(const auto &n : nodes)
            if(n.first != 2 && n.second.parent == parent && Same(n.second.name, name)) return n.first;

        return 0;
    }

    int64_t Connect(uint16_t port)
    {
        if(port != kPort) return -51;

        connected.push_back(port);
        connections[next_tcp] = Connection{};
        return next_tcp++;
    }

    bool Send(int64_t tcp, const void *data, size_t length)
    {
        auto found = connections.find(tcp);

        if(found == connections.end() || !found->second.open) return false;

        Connection &c = found->second;

        c.in.insert(c.in.end(), (const uint8_t *)data, (const uint8_t *)data + length);

        while(c.in.size() >= DSI_HEADER_SIZE)
        {
            uint32_t size = Get32(c.in.data() + 8);

            if(c.in.size() < DSI_HEADER_SIZE + size) break;

            std::vector<uint8_t> message(c.in.begin(), c.in.begin() + DSI_HEADER_SIZE + size);

            c.in.erase(c.in.begin(), c.in.begin() + DSI_HEADER_SIZE + size);
            Message(c, message);
        }

        return true;
    }

    bool Receive(int64_t tcp, void *data, size_t length)
    {
        auto found = connections.find(tcp);

        if(found == connections.end() || !found->second.open) return false;

        Connection &c = found->second;

        if(c.out.size() - c.read < length) return false;

        std::memcpy(data, c.out.data() + c.read, length);
        c.read += length;
        return true;
    }

    void Close(int64_t tcp) { connections.erase(tcp); }

    /** Drops every connection, as a server that lost its network does; the sessions stay, for their tokens. */
    void DropConnections()
    {
        for(auto &c : connections) c.second.open = false;

        // A server without reconnection lets the lost sessions' forks go at once.
        if(!(flags & AFP_SRVR_RECONNECT))
        {
            for(auto f = forks.begin(); f != forks.end();)
                if(!Attached(f->second.session))
                {
                    ReleaseLocks(f->first);
                    f = forks.erase(f);
                }
                else
                    ++f;
        }
    }

    size_t Count(const std::string &call) const { return (size_t)std::count(calls.begin(), calls.end(), call); }

    /** Bytes of a resource fork, Finder information and data, for the tests' checks. */
    const Node &At(uint32_t id) const { return nodes.at(id); }

private:
    struct Connection
    {
        std::vector<uint8_t> in, out;
        size_t               read    = 0;
        bool                 open    = true;
        int                  session = -1;
    };

    struct Session
    {
        bool        logged = false, guest = false;
        std::string user;
    };

    std::map<int64_t, Connection> connections;
    std::vector<Session>          sessions;
    int64_t                       next_tcp  = 10;
    uint32_t                      next_id   = 17;
    uint16_t                      next_fork = 1;

    static uint16_t Get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

    static uint32_t Get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | p[2] << 8 | p[3]; }

    static uint64_t Get64(const uint8_t *p) { return (uint64_t)Get32(p) << 32 | Get32(p + 4); }

    static void Put8(std::vector<uint8_t> &v, uint8_t x) { v.push_back(x); }

    static void Put16(std::vector<uint8_t> &v, uint16_t x)
    {
        v.push_back((uint8_t)(x >> 8));
        v.push_back((uint8_t)x);
    }

    static void Put32(std::vector<uint8_t> &v, uint32_t x)
    {
        Put16(v, (uint16_t)(x >> 16));
        Put16(v, (uint16_t)x);
    }

    static void Put64(std::vector<uint8_t> &v, uint64_t x)
    {
        Put32(v, (uint32_t)(x >> 32));
        Put32(v, (uint32_t)x);
    }

    static void Set16(std::vector<uint8_t> &v, size_t at, uint16_t x)
    {
        v[at]     = (uint8_t)(x >> 8);
        v[at + 1] = (uint8_t)x;
    }

    bool Same(const std::string &a, const std::string &b) const
    {
        if(a.size() != b.size()) return false;

        for(size_t i = 0; i < a.size(); i++)
        {
            char x = a[i], y = b[i];

            if(!case_sensitive)
            {
                if(x >= 'a' && x <= 'z') x = (char)(x - 32);
                if(y >= 'a' && y <= 'z') y = (char)(y - 32);
            }

            if(x != y) return false;
        }

        return true;
    }

    bool Attached(int session) const
    {
        for(const auto &c : connections)
            if(c.second.open && c.second.session == session) return true;

        return false;
    }

    void Touch(uint32_t dir)
    {
        auto found = nodes.find(dir);

        if(found != nodes.end()) found->second.modified++;
    }

    uint16_t Offspring(uint32_t dir) const
    {
        uint16_t count = 0;

        for(const auto &n : nodes)
            if(n.first != 2 && n.second.parent == dir) count++;

        return count;
    }

    void Reply(Connection &c, uint8_t command, uint16_t id, int32_t error, const std::vector<uint8_t> &data)
    {
        uint8_t header[DSI_HEADER_SIZE];

        // An attention a test asked for comes first, which the client acknowledges.
        if(attention && command == DSI_COMMAND)
        {
            std::vector<uint8_t> code;

            Put16(code, attention);
            dsi_put_header(header, DSI_FLAG_REQUEST, DSI_ATTENTION, 0x7000, 0, 2);
            c.out.insert(c.out.end(), header, header + DSI_HEADER_SIZE);
            c.out.insert(c.out.end(), code.begin(), code.end());
            attention = 0;
        }

        dsi_put_header(header, DSI_FLAG_REPLY, command, id, (uint32_t)error, (uint32_t)data.size());
        c.out.insert(c.out.end(), header, header + DSI_HEADER_SIZE);
        c.out.insert(c.out.end(), data.begin(), data.end());
    }

    std::vector<uint8_t> ServerInfo() const
    {
        std::vector<uint8_t> r(10, 0);
        const char          *name = "FakeServer";

        Set16(r, 8, flags);
        Put8(r, (uint8_t)std::strlen(name));
        r.insert(r.end(), name, name + std::strlen(name));

        if(r.size() & 1) Put8(r, 0);

        Put16(r, 0);  // the signature's offset
        Put16(r, 0);  // the network addresses'
        Set16(r, 0, (uint16_t)r.size());
        const std::string machine = "Macmini";

        Put8(r, (uint8_t)machine.size());
        r.insert(r.end(), machine.begin(), machine.end());
        Set16(r, 2, (uint16_t)r.size());
        Put8(r, (uint8_t)versions.size());

        for(const auto &v : versions)
        {
            Put8(r, (uint8_t)v.size());
            r.insert(r.end(), v.begin(), v.end());
        }

        Set16(r, 4, (uint16_t)r.size());
        Put8(r, (uint8_t)uams.size());

        for(const auto &u : uams)
        {
            Put8(r, (uint8_t)u.size());
            r.insert(r.end(), u.begin(), u.end());
        }

        return r;
    }

    void Message(Connection &c, const std::vector<uint8_t> &m)
    {
        uint8_t  command = m[1];
        uint16_t id      = Get16(m.data() + 2);
        uint32_t code    = Get32(m.data() + 4);

        if(m[0] != DSI_FLAG_REQUEST) return;  // An attention's acknowledgement.

        switch(command)
        {
            case DSI_GET_STATUS:
                Reply(c, command, id, 0, ServerInfo());
                break;
            case DSI_OPEN_SESSION:
            {
                std::vector<uint8_t> options;

                Put8(options, DSI_OPTION_SERVER_QUANTUM);
                Put8(options, 4);
                Put32(options, quantum);
                sessions.push_back(Session{});
                c.session = (int)sessions.size() - 1;
                Reply(c, command, id, 0, options);
                break;
            }
            case DSI_TICKLE:
                calls.push_back("DSITickle");
                break;
            case DSI_CLOSE_SESSION:
                calls.push_back("DSICloseSession");
                c.open = false;
                break;
            case DSI_COMMAND:
            case DSI_WRITE:
            {
                std::vector<uint8_t> request(m.begin() + DSI_HEADER_SIZE, m.end()), reply, data;

                if(command == DSI_WRITE)
                {
                    data.assign(request.begin() + code, request.end());
                    request.resize(code);
                }

                int32_t error = Afp(c, request, data, reply);

                Reply(c, command, id, error, reply);
                break;
            }
            default:
                break;
        }
    }

    /** A pathname at @p at: its name, as the server spells it; @p at moves past it. */
    std::string Path(const std::vector<uint8_t> &r, size_t &at) const
    {
        uint8_t type = r[at++];

        if(type == AFP_UTF8_NAME)
        {
            uint16_t    length = Get16(r.data() + at + 4);
            std::string name(r.begin() + at + 6, r.begin() + at + 6 + length);

            at += 6 + length;
            return name;
        }

        uint8_t     length = r[at++];
        std::string name(r.begin() + at, r.begin() + at + length);

        at += length;
        return name;
    }

    static std::string Pascal(const std::vector<uint8_t> &r, size_t &at)
    {
        uint8_t     length = r[at++];
        std::string text(r.begin() + at, r.begin() + at + length);

        at += length;
        return text;
    }

    /** The node of directory @p dir and @p name: the directory itself without a name; 0 when there is none. */
    uint32_t Resolve(uint32_t dir, const std::string &name, int32_t &error) const
    {
        auto d = nodes.find(dir);

        if(d == nodes.end() || !d->second.directory)
        {
            error = AFP_DIR_NOT_FOUND;
            return 0;
        }

        if(name.empty()) return dir;

        uint32_t id = Find(dir, name);

        error = id ? 0 : AFP_OBJECT_NOT_FOUND;
        return id;
    }

    void Params(uint32_t id, uint16_t bitmap, std::vector<uint8_t> &out) const
    {
        const Node          &n = nodes.at(id);
        std::vector<uint8_t> fixed, names;
        size_t               name_offset = 0, utf8_offset = 0;
        bool                 dir = n.directory;

        for(uint32_t bit = 1; bit <= 0x8000; bit <<= 1)
        {
            if(!(bitmap & bit)) continue;

            switch(bit)
            {
                case AFP_FD_ATTRIBUTES:
                    Put16(fixed, n.attributes);
                    break;
                case AFP_FD_PARENT_DIR_ID:
                    Put32(fixed, n.parent);
                    break;
                case AFP_FD_CREATE_DATE:
                    Put32(fixed, (uint32_t)n.created);
                    break;
                case AFP_FD_MOD_DATE:
                    Put32(fixed, (uint32_t)n.modified);
                    break;
                case AFP_FD_BACKUP_DATE:
                    Put32(fixed, 0x80000000u);
                    break;
                case AFP_FD_FINDER_INFO:
                    fixed.insert(fixed.end(), n.finder, n.finder + 32);
                    break;
                case AFP_FD_LONG_NAME:
                    name_offset = fixed.size();
                    Put16(fixed, 0);
                    break;
                case AFP_FD_SHORT_NAME:
                    Put16(fixed, 0);
                    break;
                case AFP_FD_NODE_ID:
                    Put32(fixed, id);
                    break;
                case AFP_DIR_OFFSPRING_COUNT:
                    if(dir)
                        Put16(fixed, Offspring(id));
                    else
                        Put32(fixed, (uint32_t)n.data.size());
                    break;
                case AFP_DIR_OWNER_ID:
                    Put32(fixed, dir ? 1000 : n.resource);
                    break;
                case AFP_DIR_GROUP_ID:
                    if(dir)
                        Put32(fixed, 100);
                    else
                        Put64(fixed, n.data.size());
                    break;
                case AFP_DIR_ACCESS_RIGHTS:
                    if(dir)
                        Put32(fixed, 0x87070707);
                    else
                        Put16(fixed, 0);
                    break;
                case AFP_FD_UTF8_NAME:
                    utf8_offset = fixed.size();
                    Put16(fixed, 0);
                    Put32(fixed, 0);
                    break;
                case AFP_FILE_EXT_RSRC_FORK_LEN:
                    Put64(fixed, n.resource);
                    break;
                case AFP_FD_UNIX_PRIVS:
                    Put32(fixed, 1000);
                    Put32(fixed, 100);
                    Put32(fixed, n.mode);
                    // The user's rights, then the others', the group's and the owner's.
                    Put32(fixed, (n.mode & 0002 ? 0x07000000u : 0x03000000u) | 0x00030303u);
                    break;
                default:
                    break;
            }
        }

        if(bitmap & AFP_FD_LONG_NAME)
        {
            Set16(fixed, name_offset, (uint16_t)(fixed.size() + names.size()));
            Put8(names, (uint8_t)n.name.size());
            names.insert(names.end(), n.name.begin(), n.name.end());
        }

        if(bitmap & AFP_FD_UTF8_NAME)
        {
            Set16(fixed, utf8_offset, (uint16_t)(fixed.size() + names.size()));
            Put32(names, 0);
            Put16(names, (uint16_t)n.name.size());
            names.insert(names.end(), n.name.begin(), n.name.end());
        }

        out.insert(out.end(), fixed.begin(), fixed.end());
        out.insert(out.end(), names.begin(), names.end());
    }

    std::vector<uint8_t> VolumeParams(const Volume &v, uint16_t id, uint16_t bitmap) const
    {
        std::vector<uint8_t> r;
        size_t               name_offset = 0;

        Put16(r, bitmap);

        for(uint16_t bit = 1; bit && bit <= AFP_VOL_BLOCK_SIZE; bit <<= 1)
        {
            if(!(bitmap & bit)) continue;

            switch(bit)
            {
                case AFP_VOL_ATTRIBUTES:
                    Put16(r, v.attributes);
                    break;
                case AFP_VOL_SIGNATURE:
                    Put16(r, v.signature);
                    break;
                case AFP_VOL_CREATE_DATE:
                    Put32(r, 800000000);
                    break;
                case AFP_VOL_MOD_DATE:
                case AFP_VOL_BACKUP_DATE:
                    Put32(r, 851428800);
                    break;
                case AFP_VOL_ID:
                    Put16(r, id);
                    break;
                case AFP_VOL_BYTES_FREE:
                    Put32(r, 40u << 20);
                    break;
                case AFP_VOL_BYTES_TOTAL:
                    Put32(r, 100u << 20);
                    break;
                case AFP_VOL_NAME:
                    name_offset = r.size();
                    Put16(r, 0);
                    break;
                case AFP_VOL_EXT_BYTES_FREE:
                    Put64(r, 40ull << 30);
                    break;
                case AFP_VOL_EXT_BYTES_TOTAL:
                    Put64(r, 100ull << 30);
                    break;
                case AFP_VOL_BLOCK_SIZE:
                    Put32(r, 4096);
                    break;
                default:
                    break;
            }
        }

        if(bitmap & AFP_VOL_NAME)
        {
            Set16(r, name_offset, (uint16_t)(r.size() - 2));
            Put8(r, (uint8_t)v.name.size());
            r.insert(r.end(), v.name.begin(), v.name.end());
        }

        return r;
    }

    bool Conflicts(uint32_t node, uint16_t mode) const
    {
        for(const auto &f : forks)
        {
            if(f.second.node != node) continue;

            uint16_t other = f.second.mode;

            if(((mode & AFP_ACCESS_READ) && (other & AFP_ACCESS_DENY_READ)) ||
               ((mode & AFP_ACCESS_WRITE) && (other & AFP_ACCESS_DENY_WRITE)) ||
               ((other & AFP_ACCESS_READ) && (mode & AFP_ACCESS_DENY_READ)) ||
               ((other & AFP_ACCESS_WRITE) && (mode & AFP_ACCESS_DENY_WRITE)))
                return true;
        }

        return false;
    }

    /** Whether another fork of the file locks any of @p length bytes at @p start. */
    bool Locked(uint16_t fork, uint64_t start, uint64_t length) const
    {
        uint32_t node = forks.at(fork).node;

        for(const auto &l : locks)
            if(l.fork != fork && forks.at(l.fork).node == node && start < l.start + l.length &&
               l.start < start + length)
                return true;

        return false;
    }

    void ReleaseLocks(uint16_t fork)
    {
        locks.erase(std::remove_if(locks.begin(), locks.end(), [fork](const Lock &l) { return l.fork == fork; }),
                    locks.end());
    }

    int32_t Login(Connection &c, const std::string &version, const std::string &uam, const std::string &user,
                  const uint8_t *password)
    {
        if(std::find(versions.begin(), versions.end(), version) == versions.end()) return AFP_BAD_VERS_NUM;

        if(std::find(uams.begin(), uams.end(), uam) == uams.end()) return AFP_BAD_UAM;

        Session &s = sessions[c.session];

        if(uam == "No User Authent")
        {
            calls.push_back("FPLogin guest");
            s = Session{true, true, ""};
            logged_user.clear();
            return 0;
        }

        calls.push_back("FPLogin " + uam + " " + user);

        auto found    = users.find(user);
        char typed[9] = {};

        std::memcpy(typed, password, 8);

        if(found == users.end() || found->second != typed) return AFP_USER_NOT_AUTH;

        s           = Session{true, false, user};
        logged_user = user;
        return 0;
    }

    int32_t Afp(Connection &c, const std::vector<uint8_t> &r, const std::vector<uint8_t> &data,
                std::vector<uint8_t> &out)
    {
        uint8_t  command = r[0];
        Session *s       = c.session >= 0 ? &sessions[c.session] : nullptr;
        size_t   at      = 2;
        int32_t  error   = 0;

        if(!s) return AFP_PARAM_ERR;

        if(!s->logged && command != AFP_LOGIN && command != AFP_LOGIN_EXT) return AFP_USER_NOT_AUTH;

        switch(command)
        {
            case AFP_LOGIN:
            {
                at                  = 1;
                std::string version = Pascal(r, at), uam = Pascal(r, at), user;
                uint8_t     password[8] = {};

                if(uam == "Cleartxt Passwrd")
                {
                    user = Pascal(r, at);
                    at += at & 1;
                    std::memcpy(password, r.data() + at, 8);
                }

                return Login(c, version, uam, user, password);
            }
            case AFP_LOGIN_EXT:
            {
                at                  = 4;
                std::string version = Pascal(r, at), uam = Pascal(r, at);
                at++;
                uint16_t    length = Get16(r.data() + at);
                std::string user(r.begin() + at + 2, r.begin() + at + 2 + length);

                at += 2 + length + 3;
                at += at & 1;

                uint8_t password[8] = {};

                if(at + 8 <= r.size()) std::memcpy(password, r.data() + at, 8);

                return Login(c, version, uam, user, password);
            }
            case AFP_LOGOUT:
                calls.push_back("FPLogout");
                s->logged = false;
                return 0;
            case AFP_GET_USER_INFO:
                calls.push_back("FPGetUserInfo");

                if(user_info_result) return user_info_result;

                Put16(out, AFP_USER_INFO_USER_ID);
                Put32(out, 1000);
                return 0;
            case AFP_GET_SRVR_PARMS:
                calls.push_back("FPGetSrvrParms");
                Put32(out, (uint32_t)server_time);
                Put8(out, (uint8_t)volumes.size());

                for(const auto &v : volumes)
                {
                    Put8(out, v.password.empty() ? 0 : AFP_SRVR_VOLUME_HAS_PASSWORD);
                    Put8(out, (uint8_t)v.name.size());
                    out.insert(out.end(), v.name.begin(), v.name.end());
                }

                return 0;
            case AFP_OPEN_VOL:
            {
                uint16_t    bitmap = Get16(r.data() + 2);
                size_t      at2    = 4;
                std::string name   = Pascal(r, at2);
                std::string password;

                at2 += at2 & 1;

                if(at2 + 8 <= r.size())
                {
                    password.assign(r.begin() + at2, r.begin() + at2 + 8);
                    password.resize(std::strlen(password.c_str()));
                }

                calls.push_back("FPOpenVol " + name + (password.empty() ? "" : " with a password"));

                for(size_t i = 0; i < volumes.size(); i++)
                    if(volumes[i].name == name)
                    {
                        if(!volumes[i].password.empty() && volumes[i].password != password) return AFP_ACCESS_DENIED;

                        out = VolumeParams(volumes[i], (uint16_t)(i + 1), bitmap);
                        return 0;
                    }

                return AFP_OBJECT_NOT_FOUND;
            }
            case AFP_CLOSE_VOL:
                calls.push_back("FPCloseVol");
                return 0;
            case AFP_FLUSH:
                calls.push_back("FPFlush");
                return 0;
            case AFP_GET_VOL_PARMS:
            {
                uint16_t id = Get16(r.data() + 2);

                if(!id || id > volumes.size()) return AFP_PARAM_ERR;

                out = VolumeParams(volumes[id - 1], id, Get16(r.data() + 4));
                return 0;
            }
            case AFP_GET_FILE_DIR_PARMS:
            {
                uint32_t    dir = Get32(r.data() + 4);
                uint16_t    fbm = Get16(r.data() + 8), dbm = Get16(r.data() + 10);
                size_t      at2  = 12;
                std::string name = Path(r, at2);
                uint32_t    id   = Resolve(dir, name, error);

                if(!id) return error;

                bool d = nodes[id].directory;

                Put16(out, fbm);
                Put16(out, dbm);
                Put8(out, d ? 0x80 : 0);
                Put8(out, 0);
                Params(id, d ? dbm : fbm, out);
                return 0;
            }
            case AFP_ENUMERATE:
            case AFP_ENUMERATE_EXT:
            case AFP_ENUMERATE_EXT2:
            {
                bool        ext2 = command == AFP_ENUMERATE_EXT2, ext = command != AFP_ENUMERATE;
                uint32_t    dir = Get32(r.data() + 4);
                uint16_t    fbm = Get16(r.data() + 8), dbm = Get16(r.data() + 10), count = Get16(r.data() + 12);
                uint32_t    start = ext2 ? Get32(r.data() + 14) : Get16(r.data() + 14);
                uint32_t    max   = ext2 ? Get32(r.data() + 18) : Get16(r.data() + 16);
                size_t      at2   = ext2 ? 22 : 18;
                std::string name  = Path(r, at2);
                uint32_t    id    = Resolve(dir, name, error);

                calls.push_back(ext2 ? "FPEnumerateExt2" : ext ? "FPEnumerateExt" : "FPEnumerate");

                if(!id) return error;

                std::vector<uint32_t> children;

                for(const auto &n : nodes)
                    if(n.first != 2 && n.second.parent == id) children.push_back(n.first);

                if(start < 1 || start > children.size()) return AFP_OBJECT_NOT_FOUND;

                Put16(out, fbm);
                Put16(out, dbm);
                Put16(out, 0);

                uint16_t actual = 0;

                for(size_t i = start - 1; i < children.size() && actual < count && actual < per_reply; i++)
                {
                    std::vector<uint8_t> entry;
                    bool                 d = nodes[children[i]].directory;

                    Params(children[i], d ? dbm : fbm, entry);

                    if(entry.size() & 1) entry.push_back(0);

                    size_t header = ext ? 4 : 2;

                    if(out.size() + header + entry.size() > max) break;

                    if(ext)
                    {
                        Put16(out, (uint16_t)(entry.size() + 4));
                        Put8(out, d ? 0x80 : 0);
                        Put8(out, 0);
                    }
                    else
                    {
                        Put8(out, (uint8_t)(entry.size() + 2));
                        Put8(out, d ? 0x80 : 0);
                    }

                    out.insert(out.end(), entry.begin(), entry.end());
                    actual++;
                }

                Set16(out, 4, actual);
                return 0;
            }
            case AFP_OPEN_FORK:
            {
                uint32_t    dir    = Get32(r.data() + 4);
                uint16_t    bitmap = Get16(r.data() + 8), mode = Get16(r.data() + 10);
                size_t      at2  = 12;
                std::string name = Path(r, at2);
                uint32_t    id   = Resolve(dir, name, error);

                calls.push_back("FPOpenFork " + name);

                if(r[1] & AFP_FORK_RESOURCE) return AFP_PARAM_ERR;  // AFP.IFS never opens one.

                if(!id) return error;

                if(nodes[id].directory) return AFP_OBJECT_TYPE_ERR;

                if((mode & AFP_ACCESS_WRITE) && (nodes[id].attributes & AFP_ATTR_WRITE_INHIBIT))
                    return AFP_OBJECT_LOCKED;

                if(Conflicts(id, mode)) return AFP_DENY_CONFLICT;

                uint16_t ref = next_fork++;

                forks[ref] = Fork{id, mode, c.session};
                Put16(out, bitmap);
                Put16(out, ref);
                Params(id, bitmap, out);
                return 0;
            }
            case AFP_CLOSE_FORK:
            {
                uint16_t ref = Get16(r.data() + 2);

                calls.push_back("FPCloseFork");

                if(!forks.count(ref)) return AFP_PARAM_ERR;

                ReleaseLocks(ref);
                forks.erase(ref);
                return 0;
            }
            case AFP_FLUSH_FORK:
                calls.push_back("FPFlushFork");
                return forks.count(Get16(r.data() + 2)) ? 0 : AFP_PARAM_ERR;
            case AFP_READ:
            case AFP_READ_EXT:
            {
                bool     ext   = command == AFP_READ_EXT;
                uint16_t ref   = Get16(r.data() + 2);
                uint64_t start = ext ? Get64(r.data() + 4) : Get32(r.data() + 4);
                uint64_t count = ext ? Get64(r.data() + 12) : Get32(r.data() + 8);

                if(!forks.count(ref)) return AFP_PARAM_ERR;

                if(Locked(ref, start, count)) return AFP_LOCK_ERR;

                const std::string &bytes = nodes[forks[ref].node].data;

                if(start >= bytes.size()) return AFP_EOF_ERR;

                uint64_t n = std::min<uint64_t>(std::min<uint64_t>(count, read_max), bytes.size() - start);

                out.assign(bytes.begin() + (long)start, bytes.begin() + (long)(start + n));
                return n < count && start + n == bytes.size() ? AFP_EOF_ERR : 0;
            }
            case AFP_WRITE:
            case AFP_WRITE_EXT:
            {
                bool     ext   = command == AFP_WRITE_EXT;
                uint16_t ref   = Get16(r.data() + 2);
                uint64_t start = ext ? Get64(r.data() + 4) : Get32(r.data() + 4);

                calls.push_back(ext ? "FPWriteExt" : "FPWrite");

                if(!forks.count(ref) || !(forks[ref].mode & AFP_ACCESS_WRITE)) return AFP_ACCESS_DENIED;

                if(Locked(ref, start, data.size())) return AFP_LOCK_ERR;

                std::string &bytes = nodes[forks[ref].node].data;

                if(bytes.size() < start + data.size()) bytes.resize(start + data.size());

                std::memcpy(&bytes[start], data.data(), data.size());
                nodes[forks[ref].node].modified++;

                if(ext)
                    Put64(out, start + data.size());
                else
                    Put32(out, (uint32_t)(start + data.size()));

                return 0;
            }
            case AFP_SET_FORK_PARMS:
            {
                uint16_t ref    = Get16(r.data() + 2);
                uint16_t bitmap = Get16(r.data() + 4);
                uint64_t length = bitmap == AFP_FILE_EXT_DATA_FORK_LEN ? Get64(r.data() + 6) : Get32(r.data() + 6);

                calls.push_back("FPSetForkParms " + std::to_string(length));

                if(!forks.count(ref) || !(forks[ref].mode & AFP_ACCESS_WRITE)) return AFP_ACCESS_DENIED;

                if(bitmap != AFP_FILE_EXT_DATA_FORK_LEN && bitmap != AFP_FILE_DATA_FORK_LEN) return AFP_BITMAP_ERR;

                nodes[forks[ref].node].data.resize(length);
                return 0;
            }
            case AFP_BYTE_RANGE_LOCK:
            case AFP_BYTE_RANGE_LOCK_EXT:
            {
                bool     ext    = command == AFP_BYTE_RANGE_LOCK_EXT;
                bool     unlock = r[1] & AFP_LOCK_UNLOCK;
                uint16_t ref    = Get16(r.data() + 2);
                uint64_t start  = ext ? Get64(r.data() + 4) : Get32(r.data() + 4);
                uint64_t length = ext ? Get64(r.data() + 12) : Get32(r.data() + 8);

                calls.push_back(unlock ? "FPByteRangeLock unlock" : "FPByteRangeLock");

                if(!forks.count(ref)) return AFP_PARAM_ERR;

                if(unlock)
                {
                    for(auto l = locks.begin(); l != locks.end(); ++l)
                        if(l->fork == ref && l->start == start && l->length == length)
                        {
                            locks.erase(l);
                            return 0;
                        }

                    return AFP_RANGE_NOT_LOCKED;
                }

                for(const auto &l : locks)
                    if(forks[l.fork].node == forks[ref].node && start < l.start + l.length && l.start < start + length)
                        return l.fork == ref ? AFP_RANGE_OVERLAP : AFP_LOCK_ERR;

                locks.push_back(Lock{ref, start, length});

                if(ext)
                    Put64(out, start);
                else
                    Put32(out, (uint32_t)start);

                return 0;
            }
            case AFP_CREATE_FILE:
            case AFP_CREATE_DIR:
            {
                uint32_t    dir  = Get32(r.data() + 4);
                size_t      at2  = 8;
                std::string name = Path(r, at2);
                bool        hard = command == AFP_CREATE_FILE && (r[1] & AFP_CREATE_HARD);

                calls.push_back(std::string(command == AFP_CREATE_DIR ? "FPCreateDir "
                                            : hard                    ? "FPCreateFile hard "
                                                                      : "FPCreateFile ") +
                                name);

                if(!Resolve(dir, "", error)) return error;

                if(Find(dir, name)) return AFP_OBJECT_EXISTS;

                uint32_t id = Add(dir, name, command == AFP_CREATE_DIR);

                if(command == AFP_CREATE_DIR) Put32(out, id);

                return 0;
            }
            case AFP_DELETE:
            {
                uint32_t    dir  = Get32(r.data() + 4);
                size_t      at2  = 8;
                std::string name = Path(r, at2);
                uint32_t    id   = Resolve(dir, name, error);

                calls.push_back("FPDelete " + name);

                if(!id) return error;

                if(nodes[id].directory && Offspring(id)) return AFP_DIR_NOT_EMPTY;

                if(nodes[id].attributes & AFP_ATTR_DELETE_INHIBIT) return AFP_OBJECT_LOCKED;

                for(const auto &f : forks)
                    if(f.second.node == id) return AFP_FILE_BUSY;

                Touch(nodes[id].parent);
                nodes.erase(id);
                return 0;
            }
            case AFP_MOVE_AND_RENAME:
            {
                uint32_t    from = Get32(r.data() + 4), to = Get32(r.data() + 8);
                size_t      at2  = 12;
                std::string name = Path(r, at2), dest = Path(r, at2), renamed = Path(r, at2);
                uint32_t    id = Resolve(from, name, error);

                calls.push_back("FPMoveAndRename " + name + " " + renamed);

                if(!id) return error;

                uint32_t target = Resolve(to, dest, error);

                if(!target) return error;

                if(renamed.empty()) renamed = nodes[id].name;

                uint32_t other = Find(target, renamed);

                if(other && other != id) return AFP_OBJECT_EXISTS;

                Touch(nodes[id].parent);
                nodes[id].parent = target;
                nodes[id].name   = renamed;
                Touch(target);
                return 0;
            }
            case AFP_SET_FILE_DIR_PARMS:
            case AFP_SET_FILE_PARMS:
            case AFP_SET_DIR_PARMS:
            {
                uint32_t    dir    = Get32(r.data() + 4);
                uint16_t    bitmap = Get16(r.data() + 8);
                size_t      at2    = 10;
                std::string name   = Path(r, at2);
                uint32_t    id     = Resolve(dir, name, error);

                at2 += at2 & 1;
                calls.push_back(command == AFP_SET_FILE_PARMS  ? "FPSetFileParms"
                                : command == AFP_SET_DIR_PARMS ? "FPSetDirParms"
                                                               : "FPSetFileDirParms");

                if(!id) return error;

                Node &n = nodes[id];

                if((command == AFP_SET_FILE_PARMS && n.directory) || (command == AFP_SET_DIR_PARMS && !n.directory))
                    return AFP_OBJECT_TYPE_ERR;

                if(bitmap & AFP_FD_ATTRIBUTES)
                {
                    uint16_t a = Get16(r.data() + at2);

                    at2 += 2;

                    if(a & AFP_ATTR_SET_CLEAR)
                        n.attributes |= (uint16_t)(a & 0x7FFF);
                    else
                        n.attributes &= (uint16_t)~a;
                }

                if(bitmap & AFP_FD_CREATE_DATE)
                {
                    n.created = (int32_t)Get32(r.data() + at2);
                    at2 += 4;
                }

                if(bitmap & AFP_FD_MOD_DATE)
                {
                    n.modified = (int32_t)Get32(r.data() + at2);
                    at2 += 4;
                }

                return 0;
            }
            case AFP_GET_SESSION_TOKEN:
            {
                calls.push_back("FPGetSessionToken");
                Put32(out, 4);
                Put32(out, 0xC0DE0000u | (uint32_t)c.session);
                return 0;
            }
            case AFP_DISCONNECT_OLD_SESSION:
            {
                uint32_t token = Get32(r.data() + 8);
                int      old   = (int)(token & 0xFFFF);

                calls.push_back("FPDisconnectOldSession");

                if(Get32(r.data() + 4) != 4 || (token & 0xFFFF0000u) != 0xC0DE0000u || old >= (int)sessions.size())
                    return AFP_MISC_ERR;

                // The old session's forks and locks are this one's now.
                for(auto &f : forks)
                    if(f.second.session == old) f.second.session = c.session;

                return 0;
            }
            case AFP_CHANGE_PASSWORD:
            {
                size_t      at2 = 2;
                std::string uam = Pascal(r, at2);

                at2 += at2 & 1;

                if(afp3)
                    at2 += 2;
                else
                {
                    Pascal(r, at2);
                    at2 += at2 & 1;
                }

                char old[9] = {}, fresh[9] = {};

                std::memcpy(old, r.data() + at2, 8);
                std::memcpy(fresh, r.data() + at2 + 8, 8);
                calls.push_back("FPChangePassword " + uam);

                if(uam != "Cleartxt Passwrd") return AFP_BAD_UAM;

                if(users[s->user] != old) return AFP_USER_NOT_AUTH;

                users[s->user] = fresh;
                return 0;
            }
            case AFP_GET_SRVR_MSG:
            {
                uint16_t bitmap = Get16(r.data() + 4);

                calls.push_back("FPGetSrvrMsg");
                Put16(out, Get16(r.data() + 2));
                Put16(out, bitmap);

                if(bitmap & AFP_MESSAGE_UTF8)
                    Put16(out, (uint16_t)message.size());
                else
                    Put8(out, (uint8_t)message.size());

                out.insert(out.end(), message.begin(), message.end());
                return 0;
            }
            default:
                return AFP_CALL_NOT_SUPPORTED;
        }
    }
};

#endif  // DOS64_TESTS_AFP_FAKE_AFP_SERVER_H
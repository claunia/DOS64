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
 * @file fake_nfs_server.h
 * @brief A fake NFS server for the tests of NFS.IFS: rpcbind, MOUNT v3, NFSv3 and NLM v4 over the kernel's TCP calls,
 * answering from a tree in memory.
 *
 * Written from RFC 1813, RFC 1833 and XNFS as the client is, with drivers/nfs's XDR code to read the calls and write
 * the replies. Its files have owners and modes, which it checks against each call's AUTH_SYS credential as a server
 * with root squashed checks them; its writes are UNSTABLE until committed, with a verifier a test can change as a
 * restart would; READDIRPLUS can be taken away, as unfs3 has none; and its replies are cut short, so that listings
 * take several.
 */

#ifndef DOS64_TESTS_NFS_FAKE_NFS_SERVER_H
#define DOS64_TESTS_NFS_FAKE_NFS_SERVER_H

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

extern "C"
{
#include "mount.h"
#include "nfs3.h"
#include "nlm.h"
#include "rpcbind.h"
}

class FakeNfsServer
{
public:
    static constexpr uint16_t kRpcbindPort = 111, kMountPort = 20048, kNfsPort = 2049, kNlmPort = 4045;

    struct Node
    {
        uint32_t                                      type = NF3REG;
        uint32_t                                      mode = 0644, uid = 1000, gid = 1000;
        std::string                                   data;  ///< A file's bytes, or a link's target.
        std::vector<std::pair<std::string, uint64_t>> children;
        uint64_t                                      parent = 0;
        nfs3_time                                     mtime{1798113600, 0}, atime{1798113600, 0}, ctime{1798113600, 0};
    };

    struct Lock
    {
        std::string owner;
        int32_t     svid;
        uint64_t    id, offset, length;
    };

    std::map<uint64_t, Node>        nodes;
    std::string                     export_path = "/export";
    std::vector<std::string>        exports{"/export", "/other"};
    std::vector<uint32_t>           flavors{ONCRPC_AUTH_SYS};
    bool                            readdirplus = true, nlm = true, rpcbind = true, squash_root = true;
    uint8_t                         verifier[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    unsigned                        per_reply   = 50;  ///< Entries of one READDIR or READDIRPLUS reply, at most.
    uint64_t                        next_id = 1, clock = 1798113600;
    std::vector<Lock>               locks;
    std::vector<std::string>        calls;      ///< "NFS3 GETATTR", "MOUNT MNT /export", "NLM FREE_ALL dos64"...
    std::vector<std::string>        freed;      ///< FREE_ALL's callers.
    std::vector<uint16_t>           connected;  ///< The ports connected to, in order.
    std::vector<bool>               reserved;   ///< Whether each connection came from a reserved port.
    std::map<uint64_t, std::string> unstable;   ///< What was written to each file and not committed yet.
    unsigned                        commits = 0, file_sync_writes = 0, unstable_writes = 0;

    FakeNfsServer()
    {
        Node root;

        root.type     = NF3DIR;
        root.mode     = 0755;
        nodes[Root()] = root;
        next_id       = 2;
    }

    static uint64_t Root() { return 1; }

    uint64_t Add(uint64_t parent, const std::string &name, uint32_t type, uint32_t mode, const std::string &data = "",
                 uint32_t uid = 1000, uint32_t gid = 1000)
    {
        Node n;

        n.type   = type;
        n.mode   = mode;
        n.data   = data;
        n.uid    = uid;
        n.gid    = gid;
        n.parent = parent;

        uint64_t id = next_id++;

        nodes[id] = n;
        nodes[parent].children.emplace_back(name, id);
        Touch(parent);
        return id;
    }

    uint64_t Find(const std::string &path)
    {
        uint64_t at    = Root();
        size_t   start = 0;

        while(start < path.size())
        {
            size_t      end  = path.find('/', start);
            std::string name = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
            uint64_t    next = Child(at, name);

            if(!next) return 0;

            at = next;

            if(end == std::string::npos) break;

            start = end + 1;
        }

        return at;
    }

    uint64_t Child(uint64_t dir, const std::string &name)
    {
        for(auto &c : nodes[dir].children)
            if(c.first == name) return c.second;

        return 0;
    }

    /** A connection: what the client sent, put together into records, and what the server answers. */
    struct Connection
    {
        uint16_t             port;
        std::vector<uint8_t> in, out;
        size_t               read = 0;
        bool                 open = true;
    };

    std::map<int64_t, Connection> connections;
    int64_t                       next_tcp = 10;

    int64_t Connect(uint16_t port, bool from_reserved)
    {
        if(port != kRpcbindPort && port != kMountPort && port != kNfsPort && port != kNlmPort) return -51;

        if(port == kRpcbindPort && !rpcbind) return -51;

        if(port == kNlmPort && !nlm) return -51;

        connected.push_back(port);
        reserved.push_back(from_reserved);
        connections[next_tcp] = Connection{port, {}, {}, 0, true};
        return next_tcp++;
    }

    bool Send(int64_t tcp, const void *data, size_t length)
    {
        auto found = connections.find(tcp);

        if(found == connections.end() || !found->second.open) return false;

        Connection &c = found->second;

        c.in.insert(c.in.end(), (const uint8_t *)data, (const uint8_t *)data + length);

        // Each whole record is a call.
        while(c.in.size() >= 4)
        {
            uint32_t marker = (uint32_t)c.in[0] << 24 | (uint32_t)c.in[1] << 16 | (uint32_t)c.in[2] << 8 | c.in[3];
            uint32_t size   = marker & 0x7FFFFFFF;

            if(c.in.size() < 4 + size) break;

            std::vector<uint8_t> call(c.in.begin() + 4, c.in.begin() + 4 + size);

            c.in.erase(c.in.begin(), c.in.begin() + 4 + size);

            std::vector<uint8_t> reply = Answer(call);

            if(reply.empty()) continue;

            uint32_t out = ONCRPC_LAST_FRAGMENT | (uint32_t)reply.size();

            for(int shift = 24; shift >= 0; shift -= 8) c.out.push_back((uint8_t)(out >> shift));

            c.out.insert(c.out.end(), reply.begin(), reply.end());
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

    /** Drops every connection, as a server that closes idle ones does. */
    void DropConnections()
    {
        for(auto &c : connections) c.second.open = false;
    }

private:
    struct Cred
    {
        uint32_t              uid = 65534, gid = 65534;
        std::vector<uint32_t> groups;
    };

    static void PutFh(xdr_writer *w, uint64_t id)
    {
        uint8_t bytes[8];

        for(int i = 0; i < 8; i++) bytes[i] = (uint8_t)(id >> (8 * i));

        xdr_put_opaque(w, bytes, 8);
    }

    static uint64_t GetFh(xdr_reader *r)
    {
        size_t         length = 0;
        const uint8_t *bytes  = xdr_get_opaque(r, NFS3_FHSIZE, &length);
        uint64_t       id     = 0;

        if(length != 8) return 0;

        for(int i = 0; i < 8; i++) id |= (uint64_t)bytes[i] << (8 * i);

        return id;
    }

    void Touch(uint64_t id)
    {
        clock++;
        nodes[id].mtime = nodes[id].ctime = nfs3_time{(uint32_t)clock, 0};
    }

    void PutAttr(xdr_writer *w, uint64_t id)
    {
        Node &n = nodes[id];

        xdr_put_u32(w, n.type);
        xdr_put_u32(w, n.mode);
        xdr_put_u32(w, 1);
        xdr_put_u32(w, n.uid);
        xdr_put_u32(w, n.gid);
        xdr_put_u64(w, n.type == NF3REG || n.type == NF3LNK ? n.data.size() : 4096);
        xdr_put_u64(w, n.data.size());
        xdr_put_u32(w, 0);
        xdr_put_u32(w, 0);
        xdr_put_u64(w, 0x1234);
        xdr_put_u64(w, id);
        xdr_put_u32(w, n.atime.seconds);
        xdr_put_u32(w, n.atime.nseconds);
        xdr_put_u32(w, n.mtime.seconds);
        xdr_put_u32(w, n.mtime.nseconds);
        xdr_put_u32(w, n.ctime.seconds);
        xdr_put_u32(w, n.ctime.nseconds);
    }

    void PostOp(xdr_writer *w, uint64_t id)
    {
        bool exists = id && nodes.count(id);

        xdr_put_bool(w, exists);

        if(exists) PutAttr(w, id);
    }

    void Wcc(xdr_writer *w, uint64_t id)
    {
        xdr_put_bool(w, false);
        PostOp(w, id);
    }

    bool May(const Cred &c, uint64_t id, uint32_t want)
    {
        Node &n = nodes[id];

        if(c.uid == 0 && !squash_root) return true;

        uint32_t bits = c.uid == n.uid ? n.mode >> 6 : n.mode;

        if(c.uid != n.uid)
        {
            bool member = c.gid == n.gid;

            for(uint32_t g : c.groups) member = member || g == n.gid;

            bits = member ? n.mode >> 3 : n.mode;
        }

        return (bits & want) == want;
    }

    static void GetSattr(xdr_reader *r, nfs3_sattr *s)
    {
        std::memset(s, 0, sizeof(*s));

        if((s->set_mode = xdr_get_bool(r))) s->mode = xdr_get_u32(r);

        if((s->set_uid = xdr_get_bool(r))) s->uid = xdr_get_u32(r);

        if((s->set_gid = xdr_get_bool(r))) s->gid = xdr_get_u32(r);

        if((s->set_size = xdr_get_bool(r))) s->size = xdr_get_u64(r);

        if((s->set_atime = xdr_get_u32(r)) == NFS3_SET_TO_CLIENT_TIME)
        {
            s->atime.seconds  = xdr_get_u32(r);
            s->atime.nseconds = xdr_get_u32(r);
        }

        if((s->set_mtime = xdr_get_u32(r)) == NFS3_SET_TO_CLIENT_TIME)
        {
            s->mtime.seconds  = xdr_get_u32(r);
            s->mtime.nseconds = xdr_get_u32(r);
        }
    }

    void Apply(uint64_t id, const nfs3_sattr &s)
    {
        Node &n = nodes[id];

        if(s.set_mode) n.mode = s.mode & 07777;

        if(s.set_size) n.data.resize(s.size);

        if(s.set_atime == NFS3_SET_TO_CLIENT_TIME) n.atime = s.atime;

        if(s.set_mtime == NFS3_SET_TO_CLIENT_TIME) n.mtime = s.mtime;

        clock++;
        n.ctime = nfs3_time{(uint32_t)clock, 0};

        if(s.set_size && s.set_mtime != NFS3_SET_TO_CLIENT_TIME) n.mtime = n.ctime;
    }

    std::vector<uint8_t> Answer(const std::vector<uint8_t> &call)
    {
        xdr_reader r;

        xdr_reader_init(&r, call.data(), call.size());

        uint32_t xid = xdr_get_u32(&r);

        xdr_get_u32(&r);  // CALL
        xdr_get_u32(&r);  // RPC version

        uint32_t       program = xdr_get_u32(&r), version = xdr_get_u32(&r), procedure = xdr_get_u32(&r);
        uint32_t       flavor = xdr_get_u32(&r);
        size_t         length = 0;
        const uint8_t *body   = xdr_get_opaque(&r, ONCRPC_AUTH_BODY_MAX, &length);
        Cred           cred;

        if(flavor == ONCRPC_AUTH_SYS)
        {
            xdr_reader b;
            char       machine[256];

            xdr_reader_init(&b, body, length);
            xdr_get_u32(&b);
            xdr_get_string(&b, machine, sizeof(machine));
            cred.uid = xdr_get_u32(&b);
            cred.gid = xdr_get_u32(&b);

            uint32_t count = xdr_get_u32(&b);

            for(uint32_t i = 0; i < count && i < 16; i++) cred.groups.push_back(xdr_get_u32(&b));
        }

        xdr_get_u32(&r);                                    // The verifier's flavour,
        xdr_get_opaque(&r, ONCRPC_AUTH_BODY_MAX, &length);  // and its body.

        std::vector<uint8_t> reply(140000);
        xdr_writer           w;

        xdr_writer_init(&w, reply.data(), reply.size());
        xdr_put_u32(&w, xid);
        xdr_put_u32(&w, ONCRPC_REPLY);
        xdr_put_u32(&w, ONCRPC_MSG_ACCEPTED);
        xdr_put_u32(&w, ONCRPC_AUTH_NONE);
        xdr_put_u32(&w, 0);

        bool known = true;

        if(program == RPCBIND_PROGRAM && version == 2 && procedure == PMAPPROC_GETPORT)
        {
            uint32_t prog = xdr_get_u32(&r);

            xdr_put_u32(&w, ONCRPC_SUCCESS);
            xdr_put_u32(&w, prog == MOUNT_PROGRAM        ? kMountPort
                            : prog == NFS3_PROGRAM       ? kNfsPort
                            : prog == NLM_PROGRAM && nlm ? kNlmPort
                                                         : 0);
            calls.push_back("RPCBIND GETPORT " + std::to_string(prog));
        }
        else if(program == MOUNT_PROGRAM && version == 3)
            known = Mount(procedure, &r, &w);
        else if(program == NFS3_PROGRAM && version == 3)
            known = Nfs(procedure, &r, &w, cred);
        else if(program == NLM_PROGRAM && version == 4 && nlm)
            known = Nlm(procedure, &r, &w, xid);
        else
            known = false;

        if(!known)
        {
            xdr_writer_init(&w, reply.data(), reply.size());
            xdr_put_u32(&w, xid);
            xdr_put_u32(&w, ONCRPC_REPLY);
            xdr_put_u32(&w, ONCRPC_MSG_ACCEPTED);
            xdr_put_u32(&w, ONCRPC_AUTH_NONE);
            xdr_put_u32(&w, 0);
            xdr_put_u32(&w, ONCRPC_PROG_UNAVAIL);
        }

        reply.resize(w.at);
        return reply;
    }

    bool Mount(uint32_t procedure, xdr_reader *r, xdr_writer *w)
    {
        char path[1025];

        xdr_put_u32(w, ONCRPC_SUCCESS);

        switch(procedure)
        {
            case MOUNTPROC3_MNT:
                xdr_get_string(r, path, sizeof(path));
                calls.push_back(std::string("MOUNT MNT ") + path);

                if(path == export_path)
                {
                    xdr_put_u32(w, NFS3_OK);
                    PutFh(w, Root());
                    xdr_put_u32(w, (uint32_t)flavors.size());

                    for(uint32_t f : flavors) xdr_put_u32(w, f);
                }
                else
                    xdr_put_u32(w, NFS3ERR_NOENT);

                return true;
            case MOUNTPROC3_UMNT:
                xdr_get_string(r, path, sizeof(path));
                calls.push_back(std::string("MOUNT UMNT ") + path);
                return true;
            case MOUNTPROC3_EXPORT:
                calls.push_back("MOUNT EXPORT");

                for(const std::string &e : exports)
                {
                    xdr_put_bool(w, true);
                    xdr_put_string(w, e.c_str());
                    xdr_put_bool(w, true);
                    xdr_put_string(w, "10.0.2.0/24");
                    xdr_put_bool(w, false);
                }

                xdr_put_bool(w, false);
                return true;
            default:
                return false;
        }
    }

    bool Nlm(uint32_t procedure, xdr_reader *r, xdr_writer *w, uint32_t xid)
    {
        size_t         length = 0;
        char           caller[1025];
        const uint8_t *cookie;

        xdr_put_u32(w, ONCRPC_SUCCESS);

        if(procedure == NLMPROC4_FREE_ALL)
        {
            xdr_get_string(r, caller, sizeof(caller));
            freed.push_back(caller);
            calls.push_back(std::string("NLM FREE_ALL ") + caller);

            for(size_t i = 0; i < locks.size();)
                if(locks[i].owner.compare(0, std::strlen(caller), caller) == 0)
                    locks.erase(locks.begin() + (long)i);
                else
                    i++;

            return true;
        }

        if(procedure != NLMPROC4_NM_LOCK && procedure != NLMPROC4_UNLOCK) return false;

        cookie = xdr_get_opaque(r, NLM_NETOBJ_MAX, &length);

        std::vector<uint8_t> kept(cookie, cookie + length);

        if(procedure == NLMPROC4_NM_LOCK)
        {
            xdr_get_bool(r);  // block
            xdr_get_bool(r);  // exclusive
        }

        xdr_get_string(r, caller, sizeof(caller));

        uint64_t       id    = GetFh(r);
        const uint8_t *owner = xdr_get_opaque(r, NLM_NETOBJ_MAX, &length);
        Lock           lock{std::string((const char *)owner, length), xdr_get_i32(r), id, 0, 0};

        lock.offset = xdr_get_u64(r);
        lock.length = xdr_get_u64(r);

        uint32_t stat = NLM4_GRANTED;

        if(procedure == NLMPROC4_NM_LOCK)
        {
            calls.push_back("NLM NM_LOCK " + std::to_string(lock.offset) + " " + std::to_string(lock.length));

            for(const Lock &l : locks)
                if(l.id == id && l.owner != lock.owner && lock.offset < l.offset + l.length &&
                   l.offset < lock.offset + lock.length)
                    stat = NLM4_DENIED;

            if(stat == NLM4_GRANTED) locks.push_back(lock);
        }
        else
        {
            calls.push_back("NLM UNLOCK " + std::to_string(lock.offset) + " " + std::to_string(lock.length));

            for(size_t i = 0; i < locks.size(); i++)
                if(locks[i].id == id && locks[i].owner == lock.owner && locks[i].offset == lock.offset &&
                   locks[i].length == lock.length)
                {
                    locks.erase(locks.begin() + (long)i);
                    break;
                }
        }

        (void)xid;
        xdr_put_opaque(w, kept.data(), kept.size());
        xdr_put_u32(w, stat);
        return true;
    }

    std::string Name(xdr_reader *r)
    {
        char name[1025];

        xdr_get_string(r, name, sizeof(name));
        return name;
    }

    void Remove(uint64_t dir, const std::string &name)
    {
        auto &children = nodes[dir].children;

        for(size_t i = 0; i < children.size(); i++)
            if(children[i].first == name)
            {
                children.erase(children.begin() + (long)i);
                break;
            }

        Touch(dir);
    }

    bool Nfs(uint32_t procedure, xdr_reader *r, xdr_writer *w, const Cred &cred)
    {
        static const char *const names[] = {"NULL",   "GETATTR", "SETATTR",  "LOOKUP", "ACCESS",  "READLINK",
                                            "READ",   "WRITE",   "CREATE",   "MKDIR",  "SYMLINK", "MKNOD",
                                            "REMOVE", "RMDIR",   "RENAME",   "LINK",   "READDIR", "READDIRPLUS",
                                            "FSSTAT", "FSINFO",  "PATHCONF", "COMMIT"};

        if(procedure < 22) calls.push_back(std::string("NFS3 ") + names[procedure]);

        xdr_put_u32(w, ONCRPC_SUCCESS);

        if(procedure == NFS3PROC_NULL) return true;

        uint64_t id = GetFh(r);

        if(!nodes.count(id))
        {
            xdr_put_u32(w, NFS3ERR_STALE);
            xdr_put_bool(w, false);

            // RENAME's and others' second wcc_data.
            if(procedure == NFS3PROC_RENAME) Wcc(w, 0);

            return true;
        }

        Node &n = nodes[id];

        switch(procedure)
        {
            case NFS3PROC_GETATTR:
                xdr_put_u32(w, NFS3_OK);
                PutAttr(w, id);
                return true;
            case NFS3PROC_SETATTR:
            {
                nfs3_sattr s;

                GetSattr(r, &s);

                if(xdr_get_bool(r)) xdr_skip(r, 8);

                // Only the owner changes the mode or the times; writing changes the size.
                bool allowed = (cred.uid == n.uid || (cred.uid == 0 && !squash_root)) ||
                               (!s.set_mode && s.set_size && May(cred, id, 2));

                xdr_put_u32(w, allowed ? NFS3_OK : NFS3ERR_PERM);

                if(allowed) Apply(id, s);

                Wcc(w, id);
                return true;
            }
            case NFS3PROC_LOOKUP:
            {
                std::string name  = Name(r);
                uint64_t    found = n.type == NF3DIR ? Child(id, name) : 0;

                if(n.type != NF3DIR)
                    xdr_put_u32(w, NFS3ERR_NOTDIR);
                else if(!found)
                    xdr_put_u32(w, NFS3ERR_NOENT);
                else
                {
                    xdr_put_u32(w, NFS3_OK);
                    PutFh(w, found);
                    PostOp(w, found);
                }

                PostOp(w, id);
                return true;
            }
            case NFS3PROC_READLINK:
                xdr_put_u32(w, n.type == NF3LNK ? NFS3_OK : NFS3ERR_INVAL);
                PostOp(w, id);

                if(n.type == NF3LNK) xdr_put_string(w, n.data.c_str());

                return true;
            case NFS3PROC_READ:
            {
                uint64_t offset = xdr_get_u64(r);
                uint32_t count  = xdr_get_u32(r);

                if(!May(cred, id, 4))
                {
                    xdr_put_u32(w, NFS3ERR_ACCES);
                    PostOp(w, id);
                    return true;
                }

                std::string part = offset < n.data.size() ? n.data.substr(offset, count) : "";

                xdr_put_u32(w, NFS3_OK);
                PostOp(w, id);
                xdr_put_u32(w, (uint32_t)part.size());
                xdr_put_bool(w, offset + part.size() >= n.data.size());
                xdr_put_opaque(w, part.data(), part.size());
                return true;
            }
            case NFS3PROC_WRITE:
            {
                uint64_t       offset = xdr_get_u64(r);
                uint32_t       count  = xdr_get_u32(r);
                uint32_t       stable = xdr_get_u32(r);
                size_t         length = 0;
                const uint8_t *data   = xdr_get_opaque(r, 1u << 20, &length);

                (void)count;

                if(!May(cred, id, 2))
                {
                    xdr_put_u32(w, NFS3ERR_ACCES);
                    Wcc(w, id);
                    return true;
                }

                if(n.data.size() < offset + length) n.data.resize(offset + length);

                std::memcpy(&n.data[offset], data, length);
                Touch(id);

                if(stable == NFS3_UNSTABLE)
                {
                    unstable_writes++;
                    unstable[id] += std::string((const char *)data, length);
                }
                else
                    file_sync_writes++;

                xdr_put_u32(w, NFS3_OK);
                Wcc(w, id);
                xdr_put_u32(w, (uint32_t)length);
                xdr_put_u32(w, stable == NFS3_UNSTABLE ? NFS3_UNSTABLE : NFS3_FILE_SYNC);
                xdr_put_fixed(w, verifier, 8);
                return true;
            }
            case NFS3PROC_CREATE:
            case NFS3PROC_MKDIR:
            {
                std::string name = Name(r);
                uint32_t    how  = procedure == NFS3PROC_CREATE ? xdr_get_u32(r) : NFS3_UNCHECKED;
                nfs3_sattr  s;

                if(how == NFS3_EXCLUSIVE)
                    xdr_skip(r, 8);
                else
                    GetSattr(r, &s);

                uint32_t status = NFS3_OK;

                if(!May(cred, id, 3))
                    status = NFS3ERR_ACCES;
                else if(Child(id, name) && (how != NFS3_UNCHECKED || procedure == NFS3PROC_MKDIR))
                    status = NFS3ERR_EXIST;

                xdr_put_u32(w, status);

                if(status != NFS3_OK)
                {
                    Wcc(w, id);
                    return true;
                }

                uint64_t made = Child(id, name);

                if(!made)
                    made = Add(id, name, procedure == NFS3PROC_MKDIR ? NF3DIR : NF3REG, s.set_mode ? s.mode : 0644, "",
                               cred.uid, cred.gid);

                xdr_put_bool(w, true);
                PutFh(w, made);
                PostOp(w, made);
                Wcc(w, id);
                return true;
            }
            case NFS3PROC_REMOVE:
            case NFS3PROC_RMDIR:
            {
                std::string name   = Name(r);
                uint64_t    found  = Child(id, name);
                uint32_t    status = NFS3_OK;

                if(!found)
                    status = NFS3ERR_NOENT;
                else if(!May(cred, id, 3))
                    status = NFS3ERR_ACCES;
                else if(procedure == NFS3PROC_RMDIR && nodes[found].type != NF3DIR)
                    status = NFS3ERR_NOTDIR;
                else if(procedure == NFS3PROC_REMOVE && nodes[found].type == NF3DIR)
                    status = NFS3ERR_ISDIR;
                else if(procedure == NFS3PROC_RMDIR && !nodes[found].children.empty())
                    status = NFS3ERR_NOTEMPTY;

                if(status == NFS3_OK)
                {
                    Remove(id, name);
                    nodes.erase(found);
                }

                xdr_put_u32(w, status);
                Wcc(w, id);
                return true;
            }
            case NFS3PROC_RENAME:
            {
                std::string from_name = Name(r);
                uint64_t    to        = GetFh(r);
                std::string to_name   = Name(r);
                uint64_t    found     = Child(id, from_name);
                uint32_t    status    = NFS3_OK;

                if(!found)
                    status = NFS3ERR_NOENT;
                else if(!nodes.count(to))
                    status = NFS3ERR_STALE;
                else if(!May(cred, id, 3) || !May(cred, to, 3))
                    status = NFS3ERR_ACCES;

                if(status == NFS3_OK)
                {
                    uint64_t replaced = Child(to, to_name);

                    Remove(id, from_name);

                    if(replaced && replaced != found)
                    {
                        Remove(to, to_name);
                        nodes.erase(replaced);
                    }

                    nodes[to].children.emplace_back(to_name, found);
                    nodes[found].parent = to;
                    Touch(to);
                }

                xdr_put_u32(w, status);
                Wcc(w, id);
                Wcc(w, to);
                return true;
            }
            case NFS3PROC_READDIR:
            case NFS3PROC_READDIRPLUS:
            {
                bool plus = procedure == NFS3PROC_READDIRPLUS;

                if(plus && !readdirplus)
                {
                    xdr_put_u32(w, NFS3ERR_NOTSUPP);
                    PostOp(w, id);
                    return true;
                }

                uint64_t cookie = xdr_get_u64(r);

                xdr_skip(r, 8);

                if(n.type != NF3DIR)
                {
                    xdr_put_u32(w, NFS3ERR_NOTDIR);
                    PostOp(w, id);
                    return true;
                }

                xdr_put_u32(w, NFS3_OK);
                PostOp(w, id);
                xdr_put_fixed(w, "verifier", 8);

                // "." and ".." first, as servers give them; cookies count from them.
                std::vector<std::pair<std::string, uint64_t>> all{
                    { ".",                       id},
                    {"..", n.parent ? n.parent : id}
                };

                all.insert(all.end(), n.children.begin(), n.children.end());

                uint64_t at = cookie;

                for(unsigned sent = 0; at < all.size() && sent < per_reply; at++, sent++)
                {
                    xdr_put_bool(w, true);
                    xdr_put_u64(w, all[at].second);
                    xdr_put_string(w, all[at].first.c_str());
                    xdr_put_u64(w, at + 1);

                    if(plus)
                    {
                        PostOp(w, all[at].second);
                        xdr_put_bool(w, true);
                        PutFh(w, all[at].second);
                    }
                }

                xdr_put_bool(w, false);
                xdr_put_bool(w, at >= all.size());
                return true;
            }
            case NFS3PROC_FSSTAT:
                xdr_put_u32(w, NFS3_OK);
                PostOp(w, id);
                xdr_put_u64(w, 100ull << 20);
                xdr_put_u64(w, 60ull << 20);
                xdr_put_u64(w, 40ull << 20);
                xdr_put_u64(w, 1000);
                xdr_put_u64(w, 600);
                xdr_put_u64(w, 400);
                xdr_put_u32(w, 0);
                return true;
            case NFS3PROC_FSINFO:
                xdr_put_u32(w, NFS3_OK);
                PostOp(w, id);
                xdr_put_u32(w, 8192);  // rtmax: a large file takes several READs.
                xdr_put_u32(w, 8192);
                xdr_put_u32(w, 4096);
                xdr_put_u32(w, 8192);  // wtmax.
                xdr_put_u32(w, 8192);
                xdr_put_u32(w, 4096);
                xdr_put_u32(w, 8192);
                xdr_put_u64(w, ~0ull);
                xdr_put_u32(w, 0);
                xdr_put_u32(w, 1);
                xdr_put_u32(w, FSF3_SYMLINK | FSF3_HOMOGENEOUS | FSF3_CANSETTIME);
                return true;
            case NFS3PROC_COMMIT:
                commits++;
                unstable.erase(id);
                xdr_put_u32(w, NFS3_OK);
                Wcc(w, id);
                xdr_put_fixed(w, verifier, 8);
                return true;
            default:
                return false;
        }
    }
};

#endif  // DOS64_TESTS_NFS_FAKE_NFS_SERVER_H
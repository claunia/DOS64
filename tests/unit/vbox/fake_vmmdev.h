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
 * @file fake_vmmdev.h
 * @brief A fake VirtualBox VMM device with the shared folders service, for VBOXSF.IFS's tests.
 *
 * It reads the requests the driver builds in its device memory, given by the physical address the driver writes to
 * the request port, as VirtualBox does: generic requests, HGCM's connect, disconnect and 64-bit calls, their buffers
 * by page lists, which it checks; it can finish HGCM calls later, as VirtualBox may. Its folders are trees in memory,
 * names kept with their case, as a Unix host keeps them, or with 8.3 names as a Windows host gives them.
 */

#ifndef DOS64_TESTS_FAKE_VMMDEV_H
#define DOS64_TESTS_FAKE_VMMDEV_H

#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

extern "C"
{
#include "shfl.h"
#include "vmmdev.h"
}

class FakeVmmdev
{
public:
    struct Node
    {
        bool        directory = false;
        std::string data;
        uint32_t    mode     = 0;  ///< IPRT's: DOS bits and permissions; the type is added from directory.
        int64_t     modified = 1766577600ll * 1000000000;  ///< 2025-12-24 12:00:00 UTC.
        int64_t     created  = 1766577600ll * 1000000000;
        std::string short_name;  ///< A Windows host's 8.3 name.
    };

    struct Folder
    {
        std::string                 name;
        std::string                 mount_point;
        bool                        automount = false;
        bool                        writable  = true;
        std::map<std::string, Node> nodes;  ///< By path below the folder, '\' between names, "" the root.
    };

    struct Handle
    {
        uint32_t    root;
        std::string path;
        uint32_t    flags;
        bool        listed = false;
    };

    std::vector<Folder>                                               folders;
    std::map<uint64_t, Handle>                                        handles;
    std::set<uint32_t>                                                mapped;
    std::vector<std::string>                                          calls;  ///< "CREATE \\Sub Dir", "LIST", ...
    std::map<std::string, std::vector<std::pair<uint64_t, uint64_t>>> locks;  ///< By folder and path.

    uint8_t *memory   = nullptr;  ///< The driver's device memory, and its physical address.
    uint64_t physical = 0;
    size_t   size     = 0;

    bool     reported    = false;
    bool     utf8        = false;
    bool     async       = false;  ///< HGCM calls answered with VINF_HGCM_ASYNC_EXECUTE.
    bool     no_locks    = false;  ///< SHFL_FN_LOCK not implemented.
    uint32_t features    = VMMDEV_HVF_PAGE_LIST;
    uint32_t delimiter   = 0;
    uint32_t list_limit  = 0;  ///< Entries one SHFL_FN_LIST gives at most; 0 for as many as fit.
    uint64_t next_handle = 0x100;
    uint32_t requests    = 0;

    FakeVmmdev()
    {
        Folder folder;

        folder.name        = "Projects";
        folder.mount_point = "P:";
        folder.automount   = true;
        folder.nodes[""]   = Dir();
        folders.push_back(folder);

        Folder ro;

        ro.name      = "ReadOnly";
        ro.writable  = false;
        ro.nodes[""] = Dir();
        folders.push_back(ro);
    }

    static Node Dir()
    {
        Node n;

        n.directory = true;
        n.mode      = 0755 | SHFL_DOS_DIRECTORY;
        return n;
    }

    static Node File(const std::string &data, uint32_t dos = SHFL_DOS_ARCHIVED, uint32_t permissions = 0644)
    {
        Node n;

        n.data = data;
        n.mode = permissions | dos;
        return n;
    }

    Folder &Projects() { return folders[0]; }

    size_t Count(const std::string &call) const
    {
        size_t n = 0;

        for(const std::string &c : calls)
            if(c == call) n++;

        return n;
    }

    /** What the driver's write to the request port does. */
    void Submit(uint32_t address)
    {
        requests++;

        uint8_t *request = At(address, sizeof(vmmdev_header));

        if(!request) return;

        vmmdev_header *h = (vmmdev_header *)request;

        if(h->version != VMMDEV_REQUEST_VERSION)
        {
            h->rc = VERR_VERSION_MISMATCH;
            return;
        }

        if(h->type != VMMDEV_REPORT_GUEST_INFO && h->type != VMMDEV_GET_HOST_VERSION && !reported)
        {
            h->rc = VERR_NOT_SUPPORTED;
            return;
        }

        switch(h->type)
        {
            case VMMDEV_REPORT_GUEST_INFO:
            {
                vmmdev_guest_info *r = (vmmdev_guest_info *)request;

                reported = r->interface_version == VMMDEV_VERSION && r->os_type == VMMDEV_OS_DOS;
                h->rc    = reported ? VINF_SUCCESS : VERR_VERSION_MISMATCH;
                return;
            }
            case VMMDEV_GET_HOST_VERSION:
            {
                vmmdev_host_version *r = (vmmdev_host_version *)request;

                r->major    = 7;
                r->minor    = 2;
                r->build    = 22;
                r->revision = 175245;
                r->features = features;
                h->rc       = VINF_SUCCESS;
                return;
            }
            case VMMDEV_HGCM_CONNECT:
            {
                vmmdev_hgcm_connect *r = (vmmdev_hgcm_connect *)request;

                r->header.result = r->location == VMMDEV_HGCM_LOCATION_HOST && !std::strcmp(r->service, SHFL_SERVICE)
                                       ? VINF_SUCCESS
                                       : VERR_HGCM_SERVICE_NOT_FOUND;
                r->client        = 7;
                calls.push_back("CONNECT");
                Finish(&r->header);
                return;
            }
            case VMMDEV_HGCM_DISCONNECT:
            {
                vmmdev_hgcm_disconnect *r = (vmmdev_hgcm_disconnect *)request;

                r->header.result = r->client == 7 ? VINF_SUCCESS : VERR_INVALID_PARAMETER;
                calls.push_back("DISCONNECT");
                Finish(&r->header);
                return;
            }
            case VMMDEV_HGCM_CALL64:
                Call(request);
                return;
            default:
                h->rc = VERR_NOT_IMPLEMENTED;
                return;
        }
    }

private:
    uint8_t *At(uint64_t address, size_t length)
    {
        if(address < physical || address - physical > size || length > size - (address - physical)) return nullptr;

        return memory + (address - physical);
    }

    void Finish(vmmdev_hgcm_header *h)
    {
        h->header.rc = async ? VINF_HGCM_ASYNC_EXECUTE : VINF_SUCCESS;
        h->flags |= VMMDEV_HGCM_DONE;
    }

    /** A parameter's buffer, as its page list describes it: nullptr when the list is broken. */
    uint8_t *Buffer(uint8_t *request, const hgcm_parameter &p, uint32_t *length)
    {
        *length = 0;

        if(p.type != HGCM_PARAMETER_PAGE_LIST) return nullptr;

        *length = p.u.page_list.size;

        if(!p.u.page_list.size) return nullptr;

        hgcm_page_list *list = (hgcm_page_list *)(request + p.u.page_list.offset);

        if(!list->count || list->first_offset >= VMMDEV_PAGE_SIZE ||
           (uint64_t)list->first_offset + p.u.page_list.size > (uint64_t)list->count * VMMDEV_PAGE_SIZE)
            return nullptr;

        // The pages must follow each other in the device memory, as the driver's are.
        for(uint16_t i = 0; i < list->count; i++)
            if(list->pages[i] != list->pages[0] + (uint64_t)i * VMMDEV_PAGE_SIZE ||
               (list->pages[i] & (VMMDEV_PAGE_SIZE - 1)))
                return nullptr;

        return At(list->pages[0] + list->first_offset, p.u.page_list.size);
    }

    std::string String(uint8_t *request, const hgcm_parameter &p)
    {
        uint32_t length;
        uint8_t *data = Buffer(request, p, &length);

        if(!data || length < sizeof(shfl_string)) return "\x01";

        shfl_string s;

        std::memcpy(&s, data, sizeof(s));

        if(s.length > length - sizeof(s) || s.length >= s.size) return "\x01";

        return std::string((const char *)data + sizeof(s), s.length);
    }

    static void PutString(uint8_t *data, uint32_t length, const std::string &text)
    {
        shfl_string s;

        std::memcpy(&s, data, sizeof(s));

        if(text.size() + 1 > s.size || sizeof(s) + text.size() + 1 > length) return;

        s.length = (uint16_t)text.size();
        std::memcpy(data, &s, sizeof(s));
        std::memcpy(data + sizeof(s), text.c_str(), text.size() + 1);
    }

    Folder *FolderOf(uint32_t root) { return mapped.count(root) && root < folders.size() ? &folders[root] : nullptr; }

    /** A path the driver gave, "\dir\name", as a key: "dir\name". */
    static std::string Key(const std::string &path) { return path.empty() || path[0] != '\\' ? path : path.substr(1); }

    static std::string Parent(const std::string &key)
    {
        size_t cut = key.rfind('\\');

        return cut == std::string::npos ? std::string() : key.substr(0, cut);
    }

    static std::string Name(const std::string &key)
    {
        size_t cut = key.rfind('\\');

        return cut == std::string::npos ? key : key.substr(cut + 1);
    }

    static uint32_t ModeOf(const Node &n) { return n.mode | (n.directory ? SHFL_TYPE_DIRECTORY : SHFL_TYPE_FILE); }

    static void InfoOf(const Node &n, shfl_object_info *info)
    {
        std::memset(info, 0, sizeof(*info));
        info->size              = n.directory ? 0 : (int64_t)n.data.size();
        info->allocated         = info->size;
        info->modification_time = n.modified;
        info->access_time       = n.modified;
        info->change_time       = n.modified;
        info->birth_time        = n.created;
        info->mode              = ModeOf(n);
        info->additional        = SHFL_ATTR_ADD_NOTHING;
    }

    void Call(uint8_t *request)
    {
        vmmdev_hgcm_call *call = (vmmdev_hgcm_call *)request;
        hgcm_parameter   *p    = (hgcm_parameter *)(call + 1);

        call->header.result = Function(request, call->function, p, call->count);
        Finish(&call->header);
    }

    int32_t Function(uint8_t *request, uint32_t function, hgcm_parameter *p, uint32_t count)
    {
        switch(function)
        {
            case SHFL_FN_SET_UTF8:
                calls.push_back("SET_UTF8");
                utf8 = true;
                return count == 0 ? VINF_SUCCESS : VERR_INVALID_PARAMETER;
            case SHFL_FN_QUERY_MAPPINGS:
            {
                calls.push_back("QUERY_MAPPINGS");

                if(count != 3 || p[0].type != HGCM_PARAMETER_32BIT) return VERR_INVALID_PARAMETER;

                uint32_t length;
                uint8_t *data = Buffer(request, p[2], &length);
                uint32_t n    = 0;

                for(uint32_t i = 0; i < folders.size(); i++)
                {
                    if((p[0].u.value32 & SHFL_MF_AUTOMOUNT) && !folders[i].automount) continue;

                    if(n < p[1].u.value32 && data && (n + 1) * sizeof(shfl_mapping) <= length)
                    {
                        shfl_mapping m = {1, i};

                        std::memcpy(data + n * sizeof(m), &m, sizeof(m));
                    }

                    n++;
                }

                p[1].u.value32 = n;
                return VINF_SUCCESS;
            }
            case SHFL_FN_QUERY_MAP_NAME:
            {
                uint32_t length;
                uint8_t *data = Buffer(request, p[1], &length);

                if(count != 2 || p[0].u.value32 >= folders.size() || !data) return VERR_INVALID_PARAMETER;

                PutString(data, length, folders[p[0].u.value32].name);
                return VINF_SUCCESS;
            }
            case SHFL_FN_QUERY_MAP_INFO:
            {
                uint32_t length, mount_length;
                uint8_t *data  = Buffer(request, p[1], &length);
                uint8_t *mount = Buffer(request, p[2], &mount_length);

                if(count != 5 || p[0].u.value32 >= folders.size() || !data || !mount ||
                   p[3].type != HGCM_PARAMETER_64BIT)
                    return VERR_INVALID_PARAMETER;

                const Folder &f = folders[p[0].u.value32];

                PutString(data, length, f.name);
                PutString(mount, mount_length, f.mount_point);
                p[3].u.value64 = (f.writable ? SHFL_MIF_WRITABLE : 0) | (f.automount ? SHFL_MIF_AUTO_MOUNT : 0);
                p[4].u.value32 = 1;
                return VINF_SUCCESS;
            }
            case SHFL_FN_MAP_FOLDER:
            {
                std::string name = String(request, p[0]);

                calls.push_back("MAP_FOLDER " + name);

                if(count != 4 || !utf8) return VERR_INVALID_PARAMETER;

                delimiter = p[2].u.value32;

                // VirtualBox finds folders by name without regard to case.
                for(uint32_t i = 0; i < folders.size(); i++)
                    if(strcasecmp(folders[i].name.c_str(), name.c_str()) == 0)
                    {
                        mapped.insert(i);
                        p[1].u.value32 = i;
                        return VINF_SUCCESS;
                    }

                return VERR_FILE_NOT_FOUND;
            }
            case SHFL_FN_UNMAP_FOLDER:
                calls.push_back("UNMAP_FOLDER");
                return mapped.erase(p[0].u.value32) ? VINF_SUCCESS : VERR_INVALID_PARAMETER;
            case SHFL_FN_CREATE:
                return Create(request, p, count);
            case SHFL_FN_CLOSE:
                calls.push_back("CLOSE");
                return handles.erase(p[1].u.value64) ? VINF_SUCCESS : VERR_INVALID_HANDLE;
            case SHFL_FN_READ:
            case SHFL_FN_WRITE:
                return ReadWrite(request, function == SHFL_FN_WRITE, p);
            case SHFL_FN_LIST:
                return List(request, p, count);
            case SHFL_FN_INFORMATION:
                return Information(request, p);
            case SHFL_FN_REMOVE:
                return Remove(request, p);
            case SHFL_FN_RENAME:
                return Rename(request, p);
            case SHFL_FN_FLUSH:
                calls.push_back("FLUSH");
                return handles.count(p[1].u.value64) ? VINF_SUCCESS : VERR_INVALID_HANDLE;
            case SHFL_FN_LOCK:
                return Lock(p);
            default:
                return VERR_NOT_IMPLEMENTED;
        }
    }

    int32_t Create(uint8_t *request, hgcm_parameter *p, uint32_t count)
    {
        Folder     *f    = FolderOf(p[0].u.value32);
        std::string path = String(request, p[1]);
        uint32_t    length;
        uint8_t    *data = Buffer(request, p[2], &length);

        calls.push_back("CREATE " + path);

        if(count != 3 || !f || !data || length < sizeof(shfl_create_parms) || delimiter != '\\')
            return VERR_INVALID_PARAMETER;

        shfl_create_parms parms;

        std::memcpy(&parms, data, sizeof(parms));
        parms.handle = SHFL_HANDLE_NIL;

        std::string key    = Key(path);
        auto        found  = f->nodes.find(key);
        bool        exists = found != f->nodes.end();
        uint32_t    flags  = parms.flags;

        auto done = [&](int32_t rc)
        {
            std::memcpy(data, &parms, sizeof(parms));
            return rc;
        };

        if(!f->nodes.count(Parent(key)) || !f->nodes[Parent(key)].directory)
        {
            parms.result = SHFL_PATH_NOT_FOUND;
            return done(VINF_SUCCESS);
        }

        if(flags & SHFL_CF_LOOKUP)
        {
            parms.result = exists ? SHFL_FILE_EXISTS : SHFL_FILE_NOT_FOUND;

            if(exists) InfoOf(found->second, &parms.info);

            return done(VINF_SUCCESS);
        }

        bool wants_write = flags & SHFL_CF_ACCESS_WRITE;

        if(exists)
        {
            Node &n = found->second;

            if((flags & 0xF0) == SHFL_CF_ACT_FAIL_IF_EXISTS)
            {
                parms.result = SHFL_FILE_EXISTS;
                InfoOf(n, &parms.info);
                return done(VINF_SUCCESS);
            }

            if(n.directory != bool(flags & SHFL_CF_DIRECTORY))
                return done(n.directory ? VERR_IS_A_DIRECTORY : VERR_NOT_A_DIRECTORY);

            if(wants_write && (!f->writable || (n.mode & SHFL_DOS_READONLY))) return done(VERR_ACCESS_DENIED);

            if((flags & 0xF0) == SHFL_CF_ACT_OVERWRITE_IF_EXISTS || (flags & 0xF0) == SHFL_CF_ACT_REPLACE_IF_EXISTS)
                n.data.clear();

            parms.result = SHFL_FILE_EXISTS;
            InfoOf(n, &parms.info);
        }
        else
        {
            if(flags & SHFL_CF_ACT_FAIL_IF_NEW)
            {
                parms.result = SHFL_FILE_NOT_FOUND;
                return done(VINF_SUCCESS);
            }

            if(!f->writable) return done(VERR_WRITE_PROTECT);

            Node n;

            n.directory   = flags & SHFL_CF_DIRECTORY;
            n.mode        = parms.info.mode & ~SHFL_TYPE_MASK;
            f->nodes[key] = n;
            parms.result  = SHFL_FILE_CREATED;
            calls.push_back("MODE " + std::to_string(parms.info.mode));
            InfoOf(n, &parms.info);
        }

        parms.handle          = next_handle++;
        handles[parms.handle] = Handle{p[0].u.value32, key, flags};
        return done(VINF_SUCCESS);
    }

    Node *NodeOf(uint32_t root, uint64_t handle, Handle **out = nullptr)
    {
        auto    h = handles.find(handle);
        Folder *f = FolderOf(root);

        if(h == handles.end() || !f || h->second.root != root || !f->nodes.count(h->second.path)) return nullptr;

        if(out) *out = &h->second;

        return &f->nodes[h->second.path];
    }

    int32_t ReadWrite(uint8_t *request, bool write, hgcm_parameter *p)
    {
        Handle  *h;
        Node    *n = NodeOf(p[0].u.value32, p[1].u.value64, &h);
        uint32_t length;
        uint8_t *data = Buffer(request, p[4], &length);

        calls.push_back(write ? "WRITE" : "READ");

        if(!n || n->directory) return VERR_INVALID_HANDLE;

        uint64_t offset = p[2].u.value64;
        uint32_t wanted = p[3].u.value32 < length ? p[3].u.value32 : length;

        if(write)
        {
            if(!(h->flags & SHFL_CF_ACCESS_WRITE)) return VERR_ACCESS_DENIED;

            if(n->data.size() < offset + wanted) n->data.resize(offset + wanted, '\0');

            if(wanted) std::memcpy(&n->data[offset], data, wanted);

            n->modified += 1000000000;
            p[3].u.value32 = wanted;
            return VINF_SUCCESS;
        }

        if(!(h->flags & SHFL_CF_ACCESS_READ)) return VERR_ACCESS_DENIED;

        uint32_t got = offset >= n->data.size() ? 0 : (uint32_t)std::min<uint64_t>(wanted, n->data.size() - offset);

        if(got) std::memcpy(data, n->data.data() + offset, got);

        p[3].u.value32 = got;
        return VINF_SUCCESS;
    }

    int32_t List(uint8_t *request, hgcm_parameter *p, uint32_t count)
    {
        Handle  *h;
        Node    *n = NodeOf(p[0].u.value32, p[1].u.value64, &h);
        uint32_t length;
        uint8_t *data = Buffer(request, p[5], &length);

        calls.push_back("LIST");

        if(count != 8 || !n || !n->directory || !data) return VERR_INVALID_PARAMETER;

        Folder                  &f     = folders[h->root];
        std::vector<std::string> names = {".", ".."};

        for(auto &[key, node] : f.nodes)
            if(!key.empty() && Parent(key) == h->path) names.push_back(Name(key));

        // Where the last call stopped: kept with the handle by how many were given.
        size_t start = h->listed ? names.size() : 0;

        for(auto &[k, v] : listed_at)
            if(k == p[1].u.value64) start = v;

        size_t   at = 0, given = 0, i = start;
        uint32_t limit = list_limit ? list_limit : UINT32_MAX;

        for(; i < names.size() && given < limit; i++)
        {
            std::string key  = names[i] == "."    ? h->path
                               : names[i] == ".." ? Parent(h->path)
                                                  : (h->path.empty() ? names[i] : h->path + "\\" + names[i]);
            Node       &node = f.nodes[key];
            size_t      need = sizeof(shfl_dir_info) + names[i].size() + 1;

            if(at + need > length) break;

            shfl_dir_info d;

            std::memset(&d, 0, sizeof(d));
            InfoOf(node, &d.info);

            if(!node.short_name.empty() && names[i] != "." && names[i] != "..")
            {
                d.short_length = (uint16_t)node.short_name.size();

                for(size_t c = 0; c < node.short_name.size() && c < 14; c++) d.short_name[c] = node.short_name[c];
            }

            d.name.size   = (uint16_t)(names[i].size() + 1);
            d.name.length = (uint16_t)names[i].size();
            std::memcpy(data + at, &d, sizeof(d));
            std::memcpy(data + at + sizeof(d), names[i].c_str(), names[i].size() + 1);
            at += need;
            given++;
        }

        listed_at[p[1].u.value64] = i;

        if(!given) return VERR_NO_MORE_FILES;

        p[3].u.value32 = (uint32_t)at;
        p[6].u.value32 = i < names.size();
        p[7].u.value32 = (uint32_t)given;
        return VINF_SUCCESS;
    }

    int32_t Information(uint8_t *request, hgcm_parameter *p)
    {
        Handle  *h;
        Node    *n = NodeOf(p[0].u.value32, p[1].u.value64, &h);
        uint32_t length;
        uint8_t *data  = Buffer(request, p[4], &length);
        uint32_t flags = p[2].u.value32;

        if(!n || !data) return VERR_INVALID_PARAMETER;

        if(flags == (SHFL_INFO_GET | SHFL_INFO_VOLUME))
        {
            shfl_volume_info v;

            calls.push_back("VOLUME");
            std::memset(&v, 0, sizeof(v));
            v.total_bytes      = 100ll << 30;
            v.available_bytes  = 40ll << 30;
            v.bytes_per_unit   = 4096;
            v.bytes_per_sector = 512;
            v.serial           = 0x12345678;
            std::memcpy(data, &v, std::min<size_t>(sizeof(v), length));
            p[3].u.value32 = sizeof(v);
            return VINF_SUCCESS;
        }

        shfl_object_info info;

        std::memcpy(&info, data, std::min<size_t>(sizeof(info), length));

        if(flags == (SHFL_INFO_SET | SHFL_INFO_SIZE))
        {
            calls.push_back("SET_SIZE " + std::to_string(info.size));
            n->data.resize((size_t)info.size, '\0');
        }
        else if(flags == (SHFL_INFO_SET | SHFL_INFO_FILE))
        {
            calls.push_back("SET_FILE " + std::to_string(info.mode));

            if(info.mode) n->mode = info.mode & ~SHFL_TYPE_MASK;

            if(info.modification_time) n->modified = info.modification_time;

            if(info.birth_time) n->created = info.birth_time;
        }
        else if(flags != (SHFL_INFO_GET | SHFL_INFO_FILE))
            return VERR_INVALID_PARAMETER;

        InfoOf(*n, &info);
        std::memcpy(data, &info, std::min<size_t>(sizeof(info), length));
        p[3].u.value32 = sizeof(info);
        return VINF_SUCCESS;
    }

    int32_t Remove(uint8_t *request, hgcm_parameter *p)
    {
        Folder     *f    = FolderOf(p[0].u.value32);
        std::string path = String(request, p[1]);
        std::string key  = Key(path);

        calls.push_back("REMOVE " + path);

        if(!f || !f->nodes.count(key) || key.empty()) return VERR_FILE_NOT_FOUND;

        if(!f->writable) return VERR_WRITE_PROTECT;

        Node &n = f->nodes[key];

        if(n.directory != bool(p[2].u.value32 & SHFL_REMOVE_DIR))
            return n.directory ? VERR_IS_A_DIRECTORY : VERR_NOT_A_DIRECTORY;

        for(auto &[k, v] : f->nodes)
            if(Parent(k) == key && !k.empty()) return VERR_DIR_NOT_EMPTY;

        f->nodes.erase(key);
        return VINF_SUCCESS;
    }

    int32_t Rename(uint8_t *request, hgcm_parameter *p)
    {
        Folder     *f    = FolderOf(p[0].u.value32);
        std::string from = Key(String(request, p[1])), to = Key(String(request, p[2]));

        calls.push_back("RENAME " + from + " " + to);

        if(!f || !f->nodes.count(from)) return VERR_FILE_NOT_FOUND;

        if(!f->writable) return VERR_WRITE_PROTECT;

        if(f->nodes.count(to)) return VERR_ALREADY_EXISTS;

        if(!f->nodes.count(Parent(to))) return VERR_PATH_NOT_FOUND;

        std::map<std::string, Node> moved;

        for(auto it = f->nodes.begin(); it != f->nodes.end();)
            if(it->first == from || it->first.rfind(from + "\\", 0) == 0)
            {
                moved[to + it->first.substr(from.size())] = it->second;
                it                                        = f->nodes.erase(it);
            }
            else
                ++it;

        f->nodes.insert(moved.begin(), moved.end());
        return VINF_SUCCESS;
    }

    int32_t Lock(hgcm_parameter *p)
    {
        Handle *h;
        Node   *n = NodeOf(p[0].u.value32, p[1].u.value64, &h);

        calls.push_back("LOCK " + std::to_string(p[4].u.value32));

        if(no_locks) return VERR_NOT_IMPLEMENTED;

        if(!n) return VERR_INVALID_HANDLE;

        auto    &ranges = locks[std::to_string(h->root) + ":" + h->path];
        uint64_t start = p[2].u.value64, length = p[3].u.value64;

        if((p[4].u.value32 & 3) == SHFL_LOCK_CANCEL)
        {
            for(auto it = ranges.begin(); it != ranges.end(); ++it)
                if(it->first == start && it->second == length)
                {
                    ranges.erase(it);
                    return VINF_SUCCESS;
                }

            return VERR_FILE_NOT_LOCKED;
        }

        for(auto &r : ranges)
            if(start < r.first + r.second && r.first < start + length) return VERR_FILE_LOCK_VIOLATION;

        ranges.emplace_back(start, length);
        return VINF_SUCCESS;
    }

    std::map<uint64_t, size_t> listed_at;
};

#endif  // DOS64_TESTS_FAKE_VMMDEV_H
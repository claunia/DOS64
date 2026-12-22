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
 * @file io_host.cpp
 * @brief The host's side of RBASIC's files for its unit tests: rbio_host's callbacks on a temporary directory.
 */

#include "io_host.h"

#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace rbio_test
{
namespace
{
struct HostFile
{
    FILE    *fp;
    unsigned access;
};

struct Search
{
    std::vector<rbio_dirent> entries;
    size_t                   next = 0;
};

struct Lock
{
    void    *handle;
    fs::path path;
    uint64_t pos, len;
};

std::vector<Lock> locks;

Host *self(void *ctx) { return static_cast<Host *>(ctx); }

std::string upper(std::string s)
{
    for(auto &c : s) c = (char)toupper((unsigned char)c);
    return s;
}

/** The components of a DOS path from the root, resolved against the current directory. */
bool components(const Host *h, const std::string &name, std::vector<std::string> &out)
{
    std::string p = name;
    if(p.size() >= 2 && p[1] == ':')
    {
        if(toupper((unsigned char)p[0]) != 'C') return false;
        p = p.substr(2);
    }
    out.clear();
    if(p.empty() || (p[0] != '\\' && p[0] != '/'))
    {
        std::stringstream cwd(h->cwd);
        std::string       part;
        while(std::getline(cwd, part, '\\'))
            if(!part.empty()) out.push_back(part);
    }
    std::string part;
    for(size_t i = 0; i <= p.size(); i++)
    {
        if(i == p.size() || p[i] == '\\' || p[i] == '/')
        {
            if(part == "..")
            {
                if(!out.empty()) out.pop_back();
            }
            else if(!part.empty() && part != ".")
                out.push_back(upper(part));
            part.clear();
        }
        else
            part += p[i];
    }
    return true;
}

int open_cb(void *ctx, const char *path, unsigned access, rbio_create create, rbio_share, void **handle)
{
    fs::path p = self(ctx)->map(path);
    if(!fs::exists(p.parent_path())) return RB_ERR_PATH_NOT_FOUND;
    if(fs::is_directory(p)) return RB_ERR_PATH_FILE_ACCESS;
    bool exists = fs::exists(p);
    if(!exists && create == RBIO_OPEN_EXISTING) return RB_ERR_FILE_NOT_FOUND;
    if((access & RBIO_ACCESS_WRITE) && exists && ::access(p.c_str(), W_OK) != 0) return RB_ERR_PATH_FILE_ACCESS;
    FILE *fp;
    if(create == RBIO_CREATE || !exists)
        fp = fopen(p.c_str(), "w+b");
    else
        fp = fopen(p.c_str(), (access & RBIO_ACCESS_WRITE) ? "r+b" : "rb");
    if(fp == nullptr) return RB_ERR_PATH_FILE_ACCESS;
    *handle = new HostFile{fp, access};
    return RB_OK;
}

int close_cb(void *, void *handle)
{
    auto *f = static_cast<HostFile *>(handle);
    locks.erase(std::remove_if(locks.begin(), locks.end(), [&](const Lock &l) { return l.handle == handle; }),
                locks.end());
    fclose(f->fp);
    delete f;
    return RB_OK;
}

int read_cb(void *, void *handle, uint64_t pos, void *buf, size_t len, size_t *got)
{
    auto *f = static_cast<HostFile *>(handle);
    if(fseeko(f->fp, (off_t)pos, SEEK_SET) != 0) return RB_ERR_DEVICE_IO;
    *got = fread(buf, 1, len, f->fp);
    return RB_OK;
}

int write_cb(void *, void *handle, uint64_t pos, const void *buf, size_t len)
{
    auto *f = static_cast<HostFile *>(handle);
    if(!(f->access & RBIO_ACCESS_WRITE)) return RB_ERR_PATH_FILE_ACCESS;
    fseeko(f->fp, 0, SEEK_END);
    off_t end = ftello(f->fp);
    /* A file grows with zeros up to where it is written. */
    while((uint64_t)end < pos)
    {
        fputc(0, f->fp);
        end++;
    }
    if(fseeko(f->fp, (off_t)pos, SEEK_SET) != 0) return RB_ERR_DEVICE_IO;
    if(fwrite(buf, 1, len, f->fp) != len) return RB_ERR_DISK_FULL;
    fflush(f->fp);
    return RB_OK;
}

int size_cb(void *, void *handle, uint64_t *size)
{
    auto *f = static_cast<HostFile *>(handle);
    fflush(f->fp);
    fseeko(f->fp, 0, SEEK_END);
    *size = (uint64_t)ftello(f->fp);
    return RB_OK;
}

int lock_cb(void *, void *handle, uint64_t pos, uint64_t len, bool lock)
{
    if(lock)
    {
        for(const Lock &l : locks)
            if(pos < l.pos + l.len && l.pos < pos + len) return RB_ERR_PERMISSION_DENIED;
        locks.push_back({handle, {}, pos, len});
        return RB_OK;
    }
    for(auto it = locks.begin(); it != locks.end(); ++it)
        if(it->handle == handle && it->pos == pos && it->len == len)
        {
            locks.erase(it);
            return RB_OK;
        }
    return RB_ERR_PERMISSION_DENIED;
}

int full_path_cb(void *ctx, const char *path, char *out, size_t size)
{
    std::vector<std::string> parts;
    if(!components(self(ctx), path, parts)) return RB_ERR_BAD_FILE_NAME;
    std::string full = "C:";
    for(auto &p : parts) full += "\\" + p;
    if(full.size() >= size) return RB_ERR_BAD_FILE_NAME;
    strcpy(out, full.c_str());
    return RB_OK;
}

int remove_cb(void *ctx, const char *path)
{
    fs::path p = self(ctx)->map(path);
    if(!fs::exists(p) || fs::is_directory(p)) return RB_ERR_FILE_NOT_FOUND;
    if(::access(p.c_str(), W_OK) != 0) return RB_ERR_PATH_FILE_ACCESS;
    fs::remove(p);
    return RB_OK;
}

int rename_cb(void *ctx, const char *from, const char *to)
{
    fs::path a = self(ctx)->map(from), b = self(ctx)->map(to);
    if(!fs::exists(a)) return RB_ERR_FILE_NOT_FOUND;
    if(!fs::exists(b.parent_path())) return RB_ERR_PATH_NOT_FOUND;
    if(fs::exists(b)) return RB_ERR_FILE_ALREADY_EXISTS;
    fs::rename(a, b);
    return RB_OK;
}

int mkdir_cb(void *ctx, const char *path)
{
    fs::path p = self(ctx)->map(path);
    if(!fs::exists(p.parent_path())) return RB_ERR_PATH_NOT_FOUND;
    if(fs::exists(p)) return RB_ERR_PATH_FILE_ACCESS;
    fs::create_directory(p);
    return RB_OK;
}

int rmdir_cb(void *ctx, const char *path)
{
    fs::path p = self(ctx)->map(path);
    if(!fs::exists(p)) return RB_ERR_PATH_NOT_FOUND;
    if(!fs::is_directory(p) || !fs::is_empty(p) || p == self(ctx)->root) return RB_ERR_PATH_FILE_ACCESS;
    fs::remove(p);
    return RB_OK;
}

int chdir_cb(void *ctx, const char *path)
{
    std::vector<std::string> parts;
    if(!components(self(ctx), path, parts)) return RB_ERR_PATH_NOT_FOUND;
    fs::path p = self(ctx)->map(path);
    if(!fs::is_directory(p)) return RB_ERR_PATH_NOT_FOUND;
    std::string cwd;
    for(auto &c : parts) cwd += (cwd.empty() ? "" : "\\") + c;
    self(ctx)->cwd = cwd;
    return RB_OK;
}

int getcwd_cb(void *ctx, char drive, char *out, size_t size)
{
    if(drive != 0 && drive != 'C') return RB_ERR_DISK_NOT_READY;
    std::string cwd = "C:\\" + self(ctx)->cwd;
    if(cwd.size() >= size) return RB_ERR_BAD_FILE_NAME;
    strcpy(out, cwd.c_str());
    return RB_OK;
}

int free_space_cb(void *ctx, char, uint64_t *bytes)
{
    *bytes = self(ctx)->free_bytes;
    return RB_OK;
}

/** One part of a name (its name or its extension) against a part of a pattern, as DOS matches them. */
bool part_match(const std::string &pat, const std::string &s)
{
    size_t i = 0;
    for(; i < pat.size(); i++)
    {
        if(pat[i] == '*') return true;
        if(pat[i] == '?') continue;
        if(i >= s.size() || toupper((unsigned char)pat[i]) != toupper((unsigned char)s[i])) return false;
    }
    return i >= s.size();
}

void split(const std::string &n, std::string &name, std::string &ext)
{
    size_t dot = n == "." || n == ".." ? std::string::npos : n.rfind('.');
    name       = dot == std::string::npos ? n : n.substr(0, dot);
    ext        = dot == std::string::npos ? "" : n.substr(dot + 1);
}

bool match(const std::string &pattern, const std::string &n)
{
    std::string pn, pe, nn, ne;
    split(pattern, pn, pe);
    split(n, nn, ne);
    if(n == "." || n == "..") return pn.find_first_of("*?") != std::string::npos || pn == n;
    return part_match(pn, nn) && part_match(pe, ne);
}

int find_first_cb(void *ctx, const char *pattern, void **search, rbio_dirent *entry)
{
    std::string p   = pattern;
    size_t      cut = p.find_last_of("\\/:");
    std::string dir = cut == std::string::npos ? "" : p.substr(0, cut + 1);
    std::string pat = cut == std::string::npos ? p : p.substr(cut + 1);
    fs::path    d   = self(ctx)->map(dir.empty() ? "." : dir);
    if(!fs::is_directory(d)) return RB_ERR_PATH_NOT_FOUND;
    auto *s = new Search;
    if(d != self(ctx)->root)
        for(const char *dots : {".", ".."})
            if(match(pat, dots))
            {
                rbio_dirent e{};
                strcpy(e.name, dots);
                e.directory = true;
                s->entries.push_back(e);
            }
    std::vector<rbio_dirent> found;
    for(auto &de : fs::directory_iterator(d))
    {
        std::string n = de.path().filename().string();
        if(!match(pat, n)) continue;
        rbio_dirent e{};
        snprintf(e.name, sizeof(e.name), "%s", n.c_str());
        e.directory = de.is_directory();
        e.size      = e.directory ? 0 : (uint64_t)de.file_size();
        found.push_back(e);
    }
    std::sort(found.begin(), found.end(),
              [](const rbio_dirent &a, const rbio_dirent &b) { return strcmp(a.name, b.name) < 0; });
    s->entries.insert(s->entries.end(), found.begin(), found.end());
    if(s->entries.empty())
    {
        delete s;
        return RB_ERR_FILE_NOT_FOUND;
    }
    *entry  = s->entries[s->next++];
    *search = s;
    return RB_OK;
}

int find_next_cb(void *, void *search, rbio_dirent *entry)
{
    auto *s = static_cast<Search *>(search);
    if(s->next >= s->entries.size()) return RB_ERR_FILE_NOT_FOUND;
    *entry = s->entries[s->next++];
    return RB_OK;
}

void find_close_cb(void *, void *search) { delete static_cast<Search *>(search); }

int shell_cb(void *ctx, const char *command, const char *environment)
{
    self(ctx)->shell_commands.push_back(command);
    std::vector<std::string> env;
    for(const char *e = environment; *e; e += strlen(e) + 1) env.push_back(e);
    self(ctx)->shell_environments.push_back(env);
    return RB_OK;
}

int screen_write_cb(void *ctx, const uint8_t *data, size_t len)
{
    self(ctx)->screen.append((const char *)data, len);
    return RB_OK;
}

int screen_width_cb(void *) { return 80; }

int console_write_cb(void *ctx, const uint8_t *data, size_t len)
{
    self(ctx)->console.append((const char *)data, len);
    return RB_OK;
}

int keyboard_read_cb(void *ctx, uint8_t *c)
{
    auto &keys = self(ctx)->keys;
    if(keys.empty()) return RB_ERR_DEVICE_TIMEOUT;
    *c = keys.front();
    keys.pop_front();
    return RB_OK;
}

int printer_open_cb(void *, int port, void **handle)
{
    if(port == 3) return RB_ERR_DEVICE_UNAVAILABLE;  // A PC with two printer ports
    *handle = (void *)(intptr_t)port;
    return RB_OK;
}

int printer_write_cb(void *ctx, void *, const uint8_t *data, size_t len)
{
    self(ctx)->printer.append((const char *)data, len);
    return RB_OK;
}

int printer_close_cb(void *, void *) { return RB_OK; }

int com_open_cb(void *ctx, int port, const rbio_com_options *options, void **handle)
{
    if(port != 1) return RB_ERR_DEVICE_UNAVAILABLE;
    self(ctx)->com_options = *options;
    *handle                = ctx;
    return RB_OK;
}

int com_read_cb(void *ctx, void *, uint8_t *buf, size_t len, size_t *got)
{
    auto &in = self(ctx)->com_in;
    *got     = 0;
    while(*got < len && !in.empty())
    {
        buf[(*got)++] = in.front();
        in.pop_front();
    }
    return RB_OK;
}

int com_write_cb(void *ctx, void *, const uint8_t *data, size_t len)
{
    self(ctx)->com_sent.append((const char *)data, len);
    return RB_OK;
}

int com_status_cb(void *ctx, void *, size_t *waiting, size_t *room)
{
    *waiting = self(ctx)->com_in.size();
    *room    = 512 - *waiting;
    return RB_OK;
}

int com_close_cb(void *, void *) { return RB_OK; }

const rbio_host callbacks = {
    open_cb,          close_cb,        read_cb,          write_cb,         size_cb,         lock_cb,
    full_path_cb,     remove_cb,       rename_cb,        mkdir_cb,         rmdir_cb,        chdir_cb,
    getcwd_cb,        free_space_cb,   find_first_cb,    find_next_cb,     find_close_cb,   shell_cb,
    screen_write_cb,  screen_width_cb, console_write_cb, keyboard_read_cb, printer_open_cb, printer_write_cb,
    printer_close_cb, com_open_cb,     com_read_cb,      com_write_cb,     com_status_cb,   com_close_cb,
};
}  // namespace

Host::Host()
{
    std::string       tmpl = (fs::temp_directory_path() / "rbio-XXXXXX").string();
    std::vector<char> name(tmpl.begin(), tmpl.end());
    name.push_back(0);
    root = mkdtemp(name.data());
    rbrt_heap_init(&heap, memory, sizeof(memory), 0x1000);
    rbio_init(&io, &callbacks, this, &heap);
}

Host::~Host()
{
    rbio_free(&io);
    std::error_code ec;
    fs::permissions(root, fs::perms::owner_all, fs::perm_options::add, ec);
    for(auto &e : fs::recursive_directory_iterator(root, ec))
        fs::permissions(e.path(), fs::perms::owner_all, fs::perm_options::add, ec);
    fs::remove_all(root, ec);
}

fs::path Host::map(const std::string &name) const
{
    std::vector<std::string> parts;
    components(this, name, parts);
    fs::path p = root;
    for(auto &c : parts) p /= c;
    return p;
}

void Host::write_file(const std::string &name, const std::string &data)
{ std::ofstream(map(name), std::ios::binary) << data; }

std::string Host::read_file(const std::string &name)
{
    std::ifstream in(map(name), std::ios::binary);
    if(!in) return "<none>";
    return std::string(std::istreambuf_iterator<char>(in), {});
}

bool Host::exists(const std::string &name) { return fs::exists(map(name)); }

void Host::read_only(const std::string &name)
{
    fs::permissions(map(name), fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
}

rbrt_str Host::str(const std::string &t)
{
    constants.push_back(t);
    return rbrt_str_view(constants.back().data(), t.size());
}

std::string Host::text(const rbrt_str &s) { return s.len ? std::string((const char *)s.data, s.len) : ""; }
}  // namespace rbio_test
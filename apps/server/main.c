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
 * @file main.c
 * @brief SERVER.EXE: the SMB server, a TSR that serves the shares of \DOS64\SERVER.INI from the timer and idle hooks.
 *
 *     SERVER [/Q]
 *     SERVER /U
 *
 * It reads SERVER.INI (config.c) from \DOS64 of the boot drive, or starts with the defaults and nothing shared when
 * there is none, listens on its port, 445 unless given, and stays resident. DOS64 runs one program at a time, so the
 * server works when the kernel calls its hooks: at each timer tick and while the system waits, but never in the middle
 * of a file system operation (D156). Each time, it takes new connections, reads what came without waiting, handles
 * the whole messages, and sends what it can; the rest waits for
 * the next time. /Q leaves out the announcement. /U stops the running server, which then unloads itself.
 *
 * Its multiplex service, SERVER (<smb/service.h>), answers whether it runs; stops it, ending the connections and
 * closing the files, and asks the kernel to unload it once the service returns; and lists, adds and removes shares
 * for NET SHARE, and accounts for NET USER, saving SERVER.INI with only their lines changed. A share added must be a
 * directory that exists; one removed disconnects the clients' trees of it. An account keeps its password's NT hash
 * only; one removed ends the sessions it logged on.
 */

#include <dos64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>
#include <smb/ntlm.h>
#include <smb/service.h>

#include "server.h"

#define MESSAGES_AT_ONCE 16  ///< Messages one hook call handles at most, so that the program in front keeps going.
#define INI_MAX          (64 * 1024)

server_state server;

static int64_t listener = -1;

void server_random(void *out, size_t length)
{
    if(server.random < 0 || dos64_read(server.random, out, length) != (int64_t)length)
    {
        // RANDOM$ is always there; this is only in case.
        uint8_t *p = out;

        for(size_t i = 0; i < length; i++) p[i] = (uint8_t)(dos64_microseconds() >> (i % 8));
    }
}

static void drop(server_connection *c)
{
    server_connection_reset(c);
    dos64_close_socket(c->socket);
    c->socket = -1;
}

/** Sends what waits: false when the connection failed. */
static bool send_waiting(server_connection *c)
{
    while(c->out_sent < c->out_length)
    {
        int64_t sent = dos64_send(c->socket, c->out + c->out_sent, c->out_length - c->out_sent);

        if(sent == -DOS64_E_WOULD_BLOCK || sent == 0) return true;

        if(sent < 0) return false;

        c->out_sent += (size_t)sent;
    }

    c->out_length = c->out_sent = 0;
    return true;
}

/** Reads what came and handles the whole frames: false when the connection ended or failed. */
static bool receive(server_connection *c, unsigned *budget)
{
    for(;;)
    {
        // A frame is its length in four bytes, the first zero, then the message.
        if(c->in_length >= 4)
        {
            size_t frame = (size_t)c->in[1] << 16 | (size_t)c->in[2] << 8 | c->in[3];

            if(c->in[0] || frame > SERVER_FRAME_MAX) return false;

            if(c->in_length >= 4 + frame)
            {
                // Answers wait until the earlier ones went.
                if(c->out_length || !*budget) return true;

                server_message(c, c->in + 4, frame);

                if(c->broken) return false;

                memmove(c->in, c->in + 4 + frame, c->in_length - 4 - frame);
                c->in_length -= 4 + frame;
                --*budget;

                if(!send_waiting(c)) return false;

                continue;
            }
        }

        int64_t got = dos64_receive(c->socket, c->in + c->in_length, SERVER_FRAME_MAX + 4 - c->in_length);

        if(got == -DOS64_E_WOULD_BLOCK) return true;

        if(got <= 0) return false;

        c->in_length += (size_t)got;
    }
}

/** The work of one hook call: new connections, then each connection's messages. */
static void serve(void)
{
    static bool busy;

    if(busy) return;

    busy = true;

    dos64_net_peer peer;
    int64_t        s;

    while((s = dos64_accept(listener, &peer)) >= 0)
    {
        server_connection *c = NULL;

        for(int i = 0; i < SERVER_CONNECTIONS && !c; i++)
            if(server.connections[i].socket < 0) c = &server.connections[i];

        if(!c)
        {
            dos64_close_socket(s);
            continue;
        }

        dos64_set_socket_option(s, DOS64_SOCKET_NONBLOCKING, 1);
        server_connection_reset(c);
        c->socket = s;
    }

    unsigned budget = MESSAGES_AT_ONCE;

    for(int i = 0; i < SERVER_CONNECTIONS; i++)
    {
        server_connection *c = &server.connections[i];

        if(c->socket < 0) continue;

        if(!send_waiting(c) || !receive(c, &budget)) drop(c);
    }

    busy = false;
}

/** The SERVER multiplex service, which NET will talk to: function 0 says that the server runs. */
/** Ends every connection and the listening socket, and has the kernel unload the server. */
static int64_t stop(void)
{
    for(int i = 0; i < SERVER_CONNECTIONS; i++)
        if(server.connections[i].socket >= 0) drop(&server.connections[i]);

    dos64_close_socket(listener);
    listener = -1;

    if(server.random >= 0) dos64_close(server.random);

    server.random = -1;
    dos64_log("server", "stopped");
    return dos64_release_resident();
}

/** Rewrites SERVER.INI with up to three keys set or removed: 0, or a negated DOS64 error. */
static int64_t save(const char *const sections[3], const char *key, const char *const values[3])
{
    FILE  *file = fopen(server.ini_path, "rb");
    char  *a = malloc(INI_MAX), *b = malloc(INI_MAX);
    size_t length = 0;

    if(!a || !b)
    {
        free(a);
        free(b);

        if(file) fclose(file);

        return -DOS64_E_NO_MEMORY;
    }

    if(file)
    {
        length = fread(a, 1, INI_MAX - 1024, file);
        fclose(file);
    }

    for(int i = 0; i < 3 && sections[i]; i++)
    {
        size_t n = shell_ini_set(a, length, sections[i], key, values[i], false, b, INI_MAX);

        // Nothing left of the file is a file of nothing; anything else that gives 0 did not fit.
        if(!n && (length || values[i]))
        {
            free(a);
            free(b);
            return -DOS64_E_NO_MEMORY;
        }

        char *swap = a;

        a      = b;
        b      = swap;
        length = n;
    }

    int64_t r = 0;

    if(!(file = fopen(server.ini_path, "wb")))
        r = -DOS64_E_ACCESS_DENIED;
    else
    {
        if(fwrite(a, 1, length, file) != length) r = -DOS64_E_WRITE_FAULT;

        if(fclose(file) && !r) r = -DOS64_E_WRITE_FAULT;
    }

    free(a);
    free(b);
    return r;
}

static int64_t share_list(smb_service_share_list *list)
{
    list->count = 0;

    for(unsigned i = 0; i < server.config.share_count && list->count < list->capacity; i++)
    {
        smb_service_share  *out = &list->shares[list->count++];
        const server_share *s   = &server.config.shares[i];

        snprintf(out->name, sizeof(out->name), "%s", s->name);
        snprintf(out->path, sizeof(out->path), "%s", s->path);
        snprintf(out->remark, sizeof(out->remark), "%s", s->remark);
        out->encrypt = s->encrypt;
    }

    return server.config.share_count;
}

/** Whether @p name can name a share: up to 63 characters, none that Windows' share names refuse. */
static bool share_name_valid(const char *name)
{
    size_t n = strlen(name);

    if(!n || n > 63 || !dos64_stricmp(name, "IPC$")) return false;

    for(const char *c = name; *c; c++)
        if((unsigned char)*c < 0x20 || strchr("\\/:*?\"<>|,;=[]+", *c)) return false;

    return true;
}

static int64_t share_add(const smb_service_share *in)
{
    char path[SERVER_PATH_MAX];

    if(!share_name_valid(in->name)) return -DOS64_E_INVALID_NAME;

    if(server_config_share(&server.config, in->name)) return -DOS64_E_FILE_EXISTS;

    if(server.config.share_count == SERVER_SHARES) return -DOS64_E_NO_MEMORY;

    // The directory as DOS64 names it in full, which must exist.
    int64_t attributes;

    if(dos64_truename(in->path, path, sizeof(path)) < 0 || (attributes = dos64_get_attributes(path)) < 0 ||
       !(attributes & DOS64_ATTR_DIRECTORY))
        return -DOS64_E_PATH_NOT_FOUND;

    const char *sections[3] = {"shares", "remarks", "encrypt"};
    const char *values[3]   = {path, in->remark[0] ? in->remark : NULL, in->encrypt ? "yes" : NULL};
    int64_t     r           = save(sections, in->name, values);

    if(r < 0) return r;

    server_share *s = &server.config.shares[server.config.share_count++];

    memset(s, 0, sizeof(*s));
    snprintf(s->name, sizeof(s->name), "%s", in->name);
    snprintf(s->path, sizeof(s->path), "%s", path);
    snprintf(s->remark, sizeof(s->remark), "%s", in->remark);
    s->encrypt = in->encrypt != 0;
    dos64_log("server", "a share was added");
    return 0;
}

static int64_t share_delete(const char *name)
{
    const server_share *s = server_config_share(&server.config, name);

    if(!s) return -DOS64_E_FILE_NOT_FOUND;

    char key[SERVER_NAME_MAX];
    int  index = (int)(s - server.config.shares);

    snprintf(key, sizeof(key), "%s", s->name);

    const char *sections[3] = {"shares", "remarks", "encrypt"};
    const char *values[3]   = {NULL, NULL, NULL};
    int64_t     r           = save(sections, key, values);

    if(r < 0) return r;

    server_share_removed(index);
    memmove(&server.config.shares[index], &server.config.shares[index + 1],
            (server.config.share_count - (unsigned)index - 1) * sizeof(server_share));
    server.config.share_count--;
    dos64_log("server", "a share was deleted");
    return 0;
}

static int64_t user_list(smb_service_user_list *list)
{
    list->count = 0;

    for(unsigned i = 0; i < server.config.account_count && list->count < list->capacity; i++)
        snprintf(list->names[list->count++], sizeof(list->names[0]), "%s", server.config.accounts[i].name);

    return server.config.account_count;
}

/** Whether @p name can name an account: up to 63 characters, none that Windows' account names refuse. */
static bool user_name_valid(const char *name)
{
    size_t n     = strlen(name);
    bool   other = false;

    if(!n || n > 63) return false;

    for(const char *c = name; *c; c++)
    {
        if((unsigned char)*c < 0x20 || strchr("\"/\\[]:;|=,+*?<>@", *c)) return false;

        other |= *c != ' ' && *c != '.';
    }

    return other;
}

static int64_t user_set(const smb_service_user *in)
{
    server_account *a = (server_account *)server_config_account(&server.config, in->name);
    uint8_t         hash[16];
    char            hex[33];

    if(!user_name_valid(in->name)) return -DOS64_E_INVALID_NAME;

    if(in->add && a) return -DOS64_E_FILE_EXISTS;

    if(!in->add && !a) return -DOS64_E_FILE_NOT_FOUND;

    if(!a && server.config.account_count == SERVER_ACCOUNTS) return -DOS64_E_NO_MEMORY;

    // Only the password's NT hash is kept, in SERVER.INI and here.
    smb_nt_hash(in->password, hash);

    for(int i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02X", hash[i]);

    const char *sections[3] = {"users", NULL, NULL};
    const char *values[3]   = {hex, NULL, NULL};
    int64_t     r           = save(sections, a ? a->name : in->name, values);

    if(r < 0) return r;

    if(!a)
    {
        a = &server.config.accounts[server.config.account_count++];
        snprintf(a->name, sizeof(a->name), "%s", in->name);
    }

    memcpy(a->hash, hash, 16);
    memset(hash, 0, sizeof(hash));
    dos64_log("server", in->add ? "an account was added" : "a password was changed");
    return 0;
}

static int64_t user_delete(const char *name)
{
    const server_account *a = server_config_account(&server.config, name);

    if(!a) return -DOS64_E_FILE_NOT_FOUND;

    char key[SERVER_NAME_MAX];
    int  index = (int)(a - server.config.accounts);

    snprintf(key, sizeof(key), "%s", a->name);

    const char *sections[3] = {"users", NULL, NULL};
    const char *values[3]   = {NULL, NULL, NULL};
    int64_t     r           = save(sections, key, values);

    if(r < 0) return r;

    memmove(&server.config.accounts[index], &server.config.accounts[index + 1],
            (server.config.account_count - (unsigned)index - 1) * sizeof(server_account));
    server.config.account_count--;
    server_user_removed(key);
    dos64_log("server", "an account was deleted");
    return 0;
}

/** The SERVER multiplex service, which SERVER /U and NET talk to. */
static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;

    switch(function)
    {
        case SMB_SERVICE_RUNNING:
            return 1;
        case SMB_SERVICE_STOP:
            return stop();
        case SMB_SERVICE_SHARE_LIST:
            return share_list((smb_service_share_list *)argument);
        case SMB_SERVICE_SHARE_ADD:
            return share_add((const smb_service_share *)argument);
        case SMB_SERVICE_SHARE_DELETE:
            return share_delete((const char *)argument);
        case SMB_SERVICE_USER_LIST:
            return user_list((smb_service_user_list *)argument);
        case SMB_SERVICE_USER_SET:
            return user_set((const smb_service_user *)argument);
        case SMB_SERVICE_USER_DELETE:
            return user_delete((const char *)argument);
        default:
            return -DOS64_E_INVALID_FUNCTION;
    }
}

static uint64_t hook(void *context, uint64_t argument)
{
    (void)context;
    (void)argument;
    serve();
    return 0;
}

/** Reads SERVER.INI from \DOS64 of the boot drive, none giving the defaults: false, having said why, if unusable. */
static bool load_config(void)
{
    const char *comspec = getenv("COMSPEC");
    char        path[64];

    snprintf(path, sizeof(path), "%c:\\DOS64\\SERVER.INI", comspec && comspec[1] == ':' ? comspec[0] : 'C');
    snprintf(server.ini_path, sizeof(server.ini_path), "%s", path);

    dos64_file_info info;
    int64_t         found = dos64_get_info(path, &info);
    FILE           *file  = found >= 0 ? fopen(path, "rb") : NULL;

    // Without the file the server starts with the defaults: NET SHARE and NET USER write it.
    if(!file && found != -DOS64_E_FILE_NOT_FOUND && found != -DOS64_E_PATH_NOT_FOUND)
    {
        printf("SERVER: %s cannot be read: it names the shares and the accounts.\n", path);
        return false;
    }

    char    *text   = malloc(INI_MAX);
    size_t   length = text && file ? fread(text, 1, INI_MAX, file) : 0;
    unsigned line   = 0;
    char     computer[64];

    if(file) fclose(file);

    // The computer's name, CONFIG.SYS's HOSTNAME, unless SERVER.INI names the server (D390).
    if(dos64_get_host_name(computer, sizeof(computer)) < 0) strcpy(computer, "DOS64");

    if(!text || !server_config_parse(text, length, computer, &server.config, &line))
    {
        printf("SERVER: %s, line %u, is not understood.\n", path, text ? line : 0);
        free(text);
        return false;
    }

    free(text);

    if(!server.config.share_count) printf("SERVER: %s shares nothing.\n", path);

    if(!server.config.account_count) printf("SERVER: %s has no accounts: no one can log on.\n", path);

    return true;
}

int main(int argc, char **argv)
{
    bool quiet = false, unload = false;

    for(int i = 1; i < argc; i++)
        if(!dos64_stricmp(argv[i], "/Q"))
            quiet = true;
        else if(!dos64_stricmp(argv[i], "/U"))
            unload = true;
        else
        {
            // /? asks for the usage; anything else is a mistake, which gets it too.
            if(strcmp(argv[i], "/?")) printf("Invalid switch - %s\n\n", argv[i]);

            printf("Serves the shares of \\DOS64\\SERVER.INI to SMB clients, resident.\n\nSERVER [/Q]\nSERVER /U\n\n"
                   "  /Q  Says nothing when it starts.\n  /U  Stops the running server and unloads it.\n");
            return strcmp(argv[i], "/?") ? 1 : 0;
        }

    if(unload)
    {
        int64_t r = dos64_service_call(SMB_SERVICE, SMB_SERVICE_STOP, 0);

        printf(r >= 0 ? "SERVER: the server is stopped and unloaded.\n" : "SERVER: the server is not running.\n");
        return r >= 0 ? 0 : 1;
    }

    if(dos64_service_call(SMB_SERVICE, SMB_SERVICE_RUNNING, 0) >= 0)
    {
        printf("SERVER: the server is already running.\n");
        return 1;
    }

    if(!load_config()) return 1;

    // A critical error, such as a client's open meeting a file in compatibility mode, fails what the client asked.
    server_fail_critical_errors();

    for(int i = 0; i < SERVER_CONNECTIONS; i++)
    {
        server_connection *c = &server.connections[i];

        c->socket = -1;
        c->in     = malloc(SERVER_FRAME_MAX + 4);
        c->out    = malloc(SERVER_OUT_MAX);

        for(int o = 0; o < SERVER_OPENS; o++) c->opens[o].handle = c->opens[o].search = -1;

        if(!c->in || !c->out)
        {
            printf("SERVER: not enough memory.\n");
            return 1;
        }
    }

    server.random     = dos64_open("RANDOM$", DOS64_OPEN_READ, 0);
    server.start_time = files_now();
    server_random(server.guid, sizeof(server.guid));
    server_random(&server.next_id, sizeof(server.next_id));
    server.next_id &= 0xFFFFFFFFull;

    listener = dos64_socket(DOS64_SOCKET_STREAM);

    if(listener < 0 || dos64_set_socket_option(listener, DOS64_SOCKET_NONBLOCKING, 1) < 0 ||
       dos64_bind(listener, server.config.port) < 0 || dos64_listen(listener, SERVER_CONNECTIONS) < 0)
    {
        printf("SERVER: port %u cannot be listened on: is the network up?\n", server.config.port);
        return 1;
    }

    if(dos64_hook(DOS64_HOOK_TIMER, (void *)hook, NULL) <= 0 || dos64_hook(DOS64_HOOK_IDLE, (void *)hook, NULL) <= 0 ||
       dos64_service_add(SMB_SERVICE, (void *)service, NULL) < 0)
    {
        printf("SERVER: the hooks cannot be set.\n");
        return 1;
    }

    if(!quiet)
        printf("SERVER: %s serves %u share%s on port %u.\n", server.config.name, server.config.share_count,
               server.config.share_count == 1 ? "" : "s", server.config.port);

    dos64_log("server", "serving");
    dos64_keep_resident(0, 0);
}
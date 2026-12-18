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
 * It reads SERVER.INI (config.c) from \DOS64 of the boot drive, listens on its port, 445 unless given, and stays
 * resident. DOS64 runs one program at a time, so the server works when the kernel calls its hooks: at each timer tick
 * and while the system waits, but never in the middle of a file system operation (D156). Each time, it takes new
 * connections, reads what came without waiting, handles the whole messages, and sends what it can; the rest waits for
 * the next time. /Q leaves out the announcement. /U stops the running server, which then unloads itself.
 *
 * Its multiplex service, SERVER, answers function 0 (is it running: 1) and function 1 (stop): the connections end, the
 * files close, and the server asks the kernel to unload it once the service returns.
 */

#include <dos64/dos64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
#define SERVICE_RUNNING 0
#define SERVICE_STOP    1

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

/** The SERVER multiplex service, which SERVER /U and NET talk to. */
static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;
    (void)argument;

    switch(function)
    {
        case SERVICE_RUNNING:
            return 1;
        case SERVICE_STOP:
            return stop();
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

/** Reads SERVER.INI from \DOS64 of the boot drive: false, having said why, when it cannot be used. */
static bool load_config(void)
{
    const char *comspec = getenv("COMSPEC");
    char        path[64];

    snprintf(path, sizeof(path), "%c:\\DOS64\\SERVER.INI", comspec && comspec[1] == ':' ? comspec[0] : 'C');

    FILE *file = fopen(path, "rb");

    if(!file)
    {
        printf("SERVER: %s cannot be read: it names the shares and the accounts.\n", path);
        return false;
    }

    char    *text   = malloc(INI_MAX);
    size_t   length = text ? fread(text, 1, INI_MAX, file) : 0;
    unsigned line;

    fclose(file);

    if(!text || !server_config_parse(text, length, &server.config, &line))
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
            printf("Serves the shares of \\DOS64\\SERVER.INI to SMB clients, resident.\n\nSERVER [/Q]\nSERVER /U\n\n"
                   "  /Q  Says nothing when it starts.\n  /U  Stops the running server and unloads it.\n");
            return 1;
        }

    if(unload)
    {
        int64_t r = dos64_service_call("SERVER", SERVICE_STOP, 0);

        printf(r >= 0 ? "SERVER: the server is stopped and unloaded.\n" : "SERVER: the server is not running.\n");
        return r >= 0 ? 0 : 1;
    }

    if(dos64_service_call("SERVER", SERVICE_RUNNING, 0) >= 0)
    {
        printf("SERVER: the server is already running.\n");
        return 1;
    }

    if(!load_config()) return 1;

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
       dos64_service_add("SERVER", (void *)service, NULL) < 0)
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
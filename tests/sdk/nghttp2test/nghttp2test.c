// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file nghttp2test.c
 * @brief An HTTP/2 client and server of the SDK's nghttp2, talking in memory: requests, their headers compressed, and
 * bodies larger than a frame and than the flow control's window.
 */

#include <nghttp2/nghttp2.h>
#include <stdio.h>
#include <string.h>

#define BODY_LENGTH 200000
#define STREAMS     8

/** A side's session, and what it received. */
typedef struct
{
    nghttp2_session *session;
    int              requests, answers, closed, wrong;
    size_t           received;
    size_t           sent[64];  ///< By stream: the server's progress through each body.
} side;

static uint8_t byte_at(size_t offset) { return (uint8_t)(offset * 7 + offset / 251); }

static nghttp2_ssize read_body(nghttp2_session *session, int32_t stream, uint8_t *buffer, size_t length,
                               uint32_t *flags, nghttp2_data_source *source, void *context)
{
    side  *server = context;
    size_t left   = BODY_LENGTH - server->sent[stream];

    (void)session;
    (void)source;

    if(length > left) length = left;

    for(size_t i = 0; i < length; i++) buffer[i] = byte_at(server->sent[stream] + i);

    server->sent[stream] += length;

    if(server->sent[stream] == BODY_LENGTH) *flags |= NGHTTP2_DATA_FLAG_EOF;

    return (nghttp2_ssize)length;
}

#define HEADER(n, v)                                                                                                   \
    {                                                                                                                  \
        (uint8_t *)(n), (uint8_t *)(v), sizeof(n) - 1, sizeof(v) - 1, NGHTTP2_NV_FLAG_NONE                             \
    }

static int frame_received(nghttp2_session *session, const nghttp2_frame *frame, void *context)
{
    side *s = context;

    if(frame->hd.type != NGHTTP2_HEADERS || !(frame->hd.flags & NGHTTP2_FLAG_END_HEADERS)) return 0;

    if(frame->headers.cat == NGHTTP2_HCAT_REQUEST)
    {
        static const nghttp2_nv answer[] = {HEADER(":status", "200"), HEADER("server", "DOS64")};
        nghttp2_data_provider2  body     = {{0}, read_body};

        s->requests++;
        return nghttp2_submit_response2(session, frame->hd.stream_id, answer, 2, &body);
    }

    return 0;
}

static int header_received(nghttp2_session *session, const nghttp2_frame *frame, const uint8_t *name, size_t name_length,
                           const uint8_t *value, size_t value_length, uint8_t flags, void *context)
{
    side *s = context;

    (void)session;
    (void)frame;
    (void)name_length;
    (void)value_length;
    (void)flags;

    if(!strcmp((const char *)name, ":status"))
    {
        if(strcmp((const char *)value, "200")) s->wrong++;

        s->answers++;
    }

    return 0;
}

static int data_received(nghttp2_session *session, uint8_t flags, int32_t stream, const uint8_t *data, size_t length,
                         void *context)
{
    side *client = context;

    (void)session;
    (void)flags;

    for(size_t i = 0; i < length; i++)
        if(data[i] != byte_at(client->sent[stream] + i)) client->wrong++;

    client->sent[stream] += length;
    client->received += length;
    return 0;
}

static int stream_closed(nghttp2_session *session, int32_t stream, uint32_t error, void *context)
{
    side *s = context;

    (void)session;
    (void)stream;

    if(error) s->wrong++;

    s->closed++;
    return 0;
}

/** Moves what @p from has to send to @p to: the bytes moved, or -1. */
static long long carry(side *from, side *to)
{
    long long moved = 0;

    for(;;)
    {
        const uint8_t *data;
        nghttp2_ssize  length = nghttp2_session_mem_send2(from->session, &data);

        if(length < 0) return -1;

        if(!length) return moved;

        if(nghttp2_session_mem_recv2(to->session, data, (size_t)length) != length) return -1;

        moved += length;
    }
}

int main(void)
{
    static side                client, server;
    nghttp2_session_callbacks *callbacks;

    nghttp2_session_callbacks_new(&callbacks);
    nghttp2_session_callbacks_set_on_frame_recv_callback(callbacks, frame_received);
    nghttp2_session_callbacks_set_on_header_callback(callbacks, header_received);
    nghttp2_session_callbacks_set_on_data_chunk_recv_callback(callbacks, data_received);
    nghttp2_session_callbacks_set_on_stream_close_callback(callbacks, stream_closed);
    nghttp2_session_client_new(&client.session, callbacks, &client);
    nghttp2_session_server_new(&server.session, callbacks, &server);
    nghttp2_session_callbacks_del(callbacks);

    nghttp2_submit_settings(client.session, NGHTTP2_FLAG_NONE, NULL, 0);
    nghttp2_submit_settings(server.session, NGHTTP2_FLAG_NONE, NULL, 0);

    const nghttp2_nv request[] = {HEADER(":method", "GET"), HEADER(":scheme", "http"),
                                  HEADER(":authority", "dos64"), HEADER(":path", "/")};

    for(int i = 0; i < STREAMS; i++)
        if(nghttp2_submit_request2(client.session, NULL, request, 4, NULL, NULL) < 0) client.wrong++;

    long long first, second, wire = 0;

    do {
        first  = carry(&client, &server);
        second = carry(&server, &client);

        if(first < 0 || second < 0) break;

        wire += first + second;
    } while(first || second);

    nghttp2_session_del(client.session);
    nghttp2_session_del(server.session);

    int ok = first == 0 && second == 0 && server.requests == STREAMS && client.answers == STREAMS &&
             client.closed == STREAMS && client.received == (size_t)STREAMS * BODY_LENGTH && !client.wrong &&
             !server.wrong;

    printf("nghttp2 %s: %d requests, %d answers, %zu bytes of bodies in %lld on the wire\n",
           nghttp2_version(0)->version_str, server.requests, client.answers, client.received, wire);
    puts(ok ? "nghttp2test: ok" : "nghttp2test: FAILED");
    return !ok;
}
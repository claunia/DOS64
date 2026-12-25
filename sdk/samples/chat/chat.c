// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file chat.c
 * @brief A chat between computers on a network, which find each other by UDP broadcasts: no server, no addresses to
 * type. Each line typed goes to everyone in the chat.
 *
 * CHAT [name] [/T:seconds] joins the chat under a name, the computer's own without one; Esc or /QUIT leaves it, and
 * /T leaves after so many seconds, for a chat left unattended. /WHO lists who is in it.
 *
 * Its protocol is lines of text in UDP datagrams to port 5160, each starting with CHAT1 and a word: HELLO name, sent
 * to every network's broadcast address as it joins and each minute; HERE name, the answer of those in the chat, sent
 * to who said hello; SAY name, a tab and the text, sent to each one in the chat; and BYE name as it leaves.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define PORT     5160  ///< The chat's UDP port.
#define PEERS    16    ///< Others in the chat at most.
#define INTERVAL 60    ///< Seconds between two hellos.

/** Someone else in the chat. */
typedef struct
{
    uint32_t address;
    char     name[32];
} peer;

static peer     peers[PEERS];
static int      peer_count;
static int64_t  sock;
static char     me[32];
static char     line[200];  ///< What the user is typing.
static size_t   line_length;
static uint32_t own[8];  ///< This computer's addresses, whose broadcasts come back to it.
static int      own_count;

static const char *dotted(uint32_t address, char text[16])
{
    snprintf(text, 16, "%u.%u.%u.%u", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255);
    return text;
}

/** Shows a line of the chat above what the user is typing, which is shown again below it. */
static void show(const char *format, const char *a, const char *b)
{
    printf("\r%*s\r", (int)(line_length + 2), "");
    printf(format, a, b);
    printf("\n> %.*s", (int)line_length, line);
    fflush(stdout);
}

/** Sends a message of the protocol to one address, or to every network's broadcast address with 0. */
static void say(uint32_t to, const char *word, const char *text)
{
    char message[300];
    int  length = snprintf(message, sizeof(message), "CHAT1 %s %s%s%s", word, me, text ? "\t" : "", text ? text : "");

    if(to)
    {
        dos64_send_to(sock, message, (size_t)length, to, PORT);
        return;
    }

    // A network's broadcast address is its address with the host's bits set: 10.0.2.255 for 10.0.2.15/24. Each
    // interface's network hears its own.
    for(unsigned index = 0;; index++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(index, &info) < 0) break;

        if(info.address && info.link) dos64_send_to(sock, message, (size_t)length, info.address | ~info.netmask, PORT);
    }
}

/** The peer of an address, added with its name when it is new: NULL when the list is full. */
static peer *find(uint32_t address, const char *name, int *added)
{
    *added = 0;

    for(int i = 0; i < peer_count; i++)
        if(peers[i].address == address)
        {
            snprintf(peers[i].name, sizeof(peers[i].name), "%s", name);
            return &peers[i];
        }

    if(peer_count == PEERS) return NULL;

    peers[peer_count].address = address;
    snprintf(peers[peer_count].name, sizeof(peers[peer_count].name), "%s", name);
    *added = 1;

    return &peers[peer_count++];
}

static void forget(uint32_t address)
{
    for(int i = 0; i < peer_count; i++)
        if(peers[i].address == address)
        {
            peers[i] = peers[--peer_count];
            return;
        }
}

/** A datagram that came: a message of the protocol, from someone else. */
static void received(char *message, uint32_t from)
{
    char where[16];

    for(int i = 0; i < own_count; i++)
        if(from == own[i]) return;

    if(strncmp(message, "CHAT1 ", 6)) return;

    // The word, the name, and for SAY the text after a tab.
    char *word = message + 6, *name = strchr(word, ' ');

    if(!name) return;

    *name++    = 0;
    char *text = strchr(name, '\t');

    if(text) *text++ = 0;

    int added;

    if(!strcmp(word, "HELLO") || !strcmp(word, "HERE"))
    {
        if(find(from, name, &added) && added) show("*** %s (%s) is in the chat", name, dotted(from, where));

        // A hello is answered, so that the newcomer learns who is there.
        if(!strcmp(word, "HELLO")) say(from, "HERE", NULL);
    }
    else if(!strcmp(word, "SAY") && text)
    {
        find(from, name, &added);
        show("<%s> %s", name, text);
    }
    else if(!strcmp(word, "BYE"))
    {
        forget(from);
        show("*** %s left the chat%s", name, "");
    }
}

/** A line the user typed: a command, or text for everyone. */
static int typed(void)
{
    line[line_length] = 0;
    printf("\n");

    if(!dos64_stricmp(line, "/QUIT")) return 0;

    if(!dos64_stricmp(line, "/WHO"))
    {
        char where[16];

        printf("%d in the chat besides you\n", peer_count);

        for(int i = 0; i < peer_count; i++) printf("  %s (%s)\n", peers[i].name, dotted(peers[i].address, where));
    }
    else if(line_length)
    {
        for(int i = 0; i < peer_count; i++) say(peers[i].address, "SAY", line);

        if(!peer_count) printf("No one else is in the chat yet.\n");
    }

    line_length = 0;
    printf("> ");
    fflush(stdout);

    return 1;
}

int main(int argc, char **argv)
{
    long seconds = 0;

    for(int i = 1; i < argc; i++)
        if(!dos64_strnicmp(argv[i], "/T:", 3))
            seconds = atol(argv[i] + 3);
        else if(argv[i][0] == '/')
        {
            printf("CHAT [name] [/T:seconds]\n");
            return 1;
        }
        else
            snprintf(me, sizeof(me), "%s", argv[i]);

    // The computer's addresses, and its name, as DHCP knows it, when none is given.
    for(unsigned index = 0; own_count < 8; index++)
    {
        dos64_net_interface info = {.size = sizeof(info)};

        if(dos64_net_interface_info(index, &info) < 0) break;

        if(info.address) own[own_count++] = info.address;

        if(!me[0] && info.host_name[0]) snprintf(me, sizeof(me), "%s", info.host_name);
    }

    if(!me[0]) snprintf(me, sizeof(me), "DOS64");

    // Blanks and tabs would end the name early in the protocol: they become underscores.
    for(char *c = me; *c; c++)
        if(*c == ' ' || *c == '\t') *c = '_';

    // One socket, bound to the chat's port to hear the others, and allowed to send to broadcast addresses.
    sock = dos64_socket(DOS64_SOCKET_DATAGRAM);

    if(sock < 0 || dos64_bind(sock, PORT) < 0 || dos64_set_socket_option(sock, DOS64_SOCKET_BROADCAST, 1) < 0)
    {
        printf("Cannot use UDP port %u\n", PORT);
        return 1;
    }

    printf("In the chat as %s. Type a line to say it; /WHO lists who is in, Esc or /QUIT leaves.\n> ", me);
    fflush(stdout);

    int64_t started = dos64_microseconds(), hello = started - (int64_t)INTERVAL * 1000000;

    for(;;)
    {
        int64_t now = dos64_microseconds();

        if(seconds && now - started >= (int64_t)seconds * 1000000) break;

        if(now - hello >= (int64_t)INTERVAL * 1000000)
        {
            say(0, "HELLO", NULL);
            hello = now;
        }

        // The keys typed: a line is edited here, as the datagrams must be read while the user types.
        if(dos64_console_status())
        {
            int key = (int)dos64_console_read(0);

            if(key == 27) break;

            if(key == 0)
                dos64_console_read(0);  // An extended key's scan code: not part of the chat.
            else if(key == '\r')
            {
                if(!typed()) break;
            }
            else if(key == '\b')
            {
                if(line_length)
                {
                    line_length--;
                    printf("\b \b");
                }
            }
            else if(key >= ' ' && line_length < sizeof(line) - 1)
            {
                line[line_length++] = (char)key;
                putchar(key);
            }

            fflush(stdout);
            continue;
        }

        // A tenth of a second at most for a datagram, to look at the keyboard again.
        dos64_net_poll poll = {(int32_t)sock, DOS64_POLL_READ, 0};

        if(dos64_poll(&poll, 1, 100) <= 0) continue;

        char           message[300];
        dos64_net_peer from;
        int64_t        got = dos64_receive_from(sock, message, sizeof(message) - 1, &from);

        if(got <= 0) continue;

        message[got] = 0;
        received(message, from.address);
    }

    // The others are told, so that they forget this computer.
    for(int i = 0; i < peer_count; i++) say(peers[i].address, "BYE", NULL);

    printf("\nLeft the chat.\n");
    dos64_close_socket(sock);

    return 0;
}
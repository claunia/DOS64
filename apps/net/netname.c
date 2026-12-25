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
 * @file netname.c
 * @brief The names of network drives NET takes, and which network client takes each.
 *
 * Each form is told by its start: two backslashes are SMB's UNC name; smb://, nfs:// and afp:// (in any case) their
 * clients' URLs; anything else must be server:path, NFS's when a slash follows the colon and AFP's otherwise, the
 * server of more than one character (a name or an IPv4 address) or an IPv6 address in brackets. Any other scheme, a
 * single backslash, a path or a lone word is refused. SMB.IFS takes UNC names alone and connects to port 445, so an
 * smb:// name becomes a UNC name and takes neither a port nor a user (NET USE's /USER: gives that). NFS.IFS reads
 * nfs:// itself, without a port (NFS.INI's Port=) or a user (NFS.INI's). AFP.IFS reads Apple's AFP URL, its user,
 * method and port, and decodes its %XX escapes; NET checks the escapes are whole and refuses a password, which never
 * belongs in the name. vboxsf:// names no server but a folder of the virtual machine's host, which VBOXSF.IFS reads,
 * its %XX escapes checked whole as afp://'s are. A server named ".host", a name no network's computer has, is VMware's:
 * .host:/share is a shared folder of VMHGFS.IFS's, and .host:/ the host's root, whose directories are the shares;
 * vmware://share is the same folder, VMware's URL form, sent as typed.
 */

#include "netname.h"

#include <stdio.h>
#include <string.h>

#define NAME_MAX_LENGTH 259

/** Whether @p text starts with @p prefix, written in lower case, without regard to case. */
static bool starts(const char *text, const char *prefix)
{
    for(; *prefix; text++, prefix++)
    {
        char c = *text >= 'A' && *text <= 'Z' ? (char)(*text + 32) : *text;

        if(c != *prefix) return false;
    }

    return true;
}

static bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

/** Whether every % of the @p length characters of @p text is followed by two hexadecimal digits. */
static bool escapes_whole(const char *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(text[i] == '%' && (i + 2 >= length || !is_hex(text[i + 1]) || !is_hex(text[i + 2]))) return false;

    return true;
}

/** What a URL's authority, between "scheme://" and the path, holds. */
typedef struct
{
    const char *host;  ///< Without brackets.
    size_t      host_length;
    bool        user;  ///< It had user@.
    bool        port;  ///< It had :port.
    const char *path;  ///< From the first slash after the authority, or the end.
} authority;

/** Reads the authority of the URL whose scheme ends at @p text, for the client @p client. */
static netname_status read_authority(const char *text, netname_client client, authority *a)
{
    const char *end = strchr(text, '/');

    if(!end) end = text + strlen(text);

    memset(a, 0, sizeof(*a));
    a->path = end;

    // user[;AUTH=method]@, the last @ before the path ending it.
    const char *at = NULL;

    for(const char *p = text; p < end; p++)
        if(*p == '@') at = p;

    if(at)
    {
        if(client != NETNAME_AFP) return NETNAME_USER;

        // user:password@ is refused: the password is never part of the name.
        if(memchr(text, ':', (size_t)(at - text))) return NETNAME_PASSWORD;

        if(!escapes_whole(text, (size_t)(at - text))) return NETNAME_BAD_ESCAPE;

        a->user = true;
        text    = at + 1;
    }

    const char *port;

    if(*text == '[')
    {
        const char *close = memchr(text, ']', (size_t)(end - text));

        if(!close) return NETNAME_UNKNOWN;

        a->host        = text + 1;
        a->host_length = (size_t)(close - text - 1);
        port           = close + 1;

        if(port < end && *port != ':') return NETNAME_UNKNOWN;
    }
    else
    {
        const char *colon = memchr(text, ':', (size_t)(end - text));

        a->host        = text;
        a->host_length = (size_t)((colon ? colon : end) - text);
        port           = colon ? colon : end;
    }

    if(!a->host_length) return NETNAME_NO_SERVER;

    if(memchr(a->host, '\\', a->host_length) || memchr(a->host, '%', a->host_length)) return NETNAME_UNKNOWN;

    if(port < end)
    {
        if(client != NETNAME_AFP) return NETNAME_PORT;

        // :port, a number from 1 to 65535.
        unsigned long number = 0;
        const char   *digit  = port + 1;

        if(digit == end) return NETNAME_PORT;

        for(; digit < end; digit++)
        {
            if(*digit < '0' || *digit > '9') return NETNAME_PORT;

            number = number * 10 + (unsigned long)(*digit - '0');

            if(number > 65535) return NETNAME_PORT;
        }

        if(!number) return NETNAME_PORT;

        a->port = true;
    }

    return NETNAME_OK;
}

/** Whether @p path, a URL's path from its slash, names no share: "", "/", or slashes alone. */
static bool path_empty(const char *path)
{
    while(*path == '/') path++;

    return !*path;
}

/** Reads a URL, @p scheme_length its scheme's characters with "://", for a share (@p server false) or a server. */
static netname_status read_url(const char *text, size_t scheme_length, netname_client client, bool server, netname *out)
{
    authority      a;
    netname_status status = read_authority(text + scheme_length, client, &a);

    if(status != NETNAME_OK) return status;

    // The path holds two slashes in a row only where a name is missing: smb://server//share.
    if(a.path[0] == '/' && a.path[1] == '/') return server && path_empty(a.path) ? NETNAME_OK : NETNAME_NO_SHARE;

    if(server && !path_empty(a.path)) return NETNAME_SHARE;

    if(!server && path_empty(a.path)) return NETNAME_NO_SHARE;

    if(client == NETNAME_AFP && !escapes_whole(a.path, strlen(a.path))) return NETNAME_BAD_ESCAPE;

    out->client = client;

    if(client != NETNAME_SMB)
    {
        strcpy(out->name, text);
        return NETNAME_OK;
    }

    // \\server\share\path, the slashes become backslashes and those at the end go.
    size_t n = 0;

    out->name[n++] = '\\';
    out->name[n++] = '\\';
    memcpy(out->name + n, a.host, a.host_length);
    n += a.host_length;

    for(const char *p = a.path; *p; p++) out->name[n++] = *p == '/' ? '\\' : *p;

    while(n > 2 + a.host_length && out->name[n - 1] == '\\') n--;

    out->name[n] = '\0';
    return NETNAME_OK;
}

/** Reads \\server\share[\path], or \\server alone when @p server. */
static netname_status read_unc(const char *text, bool server, netname *out)
{
    const char *host        = text + 2;
    const char *slash       = strchr(host, '\\');
    size_t      host_length = slash ? (size_t)(slash - host) : strlen(host);

    if(!host_length) return NETNAME_NO_SERVER;

    if(memchr(host, '/', host_length)) return NETNAME_UNKNOWN;

    // SMB.IFS connects to port 445 alone: \\server:port is not a server it can reach.
    if(memchr(host, ':', host_length)) return NETNAME_PORT;

    bool share = slash && slash[1] && slash[1] != '\\';

    if(slash && slash[1] == '\\') return server ? NETNAME_UNKNOWN : NETNAME_NO_SHARE;

    if(server && share) return NETNAME_SHARE;

    if(!server && !share) return NETNAME_NO_SHARE;

    out->client = NETNAME_SMB;

    if(server)
    {
        memcpy(out->name, text, 2 + host_length);
        out->name[2 + host_length] = '\0';
    }
    else
        strcpy(out->name, text);

    return NETNAME_OK;
}

/** Reads server:path, NFS's with a slash after the colon and AFP's without; server: alone when @p server. */
static netname_status read_colon(const char *text, bool server, netname *out)
{
    const char *colon;
    size_t      host_length;

    if(text[0] == '[')
    {
        const char *close = strchr(text, ']');

        if(!close || close[1] != ':') return NETNAME_UNKNOWN;

        colon       = close + 1;
        host_length = (size_t)(close - text - 1);
    }
    else
    {
        colon       = strchr(text, ':');
        host_length = colon ? (size_t)(colon - text) : 0;

        if(!colon) return NETNAME_UNKNOWN;
    }

    // Another scheme's URL, such as ftp://host/path, is none of these.
    if(colon[1] == '/' && colon[2] == '/') return NETNAME_UNKNOWN;

    if(memchr(text, '\\', host_length) || memchr(text, '/', host_length)) return NETNAME_UNKNOWN;

    if(!host_length) return NETNAME_NO_SERVER;

    // VMware's shared folders: .host:/share, or .host:/ for all of them; .host: and .host:/ alone for NET VIEW.
    if(host_length == 5 && starts(text, ".host"))
    {
        const char *rest = colon + 1;

        if(!*rest && !server) return NETNAME_NO_SHARE;

        // .host:share is no form: VMware's folders are named as its own guests name them, with the slash.
        if(*rest && *rest != '/') return NETNAME_UNKNOWN;

        if(server && *rest && strcmp(rest, "/")) return NETNAME_SHARE;

        out->client = NETNAME_VMHGFS;
        strcpy(out->name, text);
        return NETNAME_OK;
    }

    // A one-letter server is a drive: C:share and C:/dir are paths on drive C:.
    if(host_length == 1 && text[0] != '[') return NETNAME_DRIVE;

    const char *path = colon + 1;

    if(*path == '\\') return NETNAME_UNKNOWN;

    netname_client client = *path == '/' ? NETNAME_NFS : NETNAME_AFP;

    if(server)
    {
        // server: and server:/ are an NFS server's, whose exports NET VIEW lists; server:volume names a volume.
        if(*path && strcmp(path, "/")) return NETNAME_SHARE;

        client = NETNAME_NFS;
    }
    else if(!*path)
        return NETNAME_NO_SHARE;

    out->client = client;
    strcpy(out->name, text);
    return NETNAME_OK;
}

/** Reads vboxsf://folder[/path], or vboxsf:// alone when @p server: a folder of VirtualBox's host, as typed. */
static netname_status read_vboxsf(const char *text, bool server, netname *out)
{
    const char *folder = text + 9;
    const char *slash  = strchr(folder, '/');
    size_t      length = slash ? (size_t)(slash - folder) : strlen(folder);

    if(server && (length || (slash && !path_empty(slash)))) return NETNAME_SHARE;

    if(!server && !length) return NETNAME_NO_SHARE;

    if(memchr(folder, '\\', length)) return NETNAME_UNKNOWN;

    if(!escapes_whole(folder, strlen(folder))) return NETNAME_BAD_ESCAPE;

    out->client = NETNAME_VBOXSF;
    strcpy(out->name, text);
    return NETNAME_OK;
}

/** Reads vmware://share[/path], or vmware:// alone when @p server: a folder VMware shares, as typed. */
static netname_status read_vmware(const char *text, bool server, netname *out)
{
    const char *share  = text + 9;
    const char *slash  = strchr(share, '/');
    size_t      length = slash ? (size_t)(slash - share) : strlen(share);

    if(server && (length || (slash && !path_empty(slash)))) return NETNAME_SHARE;

    if(!server && !length) return NETNAME_NO_SHARE;

    if(strchr(share, '\\')) return NETNAME_UNKNOWN;

    out->client = NETNAME_VMHGFS;
    strcpy(out->name, text);
    return NETNAME_OK;
}

static netname_status read_name(const char *text, bool server, netname *out)
{
    memset(out, 0, sizeof(*out));

    if(!text || !*text) return NETNAME_UNKNOWN;

    if(strlen(text) > NAME_MAX_LENGTH) return NETNAME_TOO_LONG;

    if(text[0] == '\\' && text[1] == '\\') return read_unc(text, server, out);

    if(starts(text, "smb://")) return read_url(text, 6, NETNAME_SMB, server, out);

    if(starts(text, "nfs://")) return read_url(text, 6, NETNAME_NFS, server, out);

    if(starts(text, "afp://")) return read_url(text, 6, NETNAME_AFP, server, out);

    if(starts(text, "vboxsf://")) return read_vboxsf(text, server, out);

    if(starts(text, "vmware://")) return read_vmware(text, server, out);

    if(text[0] == '\\' || text[0] == '/') return NETNAME_UNKNOWN;

    return read_colon(text, server, out);
}

netname_status netname_parse(const char *text, netname *out)
{
    netname_status status = read_name(text, false, out);

    if(status != NETNAME_OK) memset(out, 0, sizeof(*out));

    return status;
}

netname_status netname_server(const char *text, netname *out)
{
    netname_status status = read_name(text, true, out);

    if(status != NETNAME_OK) memset(out, 0, sizeof(*out));

    return status;
}

const char *netname_driver(netname_client client)
{
    return client == NETNAME_NFS      ? "NFS.IFS"
           : client == NETNAME_AFP    ? "AFP.IFS"
           : client == NETNAME_VBOXSF ? "VBOXSF.IFS"
           : client == NETNAME_VMHGFS ? "VMHGFS.IFS"
                                      : "SMB.IFS";
}

const char *netname_fsd(netname_client client)
{
    return client == NETNAME_NFS      ? "NFS"
           : client == NETNAME_AFP    ? "AFP"
           : client == NETNAME_VBOXSF ? "VBOXSF"
           : client == NETNAME_VMHGFS ? "VMHGFS"
                                      : "SMB";
}

char *netname_message(netname_status status, const char *text, bool server, char *line, size_t size)
{
    const char *forms = server
                            ? "A server is named \\\\server or smb://server for SMB, server: or nfs://server for "
                              "NFS, afp://server for AFP, VirtualBox's host vboxsf://, and .host: or vmware:// for "
                              "VMware's shared folders."
                            : "NET USE takes \\\\server\\share or smb://server/share for SMB, server:/export or "
                              "nfs://server/export for NFS, server:volume or afp://server/volume for AFP, "
                              "vboxsf://folder for VirtualBox's shared folders, and .host:/share or vmware://share for "
                              "VMware's.";
    bool        nfs   = starts(text, "nfs://");

    switch(status)
    {
        case NETNAME_OK:
            snprintf(line, size, "%s", text);
            break;
        case NETNAME_DRIVE:
            snprintf(line, size, "Error: %s is a path on a drive: a server's name has more than one letter.", text);
            break;
        case NETNAME_NO_SERVER:
            snprintf(line, size, "Error: %s names no server. %s", text, forms);
            break;
        case NETNAME_NO_SHARE:
            snprintf(line, size, "Error: %s names no share, export, volume or folder. %s", text, forms);
            break;
        case NETNAME_SHARE:
            snprintf(line, size, "Error: %s names more than a server. %s", text, forms);
            break;
        case NETNAME_PORT:
            if(starts(text, "afp://"))
                snprintf(line, size, "Error: the port in %s is not a number from 1 to 65535.", text);
            else if(nfs)
                snprintf(line, size, "Error: an nfs:// name takes no port: NFS.INI's Port= gives it.");
            else
                snprintf(line, size, "Error: SMB.IFS connects to port 445 alone: an SMB name takes no port.");
            break;
        case NETNAME_USER:
            if(nfs)
                snprintf(line, size, "Error: an nfs:// name takes no user: NFS.INI gives the user the server knows.");
            else
                snprintf(line, size, "Error: an smb:// name takes no user: give it with /USER:[domain\\]name.");
            break;
        case NETNAME_PASSWORD:
            snprintf(line, size,
                     "Error: an afp:// name never holds a password: give it after the name, or ? to be "
                     "asked for it.");
            break;
        case NETNAME_BAD_ESCAPE:
            snprintf(line, size,
                     "Error: in %s, a %% is not followed by two hexadecimal digits: write a character "
                     "as %%XX, each of its UTF-8 bytes in hexadecimal, and type each %% twice at the "
                     "prompt and in batch files.",
                     text);
            break;
        case NETNAME_TOO_LONG:
            snprintf(line, size, "Error: the network name is longer than the %d characters it may have.",
                     NAME_MAX_LENGTH);
            break;
        default:
            snprintf(line, size, "Error: %s is not a network name. %s", text, forms);
            break;
    }

    return line;
}
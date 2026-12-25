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
 * @file afp.c
 * @brief AFP.IFS: AFP servers' volumes as drives, by AFP 3 or AFP 2 over DSI and TCP, as an installable file system
 * (D392, D398).
 *
 * A remote file system driver (FSA_REMOTE, FSA_LOCK), loaded by IFS= or DEVLOAD: the kernel attaches a drive to it
 * with FS_ATTACH for `NET USE X: server:volume` or `afp://[user[;AUTH=method]@]server[:port]/volume`, a directory
 * below the volume allowed after it, NET's dos64_net_use naming the volume in its unc. Each drive has a session of its
 * own: FPGetSrvrInfo tells the versions and logon methods, the highest version both know is spoken (AFP 3.3 to 2.1),
 * and the strongest method both know logs on, or the one the URL names: the URL's user, else NET USE's or NET LOGON's,
 * with its password; without a user, the guest. The volume is opened, with the password NET USE gives after the name's
 * terminating zero when it has one of its own; without it, ERROR_INVALID_PASSWORD tells NET USE to ask for it. afpfs
 * makes a volume of it, which drivers/fs's adapter serves.
 *
 * A kernel's timer sends DSITickle on a session silent for 30 seconds, never while a call is on it, so that the server
 * keeps an idle drive's. A call that finds the connection lost has it made again: the session is opened and logged on
 * again, and FPDisconnectOldSession, with the token FPGetSessionToken gave on AFP 3.1 and later, hands the old
 * session's forks and locks to it; without a token the volume is opened again. The server's attentions are logged: a
 * shutdown, a message (FPGetSrvrMsg's), and its wish that the client not reconnect, which is then kept.
 *
 * UNC names, `\\server\share`, are SMB's alone, as the user decided: AFP.IFS has no FSA_UNC, and its drives are reached
 * by their letters. NET VIEW `afp://server` lists a server's volumes (FPGetSrvrParms), NET TIME tells its clock, and
 * NET PASSWORD changes a user's password with FPChangePassword. A change of the code page changes the Macintosh
 * encoding AFP 2's names are read in and AFP 3's text encoding hint.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/ifs.h>
#include <dos64/syscalls.h>
#include <nls/codepage.h>
#include <nls/macencoding.h>
#include <nls/normalize.h>
#include "afpfs.h"
#include "afpname.h"
#include "afpproto.h"
#include "fsd.h"

#define MOUNTS            32
#define CONNECT_MS        10000
#define TRANSFER_MS       30000         ///< Without progress, a connection is taken for lost.
#define BUFFER            (128 * 1024)  ///< A session's replies, at most: the largest read.
#define ATTENTION_QUANTUM 1024          ///< The largest attention this client takes.
#define TICKLE_MS         30000
#define VOLUMES_MAX       64             ///< Volumes of a server looked through, at most.
#define AFP_EPOCH         946684800      ///< 2000-01-01 00:00:00 UTC, AFP's times' start, in seconds since 1970.
#define FILETIME_EPOCH    11644473600ll  ///< Seconds from 1601-01-01 to 1970-01-01.

#define ERROR_REQ_NOT_ACCEP 71  ///< DOS's: the server takes no more sessions.

/** A TCP connection, as a transport's context: its last send's time. */
typedef struct
{
    int64_t  tcp;
    uint64_t sent;  ///< dos64k_ticks() at the last send.
} link;

/** A logged-on session with a server. */
typedef struct
{
    link            link;
    dsi_transport   transport;
    dsi_session     dsi;
    afp_client      client;
    afp_server_info info;
    uint8_t        *buffer;  ///< The session's replies, BUFFER bytes.
    char            server[256];
    uint16_t        port;
    char            user[256];        ///< UTF-8: "" for the guest.
    char            password[128];    ///< As NET USE gave it, in the code page.
    afp_uam         named;            ///< The method the URL named, or AFP_UAM_NONE.
    afp_uam         uam;              ///< The one that logged on.
    char            login_user[256];  ///< The user as the logon sent it: UTF-8, or the Macintosh encoding.
    uint8_t         login_password[256];
    size_t          login_password_length;
    char            utf8_password[384];  ///< The password in UTF-8, precomposed, for Microsoft's UAMs' NTLM.
    afp_logon       logon;
    bool            logged_on;
} session;

typedef struct
{
    bool            used;
    char            attached[260];     ///< What the kernel attached it by: "X:".
    char            name[260];         ///< As NET USE named it.
    char            volume_name[256];  ///< UTF-8, as the server spells it but composed.
    char            path[AFPFS_PATH_MAX];
    session         s;
    afp_volume_name volume;  ///< As FPGetSrvrParms gave it.
    uint8_t         volume_password[8];
    size_t          volume_password_length;
    uint16_t        volume_id;
    uint8_t         token[AFP_TOKEN_MAX];
    size_t          token_length;
    bool            dont_reconnect;  ///< The server asked that the client not reconnect.
    volatile bool   busy;            ///< A call is on the session: the tickles leave it alone.
    int             tickle_timer;    ///< Or -1.
} mount;

static mount mounts[MOUNTS];

/** The boot's time, which every session token's ID comes with. */
static uint32_t boot_time;

DOS64_FSD_EXPORT char          FS_NAME[] = "AFP";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE =
    FSA_REMOTE | FSA_LOCK | FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

static bool link_send(void *context, const void *data, size_t length)
{
    link *l = context;

    l->sent = dos64k_ticks();
    return l->tcp >= 0 && dos64k_tcp_send(l->tcp, data, length, TRANSFER_MS);
}

static bool link_receive(void *context, void *data, size_t length)
{
    link *l = context;

    return l->tcp >= 0 && dos64k_tcp_receive(l->tcp, data, length, TRANSFER_MS);
}

static void link_close(link *l)
{
    if(l->tcp >= 0) dos64k_tcp_close(l->tcp);

    l->tcp = -1;
}

static int link_open(link *l, const char *server, uint16_t port)
{
    int64_t tcp = dos64k_tcp_connect(server, port, CONNECT_MS);

    if(tcp < 0)
    {
        dos64k_log("afp: cannot connect to %s, port %u", server, port);
        l->tcp = -1;
        return DOS64_E_BAD_NETWORK_PATH;
    }

    l->tcp  = tcp;
    l->sent = dos64k_ticks();
    return 0;
}

static void random_bytes(void *context, void *data, size_t length)
{
    (void)context;
    dos64k_random(data, length);
}

static uint16_t active_codepage(void)
{
    uint16_t number = 437;

    FSH_QSYSINFO(QSI_CODEPAGE, &number, sizeof(number));
    return number;
}

static uint64_t current_process(void)
{
    QSI_PROCID_INFO info = {0};

    FSH_QSYSINFO(QSI_PROCID, &info, sizeof(info));
    return info.PID;
}

/** Days since 1970-01-01 of a date of the Gregorian calendar. */
static int64_t days_of(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;

    int64_t  era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;

    return era * 146097 + (int64_t)(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}

/** DOS64's UTC now, in seconds since 1970, or 0 when the clock cannot be read. */
static int64_t utc_now(void)
{
    dos64_date_time now;

    if(!dos64k_date_time(&now)) return 0;

    int64_t local = days_of(now.year, now.month, now.day) * 86400 + now.hour * 3600 + now.minute * 60 + now.second;

    return dos64k_utc_time(local);
}

/// Names: text of the code page, and %XX escapes of UTF-8, as UTF-8.

static int hex(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

/**
 * Converts @p length bytes of @p text into UTF-8 in @p out: the code page's characters, and, where @p escapes, each
 * %XX the byte it stands for, which is UTF-8's. False when an escape is broken, the UTF-8 is malformed or it does not
 * fit.
 */
static bool to_utf8(const char *text, size_t length, bool escapes, char *out, size_t size)
{
    const nls_codepage *codepage = nls_codepage_find(active_codepage());
    size_t              at       = 0;

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t i = 0; i < length;)
    {
        char     bytes[4];
        size_t   count;
        uint32_t character;

        if(escapes && text[i] == '%')
        {
            int high = i + 1 < length ? hex(text[i + 1]) : -1;
            int low  = i + 2 < length ? hex(text[i + 2]) : -1;

            if(high < 0 || low < 0) return false;

            bytes[0] = (char)(high << 4 | low);
            count    = 1;
            i += 3;
        }
        else if((uint8_t)text[i] < 0x80)
        {
            bytes[0] = text[i++];
            count    = 1;
        }
        else
        {
            i += nls_codepage_decode(codepage, NULL, text + i, length - i, &character);
            count = nls_utf8_encode(character, bytes);
        }

        if(at + count >= size) return false;

        base_memcpy(out + at, bytes, count);
        at += count;
    }

    out[at] = 0;

    // The escapes' bytes must make UTF-8.
    for(size_t i = 0; i < at;)
    {
        uint32_t character;
        size_t   used = nls_utf8_decode(out + i, at - i, &character);

        if(!used) return false;

        i += used;
    }

    return true;
}

/** What a name of NET's gives: the server, its port, the URL's user and method, the volume and the path below it. */
typedef struct
{
    char     server[256];
    uint16_t port;
    char     user[256];  ///< UTF-8; "" when the URL names none.
    char     uam[64];    ///< UTF-8; "" when the URL names none.
    char     volume[256];
    char     path[AFPFS_PATH_MAX];
} afp_name;

/** Splits "host[:port]" or "[v6]" "[v6]:port" of @p length bytes: false when it is broken. */
static bool split_host(const char *host, size_t length, afp_name *out)
{
    const char *end = host + length, *colon = NULL;
    const char *name = host;
    size_t      name_length;

    if(host[0] == '[')
    {
        const char *close = base_memchr(host, ']', length);

        if(!close) return false;

        name        = host + 1;
        name_length = (size_t)(close - name);
        colon       = close + 1 < end ? close + 1 : NULL;

        if(colon && *colon != ':') return false;
    }
    else
    {
        colon       = base_memchr(host, ':', length);
        name_length = colon ? (size_t)(colon - host) : length;
    }

    if(name_length < 2 || name_length >= sizeof(out->server)) return false;

    base_memcpy(out->server, name, name_length);
    out->server[name_length] = 0;
    out->port                = DSI_PORT;

    if(colon)
    {
        unsigned long port = 0;

        if(colon + 1 == end) return false;

        for(const char *p = colon + 1; p < end; p++)
        {
            if(*p < '0' || *p > '9') return false;

            port = port * 10 + (unsigned long)(*p - '0');

            if(port > 65535) return false;
        }

        if(!port) return false;

        out->port = (uint16_t)port;
    }

    return true;
}

/** Copies the volume and the path from @p text ("volume[/path]"), decoding %XX escapes where @p escapes. */
static bool split_volume(const char *text, bool escapes, afp_name *out)
{
    const char *slash  = base_strchr(text, '/');
    size_t      length = slash ? (size_t)(slash - text) : base_strlen(text);

    if(!length || !to_utf8(text, length, escapes, out->volume, sizeof(out->volume))) return false;

    out->path[0] = 0;

    if(!slash) return true;

    // "dir/sub/": empty names are dropped.
    const char *rest = slash + 1;

    if(!to_utf8(rest, base_strlen(rest), escapes, out->path, sizeof(out->path))) return false;

    for(size_t end = base_strlen(out->path); end && out->path[end - 1] == '/'; end--) out->path[end - 1] = 0;

    return true;
}

/**
 * Reads NET's name: server:volume[/path], or afp://[user[;AUTH=method]@]server[:port]/volume[/path]; with
 * @p server_only, afp://... without a volume. An error code of DOS64's, or 0.
 */
static int parse_name(const char *text, bool server_only, afp_name *out)
{
    base_memset(out, 0, sizeof(*out));

    if(!base_strncasecmp(text, "afp://", 6))
    {
        const char *authority = text + 6;
        const char *slash     = base_strchr(authority, '/');
        size_t      length    = slash ? (size_t)(slash - authority) : base_strlen(authority);
        const char *at        = NULL;

        for(size_t i = 0; i < length; i++)
            if(authority[i] == '@') at = authority + i;

        if(at)
        {
            size_t      user_length = (size_t)(at - authority);
            const char *auth        = NULL;

            // A password is never taken in a name, which NET USE's list shows.
            if(base_memchr(authority, ':', user_length)) return ERROR_INVALID_PARAMETER;

            for(size_t i = 0; i + 6 <= user_length; i++)
                if(!base_strncasecmp(authority + i, ";AUTH=", 6))
                {
                    auth = authority + i;
                    break;
                }

            size_t name_length = auth ? (size_t)(auth - authority) : user_length;

            if(!to_utf8(authority, name_length, true, out->user, sizeof(out->user))) return ERROR_INVALID_PARAMETER;

            if(auth && !to_utf8(auth + 6, (size_t)(at - auth - 6), true, out->uam, sizeof(out->uam)))
                return ERROR_INVALID_PARAMETER;

            length -= user_length + 1;
            authority = at + 1;
        }

        if(!split_host(authority, length, out)) return DOS64_E_BAD_NETWORK_PATH;

        if(server_only) return slash && slash[1] ? DOS64_E_BAD_NETWORK_PATH : 0;

        if(!slash || !slash[1]) return DOS64_E_BAD_NETWORK_NAME;

        return split_volume(slash + 1, true, out) ? 0 : DOS64_E_BAD_NETWORK_NAME;
    }

    if(server_only) return DOS64_E_BAD_NETWORK_PATH;

    // server:volume, the server a name, an IPv4 address or an IPv6 one in brackets, of more than one character.
    const char *colon;

    if(text[0] == '[')
    {
        const char *close = base_strchr(text, ']');

        colon = close ? close + 1 : NULL;
    }
    else
        colon = base_strchr(text, ':');

    if(!colon || *colon != ':' || colon[1] == '/' || colon[1] == '\\' || !colon[1]) return DOS64_E_BAD_NETWORK_PATH;

    if(!split_host(text, (size_t)(colon - text), out)) return DOS64_E_BAD_NETWORK_PATH;

    return split_volume(colon + 1, false, out) ? 0 : DOS64_E_BAD_NETWORK_NAME;
}

/// Sessions.

static void session_init(session *s)
{
    base_memset(s, 0, sizeof(*s));
    s->link.tcp  = -1;
    s->transport = (dsi_transport){link_send, link_receive, &s->link};
}

static void wipe_secrets(session *s)
{
    base_memset(s->password, 0, sizeof(s->password));
    base_memset(s->login_password, 0, sizeof(s->login_password));
    base_memset(s->utf8_password, 0, sizeof(s->utf8_password));
    s->login_password_length = 0;
}

/** Logs off and closes the connection. */
static void session_end(session *s)
{
    if(s->link.tcp >= 0 && s->logged_on)
    {
        afp_logout(&s->dsi);
        dsi_close_session(&s->dsi);
    }

    s->logged_on = false;
    link_close(&s->link);
}

static void session_free(session *s)
{
    session_end(s);
    wipe_secrets(s);

    if(s->buffer) dos64k_free(s->buffer);

    s->buffer = NULL;
}

/** The DOS64 error of a refused logon. */
static int logon_error(int32_t result)
{
    switch(result)
    {
        case AFP_USER_NOT_AUTH:
        case AFP_PARAM_ERR:
        case AFP_ACCESS_DENIED:
        case AFP_E_SERVER_NOT_AUTHENTIC:
        case AFP_PWD_EXPIRED_ERR:
        case AFP_PWD_NEEDS_CHANGE_ERR:
            return DOS64_E_NETWORK_ACCESS_DENIED;
        case AFP_NO_MORE_SESSIONS:
            return ERROR_REQ_NOT_ACCEP;
        case AFP_BAD_UAM:
        case AFP_E_BAD_UAM:
        case AFP_CALL_NOT_SUPPORTED:
            return ERROR_NOT_SUPPORTED;
        case AFP_E_NO_MEMORY:
            return ERROR_NOT_ENOUGH_MEMORY;
        default:
            return result >= AFP_E_DSI(0) && result < AFP_E_DSI(0x100) ? DOS64_E_BAD_NETWORK_PATH
                                                                       : DOS64_E_NETWORK_ACCESS_DENIED;
    }
}

/** The user and the password as the version's logon sends them: UTF-8, precomposed, on AFP 3, the Mac encoding on 2. */
static int logon_strings(session *s)
{
    char   password[sizeof(s->password) * 3];
    size_t length;

    if(!to_utf8(s->password, base_strlen(s->password), false, password, sizeof(password)))
        return DOS64_E_NETWORK_ACCESS_DENIED;

    nls_utf8_compose(password, base_strlen(password), s->utf8_password, sizeof(s->utf8_password));

    if(s->client.version >= AFP_VERSION_3_0)
    {
        base_strlcpy(s->login_user, s->user, sizeof(s->login_user));
        length =
            nls_utf8_compose(password, base_strlen(password), (char *)s->login_password, sizeof(s->login_password));
    }
    else
    {
        if(s->user[0] && nls_mac_from_utf8(s->client.mac, s->client.dbcs, s->user, base_strlen(s->user), s->login_user,
                                           sizeof(s->login_user)) == (size_t)-1)
        {
            dos64k_log("afp: %s: the user %s has a character AFP 2's encoding lacks", s->server, s->user);
            base_memset(password, 0, sizeof(password));
            return DOS64_E_NETWORK_ACCESS_DENIED;
        }

        if(!s->user[0]) s->login_user[0] = 0;

        length = nls_mac_from_utf8(s->client.mac, s->client.dbcs, password, base_strlen(password),
                                   (char *)s->login_password, sizeof(s->login_password));
    }

    base_memset(password, 0, sizeof(password));

    if(length == (size_t)-1)
    {
        dos64k_log("afp: %s: the password has a character the server's encoding lacks", s->server);
        return DOS64_E_NETWORK_ACCESS_DENIED;
    }

    s->login_password_length = length;
    return 0;
}

/** Logs on with @p uam: AFP's result. */
static int32_t log_on_with(session *s, afp_uam uam)
{
    s->logon = (afp_logon){s->client.version,
                           uam,
                           s->info.uam_names[uam][0] ? s->info.uam_names[uam] : NULL,
                           s->login_user,
                           s->login_password,
                           s->login_password_length,
                           random_bytes,
                           NULL,
                           dos64k_host_name(),  // Microsoft's UAMs: the computer's name, which the server shows.
                           s->user,
                           s->utf8_password};

    if(uam == AFP_UAM_CLEARTEXT)
        dos64k_log("afp: %s offers no stronger logon than Cleartxt Passwrd: the password crosses the network as it is",
                   s->server);

    return afp_login(&s->dsi, &s->logon);
}

/**
 * Connects to the session's server and logs on: FPGetSrvrInfo on a connection of its own, DSIOpenSession, the version,
 * the method the URL names or the strongest both know, then FPGetUserInfo. An error code of DOS64's, or 0.
 */
static int session_connect(session *s)
{
    int error;

    if(!s->buffer && !(s->buffer = dos64k_alloc(BUFFER))) return ERROR_NOT_ENOUGH_MEMORY;

    session_end(s);

    // FPGetSrvrInfo, DSIGetStatus's, on a connection the server closes after it.
    if((error = link_open(&s->link, s->server, s->port))) return error;

    dsi_init(&s->dsi, &s->transport, s->buffer, BUFFER, 0);

    dsi_status status = dsi_get_status(&s->dsi);
    bool       read   = status == DSI_OK && afp_parse_server_info(s->dsi.buffer, s->dsi.length, &s->info);

    link_close(&s->link);

    if(!read)
    {
        dos64k_log("afp: %s, port %u, answers no FPGetSrvrInfo (%s)", s->server, s->port, dsi_status_name(status));
        return DOS64_E_BAD_NETWORK_PATH;
    }

    afp_version version = afp_choose_version(s->info.versions);

    if(version == AFP_VERSION_NONE)
    {
        dos64k_log("afp: %s speaks no AFP version from 2.1 to 3.3 over TCP", s->server);
        return ERROR_NOT_SUPPORTED;
    }

    if((error = link_open(&s->link, s->server, s->port))) return error;

    dsi_init(&s->dsi, &s->transport, s->buffer, BUFFER, 0);
    status = dsi_open_session(&s->dsi, ATTENTION_QUANTUM);

    if(status != DSI_OK || s->dsi.error)
    {
        dos64k_log("afp: %s refused the session (%s, %ld)", s->server, dsi_status_name(status), (long)s->dsi.error);
        link_close(&s->link);
        return DOS64_E_BAD_NETWORK_PATH;
    }

    base_memset(&s->client, 0, sizeof(s->client));
    s->client.dsi     = &s->dsi;
    s->client.version = version;
    afp_client_set_codepage(&s->client, active_codepage(), NULL);

    if((error = logon_strings(s)))
    {
        session_end(s);
        return error;
    }

    int32_t  result = AFP_BAD_UAM;
    uint32_t tried  = 0;

    if(s->named != AFP_UAM_NONE)
    {
        // The method the URL named, which the server must offer, the password within its limit.
        if(!(s->info.uams & (1u << s->named)))
        {
            dos64k_log("afp: %s does not offer %s", s->server, afp_uam_string(s->named));
            session_end(s);
            return ERROR_NOT_SUPPORTED;
        }

        if(s->login_password_length > afp_uam_password_max(s->named))
        {
            dos64k_log("afp: the password is longer than %s takes", afp_uam_string(s->named));
            session_end(s);
            return ERROR_INVALID_PARAMETER;
        }

        s->uam = s->named;
        result = log_on_with(s, s->named);
    }
    else
        // The strongest left; a method the server refuses as unknown passes the logon to the next.
        while(result == AFP_BAD_UAM)
        {
            afp_uam uam = afp_choose_uam(s->info.uams, tried, s->user[0] != 0, s->login_password_length);

            if(uam == AFP_UAM_NONE)
            {
                dos64k_log("afp: %s offers no logon method this client knows%s", s->server,
                           s->user[0] ? " for the password" : " for a guest");
                session_end(s);
                return DOS64_E_NETWORK_ACCESS_DENIED;
            }

            tried |= 1u << uam;
            s->uam = uam;
            result = log_on_with(s, uam);
        }

    if(result != AFP_NO_ERR)
    {
        dos64k_log("afp: %s refused the logon of %s with %s, result %ld", s->server, s->user[0] ? s->user : "a guest",
                   afp_uam_string(s->uam), (long)result);
        session_end(s);
        return logon_error(result);
    }

    s->logged_on = true;

    // A password the server has expired, or wants changed, refuses the attachment.
    uint32_t user_id;

    result = s->uam == AFP_UAM_GUEST ? AFP_NO_ERR : afp_get_user_info(&s->client, &user_id);

    if(result == AFP_PWD_EXPIRED_ERR || result == AFP_PWD_NEEDS_CHANGE_ERR)
    {
        dos64k_log("afp: %s: the password of %s %s", s->server, s->user,
                   result == AFP_PWD_EXPIRED_ERR ? "has expired" : "must be changed");
        session_end(s);
        return DOS64_E_NETWORK_ACCESS_DENIED;
    }

    return 0;
}

/** A new DSI session to the session's server, not logged on, for Microsoft's password changes: AFP's result. */
static int32_t session_reopen(session *s)
{
    session_end(s);

    if(link_open(&s->link, s->server, s->port)) return AFP_E_DSI(DSI_E_TRANSPORT);

    dsi_init(&s->dsi, &s->transport, s->buffer, BUFFER, 0);

    dsi_status status = dsi_open_session(&s->dsi, ATTENTION_QUANTUM);

    if(status != DSI_OK) return AFP_E_DSI(status);

    // The change logs on: the session then ends as a logged-on one does.
    s->logged_on = true;
    return s->dsi.error;
}

/** Fills a session to @p name's server for @p user (UTF-8) with @p password, of the code page. */
static int session_setup(session *s, const afp_name *name, const char *user, const char *password)
{
    session_init(s);
    base_strlcpy(s->server, name->server, sizeof(s->server));
    s->port = name->port;
    base_strlcpy(s->user, user, sizeof(s->user));
    base_strlcpy(s->password, password, sizeof(s->password));
    s->named = AFP_UAM_NONE;

    if(name->uam[0] && (s->named = afp_uam_from_name(name->uam, base_strlen(name->uam))) == AFP_UAM_NONE)
    {
        dos64k_log("afp: the logon method %s is not one this client knows", name->uam);
        return ERROR_NOT_SUPPORTED;
    }

    return 0;
}

/** The user NET's dos64_net_use names, in UTF-8: the URL's, else its own (of the code page, its domain ignored). */
static bool user_of(const afp_name *name, const dos64_net_use *use, char *out, size_t size)
{
    if(name->user[0])
    {
        base_strlcpy(out, name->user, size);
        return true;
    }

    return to_utf8(use->user, base_strlen(use->user), false, out, size);
}

/// Drives.

/** The volume @p wanted (UTF-8) among FPGetSrvrParms' list, by its composed name without regard to case. */
static bool find_volume(session *s, const char *wanted, int32_t *server_time, afp_volume_name *out, char *shown,
                        size_t size)
{
    afp_volume_name *volumes = dos64k_alloc(VOLUMES_MAX * sizeof(afp_volume_name));
    size_t           count   = 0;
    bool             found   = false;

    if(!volumes) return false;

    int32_t result = afp_get_srvr_parms(&s->client, server_time, volumes, VOLUMES_MAX, &count);

    for(size_t i = 0; result == AFP_NO_ERR && i < count && i < VOLUMES_MAX && !found; i++)
    {
        char name[AFP_VOLUME_NAME_MAX * 3 + 1];

        if(afp_name_to_utf8(&s->client, volumes[i].name, volumes[i].length, name, sizeof(name)) != AFP_NO_ERR) continue;

        if(!nls_utf8_casecmp(name, wanted))
        {
            *out = volumes[i];
            base_strlcpy(shown, name, size);
            found = true;
        }
    }

    if(result != AFP_NO_ERR) dos64k_log("afp: %s: FPGetSrvrParms failed, result %ld", s->server, (long)result);

    dos64k_free(volumes);
    return found;
}

/**
 * The offset of the server's clock from DOS64's UTC, from FPGetSrvrParms' time, to the nearest minute: the seconds two
 * clocks set by the network differ by, and the time the reply took, would otherwise move every time shown.
 */
static int64_t clock_offset(int32_t server_time)
{
    int64_t utc = utc_now();

    if(!utc) return 0;

    int64_t offset = (int64_t)server_time - (utc - AFP_EPOCH);

    return (offset >= 0 ? offset + 30 : offset - 30) / 60 * 60;
}

/** FPOpenVol of the mount's volume, with its password when it has one: AFP's result. */
static int32_t open_volume(mount *m, afp_volume *parms)
{
    return afp_open_vol(&m->s.client, &m->volume, afp_volume_bitmap(&m->s.client),
                        m->volume_password_length ? m->volume_password : NULL, m->volume_password_length, parms);
}

/** FPGetSessionToken, where the server reconnects with tokens: kept for a reconnection. */
static void get_token(mount *m)
{
    m->token_length = 0;

    if(m->s.client.version < AFP_VERSION_3_1 || !(m->s.info.flags & AFP_SRVR_RECONNECT) || m->s.uam == AFP_UAM_GUEST)
        return;

    uint8_t id[12] = {'D', 'O', 'S', '6', '4', ' '};
    size_t  index  = (size_t)(m - mounts);

    id[6] = (uint8_t)index;
    dos64k_random(id + 7, 5);

    int32_t result = afp_get_session_token(&m->s.client, id, sizeof(id), boot_time, m->token, &m->token_length);

    if(result != AFP_NO_ERR)
    {
        dos64k_log("afp: %s gave no session token (result %ld): a reconnection opens the files again", m->s.server,
                   (long)result);
        m->token_length = 0;
    }
}

static void busy(void *context, bool on);

/**
 * Makes the connection again after it was lost: the logon, then FPDisconnectOldSession with the token, which keeps the
 * old session's forks and locks, or the volume opened again.
 */
static bool reconnect(void *context, uint16_t *volume, bool *kept)
{
    mount *m = context;

    *kept = false;

    if(m->dont_reconnect)
    {
        dos64k_log("afp: %s asked not to be reconnected: %s stays lost", m->s.server, m->name);
        return false;
    }

    m->busy = true;

    int error = session_connect(&m->s);

    if(!error && m->token_length)
    {
        int32_t result = afp_disconnect_old_session(&m->s.client, m->token, m->token_length);

        if(result == AFP_NO_ERR)
            *kept = true;
        else
            dos64k_log("afp: %s took back no old session (result %ld): the volume is opened again", m->s.server,
                       (long)result);
    }

    if(!error && !*kept)
    {
        afp_volume parms;
        int32_t    result = open_volume(m, &parms);

        if(result == AFP_NO_ERR)
            m->volume_id = parms.id;
        else
            error = DOS64_E_BAD_NETWORK_NAME;
    }

    if(!error) get_token(m);

    m->busy = false;

    if(error)
    {
        dos64k_log("afp: %s cannot be connected again", m->name);
        session_end(&m->s);
        return false;
    }

    *volume = m->volume_id;
    dos64k_log("afp: %s connected again%s", m->name, *kept ? ", its open files kept" : "");
    return true;
}

/** Takes the server's attentions: a shutdown, a message and the wish not to be reconnected are logged. */
static void attentions(mount *m)
{
    dsi_session *dsi = &m->s.dsi;

    while(dsi->attentions)
    {
        uint16_t code = dsi->attention;

        dsi->attentions = 0;

        if(code & AFP_ATTENTION_DONT_RECONNECT) m->dont_reconnect = true;

        if(code & (AFP_ATTENTION_SHUTDOWN | AFP_ATTENTION_CRASH))
            dos64k_log("afp: %s shuts down in %u minutes", m->s.server, (unsigned)(code & AFP_ATTENTION_MINUTES));

        if(code & AFP_ATTENTION_MESSAGE)
        {
            char message[AFP_MESSAGE_MAX * 3 + 1];

            if(afp_get_srvr_msg(&m->s.client, true, message, sizeof(message)) == AFP_NO_ERR && message[0])
                dos64k_log("afp: %s says: %s", m->s.server, message);
        }
    }
}

static void busy(void *context, bool on)
{
    mount *m = context;

    m->busy = on;

    if(!on && m->s.dsi.attentions)
    {
        m->busy = true;
        attentions(m);
        m->busy = false;
    }
}

/** Sends DSITickle on a session silent for TICKLE_MS, from the kernel's timer, unless a call is on it. */
static void tickle(void *context)
{
    mount *m = context;

    if(!m->used || m->busy || m->s.link.tcp < 0 || dos64k_ticks() - m->s.link.sent < TICKLE_MS) return;

    m->busy = true;

    // A server that dropped the connection is connected again at the next call.
    if(dsi_tickle(&m->s.dsi) != DSI_OK) link_close(&m->s.link);

    m->busy = false;
}

static uint64_t process_of(void *context)
{
    (void)context;
    return current_process();
}

static void log_message(void *context, const char *message)
{
    (void)context;
    dos64k_log("%s", message);
}

static void end(mount *m)
{
    if(m->tickle_timer >= 0) dos64k_timer_remove(m->tickle_timer);

    session_free(&m->s);
    base_memset(m, 0, sizeof(*m));
    m->s.link.tcp   = -1;
    m->tickle_timer = -1;
}

/** The volume was unmounted: the session is logged off and the connection goes. */
static void unmounted(void *context)
{
    mount *m = context;

    dos64k_log("afp: %s detached", m->name);
    end(m);
}

static mount *free_mount(void)
{
    for(int i = 0; i < MOUNTS; i++)
        if(!mounts[i].used)
        {
            mount *m = &mounts[i];

            base_memset(m, 0, sizeof(*m));
            m->s.link.tcp   = -1;
            m->tickle_timer = -1;
            return m;
        }

    return NULL;
}

static mount *attached_by(const char *name)
{
    for(int i = 0; i < MOUNTS; i++)
        if(mounts[i].used && !base_strcasecmp(mounts[i].attached, name)) return &mounts[i];

    return NULL;
}

/** Copies what the kernel gives with FSA_ATTACH, NET's dos64_net_use, its strings ended. */
static int use_of(const void *pParm, unsigned long length, dos64_net_use *use)
{
    if(!pParm || length < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    base_memcpy(use, pParm, sizeof(*use));

    if(use->size < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    use->unc[sizeof(use->unc) - 1]           = '\0';
    use->user[sizeof(use->user) - 1]         = '\0';
    use->password[sizeof(use->password) - 1] = '\0';
    return 0;
}

/**
 * The volume's own password NET USE gives after the name's terminating zero, in the code page, as FPOpenVol takes it:
 * at most eight bytes of the Macintosh encoding.
 */
static void volume_password_of(mount *m, const dos64_net_use *use)
{
    size_t length = base_strlen(use->unc);
    char   utf8[64];

    m->volume_password_length = 0;

    if(length + 2 >= sizeof(use->unc) || !use->unc[length + 1]) return;

    const char *password = use->unc + length + 1;
    size_t      typed    = base_strnlen(password, sizeof(use->unc) - length - 1);
    char        mac[16];
    size_t      converted;

    if(!to_utf8(password, typed, false, utf8, sizeof(utf8)) ||
       (converted = nls_mac_from_utf8(m->s.client.mac, m->s.client.dbcs, utf8, base_strlen(utf8), mac, sizeof(mac))) ==
           (size_t)-1)
        converted = 0;

    if(converted > sizeof(m->volume_password)) converted = sizeof(m->volume_password);

    base_memcpy(m->volume_password, mac, converted);
    m->volume_password_length = converted;
    base_memset(utf8, 0, sizeof(utf8));
    base_memset(mac, 0, sizeof(mac));
}

static const char *version_name(afp_version version) { return afp_version_string(version); }

/** Attaches a drive: the session logged on, the volume opened, its volume the VPB @p pvpfsd's. */
static int attach_volume(char *pDev, struct vpfsd *pvpfsd, const dos64_net_use *use)
{
    mount   *m = free_mount();
    afp_name name;
    char     user[256];
    int      error;

    if(!m) return ERROR_TOO_MANY_OPEN_FILES;

    if(!pvpfsd) return ERROR_INVALID_PARAMETER;

    if((error = parse_name(use->unc, false, &name))) return error;

    if(!user_of(&name, use, user, sizeof(user))) return DOS64_E_NETWORK_ACCESS_DENIED;

    if((error = session_setup(&m->s, &name, user, use->password))) return error;

    base_strlcpy(m->name, use->unc, sizeof(m->name));
    base_strlcpy(m->path, name.path, sizeof(m->path));
    m->used = true;  // From here, end() lets it go.

    if((error = session_connect(&m->s)))
    {
        end(m);
        return error;
    }

    int32_t server_time = 0;

    if(!find_volume(&m->s, name.volume, &server_time, &m->volume, m->volume_name, sizeof(m->volume_name)))
    {
        dos64k_log("afp: %s has no volume %s", m->s.server, name.volume);
        end(m);
        return DOS64_E_BAD_NETWORK_NAME;
    }

    // The volume's own password, asked for by NET USE when the server says it has one.
    volume_password_of(m, use);

    afp_volume parms;
    int32_t    result = open_volume(m, &parms);

    if(result == AFP_E_VOLUME_PASSWORD)
    {
        dos64k_log("afp: %s: the volume %s %s", m->s.server, m->volume_name,
                   m->volume_password_length ? "refused its password" : "has a password");
        end(m);
        return ERROR_INVALID_PASSWORD;
    }

    if(result != AFP_NO_ERR)
    {
        dos64k_log("afp: %s: FPOpenVol of %s refused, result %ld", m->s.server, m->volume_name, (long)result);
        end(m);
        return result == AFP_ACCESS_DENIED ? DOS64_E_NETWORK_ACCESS_DENIED : DOS64_E_BAD_NETWORK_NAME;
    }

    // Catalog nodes are found by directory ID: a flat volume, or one of variable IDs, has none to keep.
    if(parms.signature != AFP_VOL_FIXED_DIRID)
    {
        dos64k_log("afp: %s: the volume %s has no fixed directory IDs (signature %u)", m->s.server, m->volume_name,
                   (unsigned)parms.signature);
        afp_close_vol(&m->s.client, parms.id);
        end(m);
        return ERROR_NOT_SUPPORTED;
    }

    m->volume_id = parms.id;
    get_token(m);

    afpfs_options options = {m->name,       m->volume_name,           m->path, parms.id, parms.attributes,
                             parms.created, clock_offset(server_time)};
    afpfs_host    host    = {dos64k_alloc, dos64k_free, dos64k_local_time, dos64k_utc_time, busy,
                             reconnect,    process_of,  log_message,       unmounted,       m};
    fs_volume    *volume;
    fs_status     status = afpfs_mount(&m->s.client, &options, &host, &volume);

    if(status != FS_OK)
    {
        dos64k_log("afp: %s: the volume's root cannot be read", m->name);
        afp_close_vol(&m->s.client, parms.id);
        end(m);
        return status == FS_LOCKED ? DOS64_E_NETWORK_ACCESS_DENIED : DOS64_E_BAD_NETWORK_NAME;
    }

    base_strlcpy(m->attached, pDev, sizeof(m->attached));

    // The adapter has it from now on, and its release unmounts it, which ends the session.
    if(fsd_adopt(volume, pvpfsd, 0))
    {
        fs_unmount(volume);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    m->tickle_timer = dos64k_timer_add(TICKLE_MS, tickle, m);

    if(m->tickle_timer < 0) m->tickle_timer = -1;

    dos64k_log("afp: %s is %s, %s, %s%s%s", pDev, m->name, version_name(m->s.client.version),
               m->s.uam == AFP_UAM_GUEST ? "as a guest" : afp_uam_string(m->s.uam),
               m->s.uam == AFP_UAM_GUEST ? "" : " as ", m->s.uam == AFP_UAM_GUEST ? "" : m->s.user);
    return 0;
}

/** What FSA_ATTACH_INFO tells: NET's dos64_net_use_info, its drive the kernel's to fill in. */
static int attach_info(const mount *m, void *pParm, unsigned short *pLen)
{
    static const uint16_t dialects[AFP_VERSION_COUNT] = {
        [AFP_VERSION_2_1] = 0x0201, [AFP_VERSION_2_2] = 0x0202, [AFP_VERSION_2_3] = 0x0203, [AFP_VERSION_3_0] = 0x0300,
        [AFP_VERSION_3_1] = 0x0301, [AFP_VERSION_3_2] = 0x0302, [AFP_VERSION_3_3] = 0x0303,
    };
    dos64_net_use_info info;

    if(!pParm || !pLen) return ERROR_INVALID_PARAMETER;

    base_memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    base_strlcpy(info.unc, m->name, sizeof(info.unc));
    base_strlcpy(info.user, m->s.user, sizeof(info.user));
    info.guest     = m->s.uam == AFP_UAM_GUEST;
    info.connected = 1;  // A connection the server dropped is made again at the next call.
    info.dialect   = dialects[m->s.client.version];

    if(*pLen < sizeof(info)) return ERROR_BUFFER_OVERFLOW;

    base_memcpy(pParm, &info, sizeof(info));
    *pLen = sizeof(info);
    return 0;
}

DOS64_FSD_EXPORT int FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                               unsigned short *pLen)
{
    (void)pcdfsd;

    if(!pDev) return ERROR_INVALID_PARAMETER;

    // A volume is a drive; AFP has no printers.
    if(!base_strncasecmp(pDev, "\\DEV\\", 5)) return ERROR_NOT_SUPPORTED;

    switch(flag)
    {
        case FSA_ATTACH:
        {
            dos64_net_use use;
            int           error = use_of(pParm, pLen ? *pLen : 0, &use);

            if(!error && attached_by(pDev)) error = DOS64_E_ALREADY_ASSIGNED;

            if(!error) error = attach_volume(pDev, pvpfsd, &use);

            base_memset(&use, 0, sizeof(use));
            return error;
        }
        case FSA_DETACH:
            // The volume goes, which ends its session.
            return pvpfsd ? fsd_mount(NULL, MOUNT_RELEASE, NULL, pvpfsd, 0, NULL) : ERROR_INVALID_DRIVE;
        case FSA_ATTACH_INFO:
        {
            mount *m = attached_by(pDev);

            return m ? attach_info(m, pParm, pLen) : ERROR_INVALID_DRIVE;
        }
        default:
            return ERROR_INVALID_FUNCTION;
    }
}

/** UNC names are SMB's alone: AFP.IFS, without FSA_UNC, takes none, as a local file system's driver does. */
DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName) { return fsd_verifyuncname(flag, pName); }

// FS_FSCTL's redirector functions: NET VIEW, NET TIME and NET PASSWORD.

/** The attached drive's session with @p name's server and port, for NET TIME: NULL when there is none. */
static mount *mount_of_server(const afp_name *name)
{
    for(int i = 0; i < MOUNTS; i++)
        if(mounts[i].used && mounts[i].s.logged_on && !base_strcasecmp(mounts[i].s.server, name->server) &&
           mounts[i].s.port == name->port)
            return &mounts[i];

    return NULL;
}

/** A server's volume name in the code page, for NET VIEW: a character it lacks is a question mark. */
static void volume_in_codepage(session *s, const afp_volume_name *volume, char *out, size_t size)
{
    const nls_codepage *codepage = nls_codepage_find(active_codepage());
    char                utf8[AFP_VOLUME_NAME_MAX * 3 + 1];
    size_t              at = 0;

    if(!codepage) codepage = nls_codepage_find(437);

    if(afp_name_to_utf8(&s->client, volume->name, volume->length, utf8, sizeof(utf8)) != AFP_NO_ERR)
        base_strlcpy(utf8, "?", sizeof(utf8));

    for(size_t i = 0, length = base_strlen(utf8); i < length && at + 3 < size;)
    {
        char   bytes[2];
        size_t count = 0, used = nls_codepage_encode_utf8(codepage, NULL, utf8 + i, length - i, bytes, &count);

        if(!used)
        {
            uint32_t character;

            used     = nls_utf8_decode(utf8 + i, length - i, &character);
            used     = used ? used : 1;
            bytes[0] = '?';
            count    = 1;
        }

        base_memcpy(out + at, bytes, count);
        at += count;
        i += used;
    }

    out[at] = 0;
}

/** NET VIEW: the volumes that fit in @p pData, and in @p *plenDataIO the bytes all of them take. */
static int view(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData, unsigned long *plenDataIO)
{
    dos64_net_use use;
    afp_name      name;
    char          user[256];
    int           error = use_of(pParm, lenParm, &use);

    if(!error) error = parse_name(use.unc, true, &name);

    if(!error && !user_of(&name, &use, user, sizeof(user))) error = DOS64_E_NETWORK_ACCESS_DENIED;

    session *s = error ? NULL : dos64k_alloc(sizeof(session));

    if(!error && !s) error = ERROR_NOT_ENOUGH_MEMORY;

    if(!error) error = session_setup(s, &name, user, use.password);

    base_memset(&use, 0, sizeof(use));

    if(!error) error = session_connect(s);

    afp_volume_name *volumes = error ? NULL : dos64k_alloc(VOLUMES_MAX * sizeof(afp_volume_name));
    size_t           count   = 0;
    int32_t          time;

    if(!error && !volumes) error = ERROR_NOT_ENOUGH_MEMORY;

    if(!error && afp_get_srvr_parms(&s->client, &time, volumes, VOLUMES_MAX, &count) != AFP_NO_ERR)
        error = DOS64_E_BAD_NETWORK_PATH;

    if(!error)
    {
        dos64_net_share *shares = (dos64_net_share *)(void *)pData;
        size_t           max    = lenData / sizeof(dos64_net_share);

        if(count > VOLUMES_MAX) count = VOLUMES_MAX;

        for(size_t i = 0; i < count && i < max; i++)
        {
            base_memset(&shares[i], 0, sizeof(shares[i]));
            volume_in_codepage(s, &volumes[i], shares[i].name, sizeof(shares[i].name));
            shares[i].type = DOS64_SHARE_DISK;

            if(volumes[i].flags & AFP_SRVR_VOLUME_HAS_PASSWORD)
                base_strlcpy(shares[i].remark, "Has a volume password", sizeof(shares[i].remark));
        }

        if(plenDataIO) *plenDataIO = count * (unsigned long)sizeof(dos64_net_share);
    }

    if(volumes) dos64k_free(volumes);

    if(s)
    {
        session_free(s);
        dos64k_free(s);
    }

    return error;
}

/** NET TIME: the server's clock as a FILETIME, from FPGetSrvrParms of a drive's session or of a guest's. */
static int server_time(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData,
                       unsigned long *plenDataIO)
{
    char     text[260];
    afp_name name;
    int32_t  time  = 0;
    int      error = 0;

    if(!pParm || !lenParm || lenData < sizeof(uint64_t)) return ERROR_INVALID_PARAMETER;

    base_memcpy(text, pParm, lenParm < sizeof(text) ? lenParm : sizeof(text));
    text[sizeof(text) - 1] = '\0';

    if((error = parse_name(text, true, &name))) return error;

    mount *m = mount_of_server(&name);

    if(m)
    {
        afp_volume_name volume;
        size_t          count;

        m->busy = true;

        if(afp_get_srvr_parms(&m->s.client, &time, &volume, 1, &count) != AFP_NO_ERR) error = DOS64_E_BAD_NETWORK_PATH;

        m->busy = false;
    }
    else
    {
        // Without a drive of the server's, its guest asks; the URL's user has no password to log on with.
        session *s     = dos64k_alloc(sizeof(session));
        afp_name guest = name;

        guest.user[0] = 0;

        if(!s) return ERROR_NOT_ENOUGH_MEMORY;

        if(!(error = session_setup(s, &guest, "", "")) && !(error = session_connect(s)))
        {
            afp_volume_name volume;
            size_t          count;

            if(afp_get_srvr_parms(&s->client, &time, &volume, 1, &count) != AFP_NO_ERR)
                error = DOS64_E_BAD_NETWORK_PATH;
        }

        session_free(s);
        dos64k_free(s);
    }

    if(error) return error;

    uint64_t filetime = (uint64_t)((int64_t)time + AFP_EPOCH + FILETIME_EPOCH) * 10000000ull;

    base_memcpy(pData, &filetime, sizeof(filetime));

    if(plenDataIO) *plenDataIO = sizeof(filetime);

    return 0;
}

/** NET PASSWORD: FPChangePassword with the method the user logs on with, the old password the logon's. */
static int change_password(const char *pParm, unsigned long lenParm)
{
    dos64_net_password change;
    afp_name           name;
    char               user[256];
    int                error;

    if(!pParm || lenParm < sizeof(change)) return ERROR_INVALID_PARAMETER;

    base_memcpy(&change, pParm, sizeof(change));

    if(change.size < sizeof(change)) return ERROR_INVALID_PARAMETER;

    change.server[sizeof(change.server) - 1]             = '\0';
    change.user[sizeof(change.user) - 1]                 = '\0';
    change.old_password[sizeof(change.old_password) - 1] = '\0';
    change.new_password[sizeof(change.new_password) - 1] = '\0';

    session *s = dos64k_alloc(sizeof(session));

    if(!s)
        error = ERROR_NOT_ENOUGH_MEMORY;
    else if(!(error = parse_name(change.server, true, &name)))
    {
        if(name.user[0])
            base_strlcpy(user, name.user, sizeof(user));
        else if(!to_utf8(change.user, base_strlen(change.user), false, user, sizeof(user)))
            error = ERROR_INVALID_PARAMETER;

        if(!error && !user[0]) error = ERROR_INVALID_PARAMETER;  // The guest has no password.

        if(!error) error = session_setup(s, &name, user, change.old_password);

        if(!error) error = session_connect(s);

        if(!error && (!(s->info.flags & AFP_SRVR_CHANGE_PASSWORD) || s->uam == AFP_UAM_GUEST))
        {
            dos64k_log("afp: %s does not change passwords", s->server);
            error = ERROR_NOT_SUPPORTED;
        }

        if(!error)
        {
            // The new password as the logon's was made: UTF-8 on AFP 3, the Macintosh encoding on AFP 2.
            char   utf8[sizeof(change.new_password) * 3], spelled[256];
            size_t length = (size_t)-1;

            if(to_utf8(change.new_password, base_strlen(change.new_password), false, utf8, sizeof(utf8)))
                length = s->client.version >= AFP_VERSION_3_0
                             ? nls_utf8_compose(utf8, base_strlen(utf8), spelled, sizeof(spelled))
                             : nls_mac_from_utf8(s->client.mac, s->client.dbcs, utf8, base_strlen(utf8), spelled,
                                                 sizeof(spelled));

            int32_t result                 = length == (size_t)-1 ? AFP_PARAM_ERR : AFP_NO_ERR;
            char    composed[sizeof(utf8)] = {0};

            if(!result) nls_utf8_compose(utf8, base_strlen(utf8), composed, sizeof(composed));

            // Microsoft's UAMs change on a session of their own, which logs on again, as Microsoft's UAM does.
            if(!result && (s->uam == AFP_UAM_MS1 || s->uam == AFP_UAM_MS2 || s->uam == AFP_UAM_MS3))
                result = session_reopen(s);

            if(!result) result = afp_change_password(&s->dsi, &s->logon, (const uint8_t *)spelled, length, composed);

            base_memset(composed, 0, sizeof(composed));

            base_memset(utf8, 0, sizeof(utf8));
            base_memset(spelled, 0, sizeof(spelled));

            switch(result)
            {
                case AFP_NO_ERR:
                    error = 0;
                    break;
                case AFP_BAD_UAM:
                case AFP_CALL_NOT_SUPPORTED:
                    error = ERROR_NOT_SUPPORTED;
                    break;
                case AFP_PWD_SAME_ERR:
                case AFP_PWD_TOO_SHORT_ERR:
                case AFP_PWD_POLICY_ERR:
                case AFP_E_PASSWORD_TOO_LONG:
                    error = ERROR_INVALID_PASSWORD;
                    break;
                default:
                    error = DOS64_E_NETWORK_ACCESS_DENIED;
                    break;
            }

            dos64k_log("afp: password of %s on %s with %s: %s (result %ld)", s->user, s->server, afp_uam_string(s->uam),
                       error ? "not changed" : "changed", (long)result);
        }
    }

    base_memset(&change, 0, sizeof(change));

    if(s)
    {
        session_free(s);
        dos64k_free(s);
    }

    return error;
}

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    switch(func)
    {
        case FSCTL_FUNC_NET_VIEW:
            return view(pParm, lenParm, pData, lenData, plenDataIO);
        case FSCTL_FUNC_NET_SERVER_TIME:
            return server_time(pParm, lenParm, pData, lenData, plenDataIO);
        case FSCTL_FUNC_NET_PASSWORD:
            return change_password(pParm, lenParm);
        case FSCTL_FUNC_CODEPAGE:
        {
            unsigned short number;

            // AFP 2's names in the new code page's Macintosh encoding, AFP 3's hint that encoding's number; the
            // adapter makes the listings again.
            if(pParm && lenParm >= sizeof(number))
            {
                base_memcpy(&number, pParm, sizeof(number));

                for(int i = 0; i < MOUNTS; i++)
                    if(mounts[i].used) afp_client_set_codepage(&mounts[i].s.client, number, NULL);
            }

            return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO);
        }
        default:
            return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO);
    }
}

// The entry points: the adapter's, but for what an open, a close and a commit add.

/**
 * @p error, the adapter's, or the DOS error afpfs could not give it where it is the general failure the adapter made of
 * it. Called with the adapter's call, after afpfs_take_error() forgot an earlier one.
 */
static int passed(int error)
{
    int kept = afpfs_take_error();

    return error == ERROR_GEN_FAILURE && kept ? kept : error;
}

#define PASSED(call) (afpfs_take_error(), passed(call))

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    if(pfgenflag) *pfgenflag = 0;

    // A device the kernel attached has no current directory: AFP attaches none.
    if(!pcdfsi) return ERROR_NOT_SUPPORTED;

    int error = PASSED(fsd_opencreate(pcdfsi, pcdfsd, pName, iCurDirEnd, psffsi, psffsd, ulOpenMode, usOpenFlag,
                                      pusAction, usAttr, pcEABuf, pfgenflag));

    // The size and times FPOpenFork read, which the listing the name was found in may not have yet.
    fs_file *file = error ? NULL : fsd_file_of(psffsd);

    if(file)
    {
        uint64_t size;
        fs_time  c, m, a;

        afpfs_attributes(file, &size, &c, &m, &a);

        // A file the open truncated is empty now, whatever its fork's length was when it opened.
        if(pusAction && *pusAction == FILE_TRUNCATED) size = 0;

        psffsi->sfi_sizel = (long long)size;
        psffsi->sfi_ctime = (dos64_time){c.year, c.month, c.day, c.hour, c.minute, c.second, c.hundredths};
        psffsi->sfi_mtime = (dos64_time){m.year, m.month, m.day, m.hour, m.minute, m.second, m.hundredths};
        psffsi->sfi_atime = (dos64_time){a.year, a.month, a.day, a.hour, a.minute, a.second, a.hundredths};
    }

    return error;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    fs_file *file = fsd_file_of(psffsd);

    // A process's locks go with its last handle of the file.
    if(file && type == FS_CL_FORPROC) afpfs_unlock_process(file, current_process());

    return fsd_close(type, IOflag, psffsi, psffsd);
}

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi;

    fs_file *file = fsd_file_of(psffsd);

    return file ? afpfs_commit(file) : 0;
}

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{ return PASSED(fsd_read(psffsi, psffsd, pData, pLen, IOflag)); }

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{ return PASSED(fsd_write(psffsi, psffsd, pData, pLen, IOflag)); }

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{ return fsd_chgfileptrl(psffsi, psffsd, offset, type, IOflag); }

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{ return PASSED(fsd_fileinfo(flag, psffsi, psffsd, level, pData, cbData, IOflag)); }

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{ return PASSED(fsd_newsizel(psffsi, psffsd, len, IOflag)); }

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{ return PASSED(fsd_filelocksl(psffsi, psffsd, pUnLockRange, pLockRange, timeout, flags)); }

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{ return fsd_ioctl(psffsi, psffsd, cat, func, pParm, lenMaxParm, plenInOutParm, pData, lenMaxData, plenInOutData); }

DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                              char *pBoot)
{
    (void)flag, (void)pvpfsi, (void)pvpfsd, (void)hVPB, (void)pBoot;

    // A remote FSD's drives are attached, never mounted.
    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{ return fsd_chdir(flag, pcdfsi, pcdfsd, pDir, iCurDirEnd); }

DOS64_FSD_EXPORT int FS_DELETE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd)
{ return PASSED(fsd_delete(pcdfsi, pcdfsd, pFile, iCurDirEnd)); }

DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb)
{ fsd_exit(uid, pid, pdb); }

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{ return PASSED(fsd_fileattribute(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, pAttr)); }

DOS64_FSD_EXPORT int FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd) { return fsd_findclose(pfsfsi, pfsfsd); }

DOS64_FSD_EXPORT int FS_FINDFIRST(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                  unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData,
                                  unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                                  unsigned short flags)
{
    return PASSED(
        fsd_findfirst(pcdfsi, pcdfsd, pName, iCurDirEnd, attr, pfsfsi, pfsfsd, pData, cbData, pcMatch, level, flags));
}

DOS64_FSD_EXPORT int FS_FINDFROMNAME(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                     unsigned short *pcMatch, unsigned short level, unsigned long long position,
                                     char *pName, unsigned short flags)
{ return fsd_findfromname(pfsfsi, pfsfsd, pData, cbData, pcMatch, level, position, pName, flags); }

DOS64_FSD_EXPORT int FS_FINDNEXT(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                 unsigned short *pcMatch, unsigned short level, unsigned short flags)
{ return fsd_findnext(pfsfsi, pfsfsd, pData, cbData, pcMatch, level, flags); }

DOS64_FSD_EXPORT int FS_FLUSHBUF(unsigned short hVPB, unsigned short flag) { return fsd_flushbuf(hVPB, flag); }

DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                               unsigned short level)
{ return PASSED(fsd_fsinfo(flag, hVPB, pData, cbData, level)); }

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pMiniFSD, (void)pInfo;

    // It takes no parameters: a volume's server, user and method are NET USE's.
    for(const char *s = szParm ? szParm : ""; *s; s++)
        if(*s != ' ' && *s != '\t')
        {
            dos64k_print("AFP.IFS: takes no parameters; NET USE names the volume, the user and the method");
            return ERROR_INVALID_PARAMETER;
        }

    for(int i = 0; i < MOUNTS; i++)
    {
        mounts[i].s.link.tcp   = -1;
        mounts[i].tickle_timer = -1;
    }

    boot_time = (uint32_t)utc_now();

    if(!usInstance) dos64k_print("AFP.IFS: drives of AFP volumes, AFP 2.1 to 3.3, for NET USE X: server:volume");

    return 0;
}

DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                              char *pEABuf, unsigned short flags)
{ return PASSED(fsd_mkdir(pcdfsi, pcdfsd, pName, iCurDirEnd, pEABuf, flags)); }

DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                             char *pDst, unsigned short iDstCurDirEnd, unsigned short flags)
{ return PASSED(fsd_move(pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, flags)); }

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{ return PASSED(fsd_pathinfo(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, level, pData, cbData)); }

DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf) { return fsd_processname(pNameBuf); }

DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{ return PASSED(fsd_rmdir(pcdfsi, pcdfsd, pName, iCurDirEnd)); }

DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved) { return fsd_shutdown(type, reserved); }

DOS64_FSD_EXPORT int FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                             unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                             unsigned short nameType)
{ return fsd_copy(flag, pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, nameType); }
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
 * @file ftp.c
 * @brief FTP: transfers files to and from an FTP server, with TLS (FTPS), as Microsoft's TCP/IP's FTP did.
 *
 *     FTP [-v] [-n] [-i] [-d] [-g] [-A] [-s:file] [/TLS | /FTPS | /NOTLS] [/NOVERIFY] [host [port]]
 *
 * -v shows no server replies, -n does not log on when connecting, -i does not ask for each file of mget, mput and
 * mdelete, -d shows the commands sent, -g turns off wildcards in local names, -A logs on anonymously, and -s: reads
 * the commands (and the user's name and password) from a file. Switches start with '-' or '/'.
 *
 * TLS: unless /NOTLS, the client asks for TLS (AUTH TLS, RFC 4217) once connected; a server without it is used
 * without encryption after a warning, unless /TLS asked for it, and /FTPS speaks TLS from the start (implicit FTPS,
 * port 990 by default). The server's certificate is checked as <dos64/tls.h> checks one, and the user may accept
 * a refused one once or always; /NOVERIFY checks nothing. Data connections are protected too (PBSZ 0, PROT P),
 * resuming the control connection's TLS session, as servers want.
 *
 * Data connections are passive, EPSV first and PASV when the server lacks it, and always go to the control
 * connection's address, whatever PASV's answer names. The commands are those of Microsoft's FTP: !, ?, append,
 * ascii, bell, binary, bye, cd, close, debug, delete, dir, disconnect, get, glob, hash, help, lcd, literal, ls,
 * mdelete, mget, mkdir, mput, open, prompt, put, pwd, quit, quote, recv, remotehelp, rename, rmdir, send, status,
 * type, user and verbose, which may be shortened while they stay unique. ASCII transfers keep the bytes as they
 * are, since DOS text and FTP's network text both end lines with CR LF.
 */

#include <ctype.h>
#include <dos64.h>
#include <dos64/tls.h>
#include <shell/listing.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "protocol.h"

#define WORDS_MAX 16
#define HASH_STEP 2048  ///< Bytes for each hash mark.

enum
{
    TLS_AUTO,      ///< Asked for, and done without when the server lacks it.
    TLS_REQUIRED,  ///< Asked for, and the connection given up without it.
    TLS_IMPLICIT,  ///< From the start.
    TLS_OFF,
};

typedef struct
{
    int64_t    socket;
    dos64_tls *tls;
} channel;

static channel       control = {-1, NULL};
static bool          connected, logged_on, secure_data, epsv_lacking, server_binary;
static uint32_t      server_address;
static uint16_t      server_port;
static char          server_name[256];
static bool          verbose = true, prompting = true, hashing, bell, debugging, globbing = true, binary, anonymous;
static bool          auto_logon = true;
static int           tls_mode   = TLS_AUTO;
static unsigned      tls_flags;
static ftp_reply     reply;
static FILE         *script;
static volatile bool interrupted;

static uint8_t control_buffer[4096];
static size_t  control_length, control_at;

static int on_ctrl_c(void)
{
    interrupted = true;
    return 1;
}

static int64_t channel_send(channel *c, const void *data, size_t length)
{
    if(c->tls) return dos64_tls_send(c->tls, data, length);

    const uint8_t *at = data;

    for(size_t sent = 0; sent < length;)
    {
        int64_t r = dos64_send(c->socket, at + sent, length - sent);

        if(r < 0) return r;

        sent += (size_t)r;
    }

    return (int64_t)length;
}

static int64_t channel_receive(channel *c, void *data, size_t length)
{ return c->tls ? dos64_tls_receive(c->tls, data, length) : dos64_receive(c->socket, data, length); }

static void channel_close(channel *c)
{
    if(c->tls) dos64_tls_close(c->tls);

    if(c->socket >= 0) dos64_close_socket(c->socket);

    c->tls    = NULL;
    c->socket = -1;
}

static void drop_connection(void)
{
    channel_close(&control);
    connected = logged_on = secure_data = epsv_lacking = server_binary = false;
    control_length = control_at = 0;
}

/** Reads a line from the control connection, without its CR LF: false when the connection ended. */
static bool read_line(char *line, size_t size)
{
    size_t length = 0;

    for(;;)
    {
        if(control_at == control_length)
        {
            int64_t got = channel_receive(&control, control_buffer, sizeof(control_buffer));

            if(got <= 0) return false;

            control_length = (size_t)got;
            control_at     = 0;
        }

        char c = (char)control_buffer[control_at++];

        if(c == '\n') break;

        if(c != '\r' && length + 1 < size) line[length++] = c;
    }

    line[length] = '\0';
    return true;
}

/** Reads a reply, shown when verbose or an error: its code, or 421 when the connection ended. */
static int get_reply(void)
{
    char line[FTP_LINE_MAX];
    char lines[8][FTP_LINE_MAX];
    int  kept = 0;

    ftp_reply_start(&reply);

    do
    {
        if(!read_line(line, sizeof(line)))
        {
            printf("Connection closed by remote host.\n");
            drop_connection();
            reply.code = 421;
            return 421;
        }

        // A long reply shows as it comes when verbose; otherwise its last lines show if it is an error.
        if(verbose)
            printf("%s\n", line);
        else
        {
            if(kept == 8)
            {
                memmove(lines[0], lines[1], sizeof(lines[0]) * 7);
                kept = 7;
            }

            snprintf(lines[kept++], sizeof(lines[0]), "%s", line);
        }
    } while(!ftp_reply_line(&reply, line));

    if(!verbose && reply.code >= 400)
        for(int i = 0; i < kept; i++) printf("%s\n", lines[i]);

    if(reply.code == 421) drop_connection();

    return reply.code;
}

/** Sends a command, shown with -d (the password hidden): its reply's code. */
static int command(const char *format, ...)
{
    char    line[FTP_LINE_MAX + 2];
    va_list arguments;

    va_start(arguments, format);
    int length = vsnprintf(line, sizeof(line) - 2, format, arguments);
    va_end(arguments);

    if(length < 0 || (size_t)length >= sizeof(line) - 2) length = (int)strlen(line);

    if(debugging) printf("---> %s\n", strncmp(line, "PASS ", 5) ? line : "PASS ********");

    line[length++] = '\r';
    line[length++] = '\n';

    if(channel_send(&control, line, (size_t)length) < 0)
    {
        printf("Connection closed by remote host.\n");
        drop_connection();
        return 421;
    }

    return get_reply();
}

/** Reads a line of input: from the script with -s:, else typed, not shown when @p secret. False at its end. */
static bool read_input(const char *prompt, char *line, size_t size, bool secret)
{
    if(prompt) printf("%s", prompt);

    fflush(stdout);

    if(script)
    {
        if(!fgets(line, (int)size, script)) return false;

        line[strcspn(line, "\r\n")] = '\0';

        if(prompt) printf("%s\n", secret ? "" : line);

        return true;
    }

    if(!secret)
    {
        if(!fgets(line, (int)size, stdin)) return false;

        line[strcspn(line, "\r\n")] = '\0';
        return true;
    }

    size_t length = 0;

    for(;;)
    {
        int c = (int)(dos64_console_read(0) & 0xFF);

        if(c == '\r' || c == '\n') break;

        if(c == 8)
        {
            if(length) length--;
        }
        else if(c == 3)
        {
            length = 0;
            break;
        }
        else if(c && length + 1 < size)
            line[length++] = (char)c;
    }

    line[length] = '\0';
    printf("\n");
    return true;
}

/** Shows refused certificate @p certificate and asks whether to accept it: a DOS64_TLS_ACCEPT_*, or -1. */
static int ask_certificate(const dos64_tls_certificate *certificate)
{
    char fingerprint[96], line[16];

    dos64_tls_fingerprint(certificate->fingerprint, fingerprint, sizeof(fingerprint));
    printf("The certificate of %s port %u was refused: %s\n", certificate->host, certificate->port, certificate->why);

    if(certificate->changed) printf("It is NOT the certificate accepted for this server before.\n");

    printf("  Subject:     %s\n  Issuer:      %s\n  Valid:       %s to %s UTC\n  Fingerprint: %s\n",
           certificate->subject, certificate->issuer, certificate->valid_from, certificate->valid_to, fingerprint);

    // Whether to trust a server is the user's to say, at the console: a script of commands cannot know.
    printf("Accept it once, always, or not (O/A/N)? ");
    fflush(stdout);

    if(!fgets(line, sizeof(line), stdin)) return -1;

    int answer = toupper((unsigned char)line[0]);

    return answer == 'O' ? DOS64_TLS_ACCEPT_ONCE : answer == 'A' ? DOS64_TLS_ACCEPT_ALWAYS : -1;
}

/**
 * Runs TLS's handshake on @p socket, resuming the control connection's session when @p resume: the session, or
 * NULL. *@p retry says that the user accepted a refused certificate, and that connecting again will do.
 */
static dos64_tls *secure(int64_t socket, bool resume, bool *retry)
{
    int        error;
    dos64_tls *tls =
        resume ? dos64_tls_connect_resuming(socket, server_name, server_port, NULL, tls_flags, control.tls, &error)
               : dos64_tls_connect(socket, server_name, server_port, NULL, tls_flags, &error);

    if(retry) *retry = false;

    if(tls) return tls;

    char                  text[300];
    dos64_tls_certificate certificate;
    int                   how;

    if(retry && dos64_tls_refused(&certificate) && (how = ask_certificate(&certificate)) >= 0)
    {
        int64_t r = dos64_tls_accept(&certificate, how);

        if(r < 0) printf("The acceptance cannot be saved (error %lld).\n", (long long)-r);

        *retry = true;
        return NULL;
    }

    dos64_tls_error(error, text, sizeof(text));
    printf("TLS failed: %s.\n", text);
    return NULL;
}

/** Logs on as @p user, asking for what is missing: true when logged on. */
static bool log_on(const char *user, const char *password)
{
    char name[256], secret[256], prompt[300];

    if(anonymous && !user)
    {
        user     = "anonymous";
        password = "guest@";
    }

    if(!user)
    {
        snprintf(prompt, sizeof(prompt), "User (%s:(none)): ", server_name);

        if(!read_input(prompt, name, sizeof(name), false)) return false;

        user = name;
    }

    int code = command("USER %s", user);

    if(code == 331)
    {
        if(!password)
        {
            if(!read_input("Password:", secret, sizeof(secret), true)) return false;

            password = secret;
        }

        code = command("PASS %s", password);
    }

    if(code == 332)
    {
        if(!read_input("Account:", secret, sizeof(secret), false)) return false;

        code = command("ACCT %s", secret);
    }

    memset(secret, 0, sizeof(secret));
    logged_on = code == 230 || code == 202;

    if(!logged_on && connected) printf("Login failed.\n");

    return logged_on;
}

/** Why a connection could not be made, as Windows' FTP says it. */
static const char *connect_failure(int64_t error)
{
    switch(error)
    {
        case -DOS64_E_TIMED_OUT:
            return "Connection timed out";
        case -DOS64_E_HOST_UNREACHABLE:
            return "No route to host";
        case -DOS64_E_INTERRUPTED:
            return "Interrupted";
        default:
            return "Connection refused";
    }
}

/** Connects once: 1 when done, 0 on failure, -1 when a certificate was just accepted and connecting again will do. */
static int connect_once(void)
{
    bool    retry = false;
    int64_t r = control.socket = dos64_socket(DOS64_SOCKET_STREAM);

    if(r >= 0 && (r = dos64_set_socket_option(control.socket, DOS64_SOCKET_TIMEOUT, 60000)) >= 0)
        r = dos64_connect(control.socket, server_address, server_port);

    if(r < 0)
    {
        printf("> ftp: connect :%s\n", connect_failure(r));
        drop_connection();
        return 0;
    }

    connected = true;
    printf("Connected to %s.\n", server_name);

    if(tls_mode == TLS_IMPLICIT && !(control.tls = secure(control.socket, false, &retry)))
    {
        drop_connection();
        return retry ? -1 : 0;
    }

    if(get_reply() / 100 != 2)
    {
        drop_connection();
        return 0;
    }

    if(tls_mode == TLS_AUTO || tls_mode == TLS_REQUIRED)
    {
        if(command("AUTH TLS") == 234)
        {
            if(!(control.tls = secure(control.socket, false, &retry)))
            {
                drop_connection();
                return retry ? -1 : 0;
            }
        }
        else if(!connected)
            return 0;
        else if(tls_mode == TLS_REQUIRED)
        {
            printf("The server does not offer TLS: the connection is closed.\n");
            command("QUIT");
            drop_connection();
            return 0;
        }
        else
            printf("The server does not offer TLS: the password and the files go unencrypted.\n");
    }

    if(control.tls)
    {
        if(command("PBSZ 0") / 100 == 2 && command("PROT P") / 100 == 2)
            secure_data = true;
        else if(connected)
            printf("The server does not protect data connections: the files go unencrypted.\n");

        if(verbose && connected)
            printf("TLS: %s, %s.\n", dos64_tls_version(control.tls), dos64_tls_cipher(control.tls));
    }

    return connected ? 1 : 0;
}

static void open_connection(const char *host, const char *port_text)
{
    if(connected)
    {
        printf("Already connected to %s, use disconnect first.\n", server_name);
        return;
    }

    unsigned long port = port_text ? strtoul(port_text, NULL, 10) : tls_mode == TLS_IMPLICIT ? 990 : 21;

    if(!port || port > 65535)
    {
        printf("Invalid port.\n");
        return;
    }

    if(dos64_net_resolve(host, &server_address, 1) < 1)
    {
        printf("Unknown host %s.\n", host);
        return;
    }

    snprintf(server_name, sizeof(server_name), "%s", host);
    server_port = (uint16_t)port;

    int r = connect_once();

    if(r < 0) r = connect_once();

    if(r > 0 && auto_logon) log_on(NULL, NULL);
}

/** Opens a passive data connection: false when the server refused one or it cannot be reached. */
static bool open_data(channel *data)
{
    uint16_t port = 0;
    uint32_t address;

    data->socket = -1;
    data->tls    = NULL;

    if(!epsv_lacking)
    {
        int code = command("EPSV");

        if(code == 229 && ftp_parse_epsv(reply.first, &port))
            ;
        else if(code >= 500)
            epsv_lacking = true;
        else if(!connected)
            return false;
    }

    // PASV's address is not used: data goes to the server the control connection reaches, as NAT wants, and as no
    // bounce to another host can then happen.
    if(!port && (command("PASV") != 227 || !ftp_parse_pasv(reply.first, &address, &port)))
    {
        if(connected) printf("Passive mode refused.\n");

        return false;
    }

    data->socket = dos64_socket(DOS64_SOCKET_STREAM);

    if(data->socket < 0 || dos64_set_socket_option(data->socket, DOS64_SOCKET_TIMEOUT, 60000) < 0 ||
       dos64_connect(data->socket, server_address, port) < 0)
    {
        printf("> ftp: cannot open the data connection\n");
        channel_close(data);
        return false;
    }

    return true;
}

enum
{
    TO_FILE,
    TO_SCREEN,
    TO_MEMORY,
};

/** Where a transfer goes or comes from. */
typedef struct
{
    int    kind;
    FILE  *file;
    char  *memory;  ///< TO_MEMORY: what came, zero-terminated.
    size_t length, size;
} sink;

static void put_memory(sink *s, const uint8_t *data, size_t length)
{
    if(s->length + length + 1 > s->size)
    {
        size_t size   = (s->length + length + 1) * 2;
        char  *bigger = realloc(s->memory, size);

        if(!bigger) return;

        s->memory = bigger;
        s->size   = size;
    }

    memcpy(s->memory + s->length, data, length);
    s->length += length;
    s->memory[s->length] = '\0';
}

/** Sets the server's type to the transfer's: binary or ASCII. */
static bool set_type(bool want_binary)
{
    if(server_binary == want_binary) return true;

    if(command(want_binary ? "TYPE I" : "TYPE A") != 200) return false;

    server_binary = want_binary;
    return true;
}

/** The ascii and binary commands: the type for transfers, which the server is told at once when connected. */
static void choose_type(bool want_binary)
{
    binary = want_binary;

    if(!connected)
    {
        printf("Type set to %c.\n", want_binary ? 'I' : 'A');
        return;
    }

    if(command(want_binary ? "TYPE I" : "TYPE A") == 200) server_binary = want_binary;
}

/**
 * Runs transfer command @p text, sending @p s's file when @p upload, else receiving into @p s: true when the server
 * says it went well. Shows hash marks and how fast it went, unless into memory.
 */
static bool transfer(const char *text, sink *s, bool upload)
{
    channel data;

    if(!connected)
    {
        printf("Not connected.\n");
        return false;
    }

    if(!open_data(&data)) return false;

    int code = command("%s", text);

    if(code / 100 != 1)
    {
        channel_close(&data);
        return false;
    }

    if(secure_data && !(data.tls = secure(data.socket, true, NULL)))
    {
        channel_close(&data);
        get_reply();
        return false;
    }

    static uint8_t buffer[32768];
    uint64_t       bytes = 0, marks = 0;
    int64_t        start  = dos64_microseconds();
    bool           failed = false;

    interrupted = false;

    for(;;)
    {
        int64_t n;

        if(interrupted)
        {
            printf("\nTransfer stopped.\n");
            failed = true;
            break;
        }

        if(upload)
        {
            n = (int64_t)fread(buffer, 1, sizeof(buffer), s->file);

            if(n <= 0) break;

            if(channel_send(&data, buffer, (size_t)n) < 0)
            {
                failed = true;
                break;
            }
        }
        else
        {
            n = channel_receive(&data, buffer, sizeof(buffer));

            if(n == 0) break;

            if(n < 0)
            {
                failed = true;
                break;
            }

            if(s->kind == TO_FILE)
                fwrite(buffer, 1, (size_t)n, s->file);
            else if(s->kind == TO_MEMORY)
                put_memory(s, buffer, (size_t)n);
            else
                for(int64_t i = 0; i < n; i++)
                    if(buffer[i] != '\r') putchar(buffer[i]);
        }

        bytes += (uint64_t)n;

        if(hashing && s->kind != TO_MEMORY)
            for(; marks < bytes / HASH_STEP; marks++) putchar('#');
    }

    // The end of the data tells the server that an upload is complete.
    channel_close(&data);

    if(hashing && marks) printf("\n");

    code = get_reply();

    if(bell) printf("\a");

    if(s->kind != TO_MEMORY && code / 100 == 2 && !failed)
    {
        double seconds = (double)(dos64_microseconds() - start) / 1e6;

        if(seconds < 0.01) seconds = 0.01;

        printf("ftp: %llu bytes %s in %.2fSeconds %.2fKbytes/sec.\n", (unsigned long long)bytes,
               upload ? "sent" : "received", seconds, (double)bytes / 1024.0 / seconds);
    }

    return code / 100 == 2 && !failed;
}

/** The last part of remote path @p path, as a local name. */
static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash ? slash + 1 : path;
}

/** The name part of local path @p path. */
static const char *local_name(const char *path)
{
    const char *at = path;

    for(const char *c = path; *c; c++)
        if(*c == '\\' || *c == '/' || *c == ':') at = c + 1;

    return at;
}

static bool get_file(const char *remote, const char *local)
{
    char text[FTP_LINE_MAX];
    sink s = {TO_FILE, fopen(local, "wb"), NULL, 0, 0};

    if(!s.file)
    {
        printf("%s: cannot be created.\n", local);
        return false;
    }

    snprintf(text, sizeof(text), "RETR %s", remote);

    bool done = set_type(binary) && transfer(text, &s, false);

    fclose(s.file);
    return done;
}

static bool put_file(const char *local, const char *remote, bool append)
{
    char text[FTP_LINE_MAX];
    sink s = {TO_FILE, fopen(local, "rb"), NULL, 0, 0};

    if(!s.file)
    {
        printf("%s: File not found\n", local);
        return false;
    }

    snprintf(text, sizeof(text), "%s %s", append ? "APPE" : "STOR", remote);

    bool done = set_type(binary) && transfer(text, &s, true);

    fclose(s.file);
    return done;
}

/** Asks whether to do @p what to @p name, unless prompting is off: true for yes. */
static bool confirm(const char *what, const char *name)
{
    char line[16], prompt[FTP_LINE_MAX];

    if(!prompting) return true;

    snprintf(prompt, sizeof(prompt), "%s %s? ", what, name);

    if(!read_input(prompt, line, sizeof(line), false)) return false;

    return toupper((unsigned char)line[0]) != 'N';
}

/** The remote names @p pattern matches, from NLST, one a line in a new buffer: NULL when none. */
static char *remote_names(const char *pattern)
{
    char text[FTP_LINE_MAX];
    sink s = {TO_MEMORY, NULL, NULL, 0, 0};

    snprintf(text, sizeof(text), "NLST %s", pattern);

    bool was_verbose = verbose;

    verbose = false;

    bool done = transfer(text, &s, false);

    verbose = was_verbose;

    if(!done || !s.memory)
    {
        free(s.memory);
        return NULL;
    }

    return s.memory;
}

/** Calls @p action for each remote name @p pattern matches. */
static void each_remote(const char *pattern, const char *what, bool (*action)(const char *))
{
    char *names = remote_names(pattern);

    if(!names) return;

    for(char *line = strtok(names, "\r\n"); line && connected && !interrupted; line = strtok(NULL, "\r\n"))
        if(*line && confirm(what, line)) action(line);

    free(names);
}

static bool get_one(const char *name) { return get_file(name, base_name(name)); }

static bool delete_one(const char *name) { return command("DELE %s", name) / 100 == 2; }

/** Asks for argument @p index of @p words when it is missing, with @p prompt: false when none is given. */
static bool need(char **words, int *count, int index, const char *prompt, char *space, size_t size)
{
    if(*count > index) return true;

    if(!read_input(prompt, space, size, false) || !*space) return false;

    words[index] = space;
    *count       = index + 1;
    return true;
}

static void show_status(void)
{
    if(connected)
        printf("Connected to %s port %u%s.\n", server_name, server_port,
               control.tls ? (secure_data ? ", with TLS for commands and data" : ", with TLS for commands only")
                           : ", without TLS");
    else
        printf("Not connected.\n");

    printf("Type: %s; Verbose: %s; Bell: %s; Prompting: %s; Globbing: %s\n", binary ? "binary" : "ascii",
           verbose ? "On" : "Off", bell ? "On" : "Off", prompting ? "On" : "Off", globbing ? "On" : "Off");
    printf("Debugging: %s; Hash mark printing: %s\n", debugging ? "On" : "Off", hashing ? "On" : "Off");
}

/** Runs @p rest with the shell, or the shell itself when it is empty, until EXIT. */
static void run_shell(const char *rest)
{
    const char *comspec = getenv("COMSPEC");
    char        line[FTP_LINE_MAX];

    if(!comspec) comspec = "C:\\COMMAND.COM";

    if(*rest)
        snprintf(line, sizeof(line), "/C %s", rest);
    else
        line[0] = '\0';

    dos64_exec(comspec, line, NULL, 0);
}

static const struct
{
    const char *name;
    const char *help;
} help_texts[] = {
    {         "!",                                "escape to the shell"},
    {         "?",                       "print local help information"},
    {    "append",                                   "append to a file"},
    {     "ascii",                            "set ascii transfer type"},
    {      "bell",                        "beep when command completed"},
    {    "binary",                           "set binary transfer type"},
    {       "bye",                     "terminate ftp session and exit"},
    {        "cd",                    "change remote working directory"},
    {     "close",                              "terminate ftp session"},
    {     "debug",                              "toggle debugging mode"},
    {    "delete",                                 "delete remote file"},
    {       "dir",                  "list contents of remote directory"},
    {"disconnect",                              "terminate ftp session"},
    {       "get",                                       "receive file"},
    {      "glob", "toggle metacharacter expansion of local file names"},
    {      "hash",    "toggle printing `#' for each buffer transferred"},
    {      "help",                       "print local help information"},
    {       "lcd",                     "change local working directory"},
    {   "literal",                         "send arbitrary ftp command"},
    {        "ls",                 "nlist contents of remote directory"},
    {   "mdelete",                              "delete multiple files"},
    {      "mget",                                 "get multiple files"},
    {     "mkdir",               "make directory on the remote machine"},
    {      "mput",                                "send multiple files"},
    {      "open",                              "connect to remote ftp"},
    {    "prompt",   "force interactive prompting on multiple commands"},
    {       "put",                                      "send one file"},
    {       "pwd",          "print working directory on remote machine"},
    {      "quit",                     "terminate ftp session and exit"},
    {     "quote",                         "send arbitrary ftp command"},
    {      "recv",                                       "receive file"},
    {"remotehelp",                        "get help from remote server"},
    {    "rename",                                        "rename file"},
    {     "rmdir",             "remove directory on the remote machine"},
    {      "send",                                      "send one file"},
    {    "status",                                "show current status"},
    {      "type",                             "set file transfer type"},
    {      "user",                          "send new user information"},
    {   "verbose",                                "toggle verbose mode"},
};

#define COMMAND_COUNT (sizeof(help_texts) / sizeof(help_texts[0]))

/** The command @p word names, exactly or as the start of only one: its index, -1 for none, -2 for several. */
static int find_command(const char *word)
{
    int    found  = -1;
    size_t length = strlen(word);

    for(size_t i = 0; i < COMMAND_COUNT; i++)
    {
        if(!dos64_stricmp(word, help_texts[i].name)) return (int)i;

        if(!dos64_strnicmp(word, help_texts[i].name, length)) found = found == -1 ? (int)i : -2;
    }

    return found;
}

static void help(int count, char **words)
{
    if(count < 2)
    {
        printf("Commands may be abbreviated.  Commands are:\n\n");

        for(size_t i = 0; i < COMMAND_COUNT; i++)
            printf("%-15s%s", help_texts[i].name, (i % 5 == 4 || i == COMMAND_COUNT - 1) ? "\n" : "");

        return;
    }

    for(int i = 1; i < count; i++)
    {
        int found = find_command(words[i]);

        if(found >= 0)
            printf("%-15s%s\n", help_texts[found].name, help_texts[found].help);
        else
            printf("%s command %s.\n", found == -2 ? "Ambiguous" : "Invalid", words[i]);
    }
}

static void toggle(bool *flag, const char *name)
{
    *flag = !*flag;
    printf("%s %s .\n", name, *flag ? "ON" : "OFF");
}

/** Runs a command line: false to end FTP. */
static bool run(char *line)
{
    char  copy[FTP_LINE_MAX], space[3][FTP_LINE_MAX];
    char *words[WORDS_MAX];

    snprintf(copy, sizeof(copy), "%s", line);

    // "!command" needs no space after the mark.
    char *start = line + strspn(line, " \t");

    if(*start == '!')
    {
        char *rest = start + 1;

        run_shell(rest + strspn(rest, " \t"));
        return true;
    }

    int count = ftp_split(line, words, WORDS_MAX);

    if(!count) return true;

    int found = find_command(words[0]);

    if(found < 0)
    {
        printf("%s command.\n", found == -2 ? "Ambiguous" : "Invalid");
        return true;
    }

    const char *name = help_texts[found].name;

    if(!strcmp(name, "bye") || !strcmp(name, "quit"))
    {
        if(connected)
        {
            command("QUIT");
            drop_connection();
        }

        return false;
    }

    if(!strcmp(name, "?") || !strcmp(name, "help"))
        help(count, words);
    else if(!strcmp(name, "ascii"))
        choose_type(false);
    else if(!strcmp(name, "binary"))
        choose_type(true);
    else if(!strcmp(name, "type"))
    {
        if(count < 2)
            printf("Using %s mode to transfer files.\n", binary ? "binary" : "ascii");
        else if(!dos64_stricmp(words[1], "binary") || !dos64_stricmp(words[1], "image"))
            choose_type(true);
        else if(!dos64_stricmp(words[1], "ascii"))
            choose_type(false);
        else
            printf("%s: unknown mode.\n", words[1]);
    }
    else if(!strcmp(name, "bell"))
        toggle(&bell, "Bell mode");
    else if(!strcmp(name, "debug"))
        toggle(&debugging, "Debugging");
    else if(!strcmp(name, "glob"))
        toggle(&globbing, "Globbing");
    else if(!strcmp(name, "hash"))
        toggle(&hashing, "Hash mark printing");
    else if(!strcmp(name, "prompt"))
        toggle(&prompting, "Interactive mode");
    else if(!strcmp(name, "verbose"))
        toggle(&verbose, "Verbose mode");
    else if(!strcmp(name, "status"))
        show_status();
    else if(!strcmp(name, "lcd"))
    {
        char directory[DOS64_DIRECTORY_MAX];

        if(count > 1 && dos64_chdir(words[1]) < 0)
            printf("%s: File not found\n", words[1]);
        else if(dos64_getcwd(0, directory, sizeof(directory)) >= 0)
            printf("Local directory now %s.\n", directory);
    }
    else if(!strcmp(name, "open"))
    {
        if(need(words, &count, 1, "To ", space[0], sizeof(space[0])))
            open_connection(words[1], count > 2 ? words[2] : NULL);
    }
    else if(!connected)
        printf("Not connected.\n");
    else if(!strcmp(name, "close") || !strcmp(name, "disconnect"))
    {
        command("QUIT");
        drop_connection();
    }
    else if(!strcmp(name, "user"))
    {
        if(need(words, &count, 1, "Username ", space[0], sizeof(space[0])))
            log_on(words[1], count > 2 ? words[2] : NULL);
    }
    else if(!strcmp(name, "literal") || !strcmp(name, "quote"))
    {
        if(need(words, &count, 1, "Command line to send ", space[0], sizeof(space[0])))
        {
            const char *rest = copy + strspn(copy, " \t");

            rest += strcspn(rest, " \t");
            rest += strspn(rest, " \t");
            command("%s", count > 1 && *rest ? rest : words[1]);
        }
    }
    else if(!strcmp(name, "remotehelp"))
        count > 1 ? command("HELP %s", words[1]) : command("HELP");
    else if(!strcmp(name, "pwd"))
        command("PWD");
    else if(!strcmp(name, "cd"))
    {
        if(need(words, &count, 1, "Remote directory ", space[0], sizeof(space[0])))
            command(strcmp(words[1], "..") ? "CWD %s" : "CDUP", words[1]);
    }
    else if(!strcmp(name, "mkdir"))
    {
        if(need(words, &count, 1, "Directory name ", space[0], sizeof(space[0]))) command("MKD %s", words[1]);
    }
    else if(!strcmp(name, "rmdir"))
    {
        if(need(words, &count, 1, "Directory name ", space[0], sizeof(space[0]))) command("RMD %s", words[1]);
    }
    else if(!strcmp(name, "delete"))
    {
        if(need(words, &count, 1, "Remote file ", space[0], sizeof(space[0]))) command("DELE %s", words[1]);
    }
    else if(!strcmp(name, "rename"))
    {
        if(need(words, &count, 1, "From name ", space[0], sizeof(space[0])) &&
           need(words, &count, 2, "To name ", space[1], sizeof(space[1])) && command("RNFR %s", words[1]) == 350)
            command("RNTO %s", words[2]);
    }
    else if(!strcmp(name, "dir") || !strcmp(name, "ls"))
    {
        char text[FTP_LINE_MAX];
        sink s = {TO_SCREEN, NULL, NULL, 0, 0};

        if(count > 2 && !(s.file = fopen(words[2], "wb")))
            printf("%s: cannot be created.\n", words[2]);
        else
        {
            if(s.file) s.kind = TO_FILE;

            snprintf(text, sizeof(text), "%s%s%s", name[0] == 'd' ? "LIST" : "NLST", count > 1 ? " " : "",
                     count > 1 ? words[1] : "");
            transfer(text, &s, false);

            if(s.file) fclose(s.file);
        }
    }
    else if(!strcmp(name, "get") || !strcmp(name, "recv"))
    {
        if(need(words, &count, 1, "Remote file ", space[0], sizeof(space[0])))
            get_file(words[1], count > 2 ? words[2] : base_name(words[1]));
    }
    else if(!strcmp(name, "put") || !strcmp(name, "send") || !strcmp(name, "append"))
    {
        if(need(words, &count, 1, "Local file ", space[0], sizeof(space[0])))
            put_file(words[1], count > 2 ? words[2] : local_name(words[1]), name[0] == 'a');
    }
    else if(!strcmp(name, "mget") || !strcmp(name, "mdelete"))
    {
        if(need(words, &count, 1, "Remote files ", space[0], sizeof(space[0])))
            for(int i = 1; i < count && connected; i++)
                each_remote(words[i], name, name[1] == 'g' ? get_one : delete_one);
    }
    else if(!strcmp(name, "mput"))
    {
        if(need(words, &count, 1, "Local files ", space[0], sizeof(space[0])))
            for(int i = 1; i < count && connected && !interrupted; i++)
            {
                dos64_find_data found;
                int64_t         search = globbing ? dos64_find_first(words[i], 0, &found) : -1;
                char            path[DOS64_DIRECTORY_MAX + DOS64_NAME_MAX];
                size_t          directory = (size_t)(local_name(words[i]) - words[i]);

                if(!globbing)
                {
                    if(confirm("mput", words[i])) put_file(words[i], local_name(words[i]), false);

                    continue;
                }

                if(search < 0) printf("%s: File not found\n", words[i]);

                for(int64_t more = search; more >= 0 && connected; more = dos64_find_next(search, &found))
                {
                    char listed[sizeof(path)];

                    snprintf(path, sizeof(path), "%.*s%s", (int)directory, words[i], found.name);

                    // Asked by the alias of a name the code page does not spell; the server gets the name itself.
                    if(confirm("mput", shell_list_path(path, listed, sizeof(listed))))
                        put_file(path, found.name, false);
                }

                if(search >= 0) dos64_find_close(search);
            }
    }

    return true;
}

static int usage(void)
{
    printf("Copies files to and from an FTP server, with TLS when the server has it, and\n"
           "takes commands at its ftp> prompt.\n\n"
           "FTP [-v] [-n] [-i] [-d] [-g] [-A] [-s:filename] [/TLS | /FTPS | /NOTLS]\n"
           "    [/NOVERIFY] [host [port]]\n\n"
           "  -v           Does not show what the server answers.\n"
           "  -n           Does not log on by itself after connecting.\n"
           "  -i           Does not ask about each file of mget, mput and mdelete.\n"
           "  -d           Shows the commands sent to the server.\n"
           "  -g           Takes * and ? in local names literally (see glob).\n"
           "  -s:filename  Runs the commands in filename in place of the keyboard.\n"
           "  -A           Logs on as anonymous.\n"
           "  /TLS         Closes the connection when the server has no TLS.\n"
           "  /FTPS        Speaks TLS from the start, on port 990 unless given.\n"
           "  /NOTLS       Does not ask for TLS.\n"
           "  /NOVERIFY    Does not check the server's certificate.\n"
           "  host         The server, by name or address, to connect to.\n"
           "  port         The server's port: 21, or 990 with /FTPS, unless given.\n");
    return 1;
}

int main(int argc, char **argv)
{
    const char *host = NULL, *port = NULL;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '-' && a[0] != '/')
        {
            if(!host)
                host = a;
            else if(!port)
                port = a;
            else
                return usage();

            continue;
        }

        if(!dos64_stricmp(a + 1, "TLS"))
            tls_mode = TLS_REQUIRED;
        else if(!dos64_stricmp(a + 1, "FTPS"))
            tls_mode = TLS_IMPLICIT;
        else if(!dos64_stricmp(a + 1, "NOTLS"))
            tls_mode = TLS_OFF;
        else if(!dos64_stricmp(a + 1, "NOVERIFY"))
            tls_flags |= DOS64_TLS_NO_VERIFY;
        else if(a[1] == '?')
            return usage(), 0;
        else if(a[1] == 'v' && !a[2])
            verbose = false;
        else if(a[1] == 'n' && !a[2])
            auto_logon = false;
        else if(a[1] == 'i' && !a[2])
            prompting = false;
        else if(a[1] == 'd' && !a[2])
            debugging = true;
        else if(a[1] == 'g' && !a[2])
            globbing = false;
        else if(a[1] == 'A' && !a[2])
            anonymous = true;
        else if((a[1] == 's' || a[1] == 'S') && a[2] == ':')
        {
            if(!(script = fopen(a + 3, "rb")))
            {
                printf("Error opening script file %s.\n", a + 3);
                return 1;
            }
        }
        else
            return usage();
    }

    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_ctrl_c);

    if(host) open_connection(host, port);

    char line[FTP_LINE_MAX];

    for(;;)
    {
        interrupted = false;

        if(!read_input("ftp> ", line, sizeof(line), false))
        {
            if(connected)
            {
                command("QUIT");
                drop_connection();
            }

            break;
        }

        if(!run(line)) break;
    }

    if(script) fclose(script);

    return 0;
}
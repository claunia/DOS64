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
 * @file tls.c
 * @brief WGET.EXE's TLS, for HTTPS and FTPS: Wget's ssl.h on DOS64's TLS client, <dos64/tls.h> (D146).
 *
 * In place of Wget's openssl.c and gnutls.c. The handshake leaves the certificate's check to ssl_check_certificate(),
 * as Wget's own backends do, with DOS64_TLS_CHECK_LATER: \DOS64\CERTS\CACERT.PEM's roots, or --ca-certificate's,
 * and the certificates the user accepted with FTP and other programs. --no-check-certificate goes on with a warning.
 * FTPS's data connections resume the control connection's session. Client certificates and --ca-directory are not
 * supported.
 */

#include <config.h>

#include "wget.h"

#include <errno.h>
#include <string.h>

#include <dos64/dos64.h>
#include <dos64/tls.h>

#include "connect.h"
#include "ssl.h"
#include "url.h"
#include "utils.h"

/** A TLS connection, Wget's transport context for its socket. */
struct dos64_tls_context
{
    dos64_tls *tls;
    int        error;   ///< The last mbedTLS error, for errstr.
    char      *peeked;  ///< What a peek read, given by the next read.
    int        peeked_length;
};

bool ssl_init(void)
{
    if(opt.cert_file || opt.private_key)
        logprintf(LOG_NOTQUIET, _("WARNING: client certificates are not supported; going on without one.\n"));

    if(opt.ca_directory)
        logprintf(LOG_NOTQUIET, _("WARNING: --ca-directory is not supported; use --ca-certificate.\n"));

    return true;
}

void ssl_cleanup(void) {}

/** Gives what a peek kept first, then reads, waiting at most @p timeout seconds. */
static int dos64_tls_read(int fd, char *buffer, int size, void *arg, double timeout)
{
    struct dos64_tls_context *ctx = arg;

    if(ctx->peeked_length)
    {
        int n = size < ctx->peeked_length ? size : ctx->peeked_length;

        memcpy(buffer, ctx->peeked, n);
        memmove(ctx->peeked, ctx->peeked + n, ctx->peeked_length - n);
        ctx->peeked_length -= n;
        return n;
    }

    // -1 is Wget's read timeout. What mbedTLS holds already is there to read; otherwise the socket says when more
    // comes.
    if(timeout == -1) timeout = opt.read_timeout;

    if(timeout && !dos64_tls_pending(ctx->tls) && select_fd(fd, timeout, WAIT_FOR_READ) <= 0)
    {
        errno = ETIMEDOUT;
        return -1;
    }

    int64_t r = dos64_tls_receive(ctx->tls, buffer, (size_t)size);

    if(r < 0)
    {
        ctx->error = (int)r;
        errno      = EIO;
        return -1;
    }

    return (int)r;
}

static int dos64_tls_write(int fd, char *buffer, int size, void *arg)
{
    struct dos64_tls_context *ctx = arg;
    int64_t                   r   = dos64_tls_send(ctx->tls, buffer, (size_t)size);

    (void)fd;

    if(r < 0)
    {
        ctx->error = (int)r;
        errno      = EIO;
        return -1;
    }

    return (int)r;
}

static int dos64_tls_poll(int fd, double timeout, int wait_for, void *arg)
{
    struct dos64_tls_context *ctx = arg;

    if((wait_for & WAIT_FOR_READ) && (ctx->peeked_length || dos64_tls_pending(ctx->tls))) return 1;

    if(timeout == -1) timeout = opt.read_timeout;

    return select_fd(fd, timeout, wait_for);
}

static int dos64_tls_peek(int fd, char *buffer, int size, void *arg, double timeout)
{
    struct dos64_tls_context *ctx = arg;

    if(!ctx->peeked_length)
    {
        char *kept = xrealloc(ctx->peeked, size);
        int   n;

        ctx->peeked = kept;
        n           = dos64_tls_read(fd, kept, size, ctx, timeout);

        if(n <= 0) return n;

        ctx->peeked_length = n;
    }

    int n = size < ctx->peeked_length ? size : ctx->peeked_length;

    memcpy(buffer, ctx->peeked, n);
    return n;
}

static const char *dos64_tls_errstr(int fd, void *arg)
{
    static char               text[256];
    struct dos64_tls_context *ctx = arg;

    (void)fd;

    if(!ctx->error) return NULL;

    dos64_tls_error(ctx->error, text, sizeof(text));
    return text;
}

static void dos64_tls_closer(int fd, void *arg)
{
    struct dos64_tls_context *ctx = arg;

    dos64_tls_close(ctx->tls);
    xfree(ctx->peeked);
    xfree(ctx);
    dos64_close_socket(fd);
    DEBUGP(("Closed %d/TLS\n", fd));
}

static struct transport_implementation dos64_tls_transport = {dos64_tls_read, dos64_tls_write,  dos64_tls_poll,
                                                              dos64_tls_peek, dos64_tls_errstr, dos64_tls_closer};

bool ssl_connect_wget(int fd, const char *hostname, int *continue_session)
{
    dos64_net_socket_info peer    = {.size = sizeof(peer)};
    int                   error   = 0;
    dos64_tls            *earlier = NULL;

    // Wget's sockets are DOS64's (D130). The port names the user's acceptances of certificates.
    uint16_t port = dos64_socket_info(fd, &peer) >= 0 ? peer.remote.port : 443;

    // An FTPS data connection resumes its control connection's session, as servers ask.
    if(continue_session)
    {
        struct dos64_tls_context *control = fd_transport_context(*continue_session);

        if(control) earlier = control->tls;
    }

    // SNI wants no trailing dot.
    char *sni = xstrdup(hostname);

    for(size_t length = strlen(sni); length && sni[length - 1] == '.';) sni[--length] = 0;

    DEBUGP(("Initiating SSL handshake.\n"));

    dos64_tls *tls = dos64_tls_connect_resuming(fd, sni, port, opt.ca_cert, DOS64_TLS_CHECK_LATER, earlier, &error);

    xfree(sni);

    if(!tls)
    {
        char text[256];

        dos64_tls_error(error, text, sizeof(text));
        logprintf(LOG_NOTQUIET, "TLS: %s\n", text);
        return false;
    }

    struct dos64_tls_context *ctx = xnew0(struct dos64_tls_context);

    ctx->tls = tls;
    fd_register_transport(fd, &dos64_tls_transport, ctx);
    DEBUGP(("Handshake successful; connected socket %d to SSL handle %p, %s, %s\n", fd, (void *)tls,
            dos64_tls_version(tls), dos64_tls_cipher(tls)));
    return true;
}

bool ssl_check_certificate(int fd, const char *host)
{
    struct dos64_tls_context *ctx = fd_transport_context(fd);

    // The user said not to check, and not to be told.
    if(opt.check_cert == CHECK_CERT_QUIET) return true;

    if(!ctx || dos64_tls_check(ctx->tls) == 0)
    {
        DEBUGP(("X509 certificate successfully verified and matches host %s\n",
                quotearg_style(escape_quoting_style, host)));
        return true;
    }

    const char           *severity = opt.check_cert ? _("ERROR") : _("WARNING");
    dos64_tls_certificate refused;

    if(dos64_tls_refused(&refused))
    {
        logprintf(LOG_NOTQUIET, _("%s: cannot verify %s's certificate, issued by %s:\n"), severity,
                  quotearg_style(escape_quoting_style, host), quote_n(1, refused.issuer));
        logprintf(LOG_NOTQUIET, "  %s\n", refused.why);

        if(refused.changed)
            logprintf(LOG_NOTQUIET, _("  Another certificate was accepted for %s: this one may be an attack.\n"),
                      quotearg_style(escape_quoting_style, host));
    }
    else
        logprintf(LOG_NOTQUIET, _("%s: No certificate presented by %s.\n"), severity,
                  quotearg_style(escape_quoting_style, host));

    if(opt.check_cert == CHECK_CERT_ON)
    {
        logprintf(LOG_NOTQUIET, _("To connect to %s insecurely, use `--no-check-certificate'.\n"),
                  quotearg_style(escape_quoting_style, host));
        return false;
    }

    return true;
}
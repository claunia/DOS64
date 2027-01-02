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
 * @file curltest.c
 * @brief CURLTEST.EXE: libcurl's HTTP, HTTPS, HTTP/2, FTP and file transfers on DOS64, against a peer on the host.
 *
 * `curltest host http-port https-port ftp-port ca-file fingerprint guest-address active-port`, which
 * tests/lemu/sdk-libraries/curl-peer.js serves. It prints "curltest: ok" when everything passes.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>
#include <dos64/tls.h>

#define BIG_LENGTH 3000000

static int failures;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if(!(condition))                                                                                               \
        {                                                                                                              \
            printf("curltest: line %d failed: %s\n", __LINE__, #condition);                                            \
            ++failures;                                                                                                \
        }                                                                                                              \
    }                                                                                                                  \
    while(0)

typedef struct
{
    char  *data;
    size_t length;
    size_t size;
} buffer;

typedef struct
{
    const char *data;
    size_t      left;
} source;

static size_t collect(char *data, size_t size, size_t count, void *context)
{
    buffer *into   = context;
    size_t  length = size * count;

    if(into->length + length + 1 > into->size)
    {
        size_t wanted = (into->length + length + 1) * 2;
        char  *grown  = realloc(into->data, wanted);

        if(!grown) return 0;

        into->data = grown;
        into->size = wanted;
    }

    memcpy(into->data + into->length, data, length);
    into->length += length;
    into->data[into->length] = 0;

    return length;
}

static size_t supply(char *data, size_t size, size_t count, void *context)
{
    source *from   = context;
    size_t  length = size * count < from->left ? size * count : from->left;

    memcpy(data, from->data, length);
    from->data += length;
    from->left -= length;

    return length;
}

static const char *ca_file;
static char        resolve_https[128];
static char        resolve_ftp[128];

static CURL *session(const char *url, buffer *body)
{
    CURL *curl = curl_easy_init();

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    body->length = 0;

    if(body->data) body->data[0] = 0;

    return curl;
}

static CURLcode perform(CURL *curl)
{
    char     why[CURL_ERROR_SIZE] = "";
    CURLcode result;

    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, why);
    result = curl_easy_perform(curl);

    if(result != CURLE_OK) printf("curltest: %d, %s\n", (int)result, why[0] ? why : curl_easy_strerror(result));

    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, NULL);

    return result;
}

static long response(CURL *curl)
{
    long code = 0;

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);

    return code;
}

static int is_pattern(const buffer *body)
{
    if(body->length != BIG_LENGTH) return 0;

    for(size_t i = 0; i < body->length; i++)
        if((unsigned char)body->data[i] != (unsigned char)(i * 7 + i / 251)) return 0;

    return 1;
}

static int is_text(const buffer *body)
{
    static const char line[] = "Hello from the host.\r\n";
    size_t            length = sizeof(line) - 1;

    if(body->length != 500 * length) return 0;

    for(size_t i = 0; i < 500; i++)
        if(memcmp(body->data + i * length, line, length)) return 0;

    return 1;
}

static void version(void)
{
    const curl_version_info_data *info = curl_version_info(CURLVERSION_NOW);

    printf("%s\n", curl_version());
    CHECK(info->features & CURL_VERSION_SSL);
    CHECK(info->features & CURL_VERSION_HTTP2);
    CHECK(info->features & CURL_VERSION_LIBZ);
    CHECK(info->features & CURL_VERSION_BROTLI);
    CHECK(info->features & CURL_VERSION_ZSTD);
}

static void http(const char *base)
{
    static const char *const encodings[] = {"gzip", "br", "zstd"};
    buffer                   body        = {0};
    char                     url[256];
    CURL                    *curl;

    snprintf(url, sizeof(url), "%s/hello", base);
    curl = session(url, &body);
    CHECK(perform(curl) == CURLE_OK && response(curl) == 200 && is_text(&body));
    curl_easy_cleanup(curl);

    snprintf(url, sizeof(url), "%s/big", base);
    curl = session(url, &body);
    CHECK(perform(curl) == CURLE_OK && is_pattern(&body));
    curl_easy_cleanup(curl);

    snprintf(url, sizeof(url), "%s/redirect", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    CHECK(perform(curl) == CURLE_OK && response(curl) == 200 && is_text(&body));
    curl_easy_cleanup(curl);

    snprintf(url, sizeof(url), "%s/echo", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "posted by DOS64");
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "curltest");
    CHECK(perform(curl) == CURLE_OK && body.length == 15 && !strcmp(body.data, "posted by DOS64"));
    curl_easy_cleanup(curl);

    snprintf(url, sizeof(url), "%s/auth", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_USERPWD, "dos64:secret");
    CHECK(perform(curl) == CURLE_OK && response(curl) == 200);
    curl_easy_cleanup(curl);

    for(int i = 0; i < 3; i++)
    {
        snprintf(url, sizeof(url), "%s/%s", base, encodings[i]);
        curl = session(url, &body);
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
        CHECK(perform(curl) == CURLE_OK && is_text(&body));
        curl_easy_cleanup(curl);
    }
}

/* Cookies go to a file and come back from it. */
static void cookies(const char *base)
{
    buffer body = {0};
    char   url[256];
    char   line[256];
    CURL  *curl;
    FILE  *jar;
    int    saved = 0;

    snprintf(url, sizeof(url), "%s/hello", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_COOKIEJAR, "COOKIES.TXT");
    CHECK(perform(curl) == CURLE_OK);
    curl_easy_cleanup(curl);

    if((jar = fopen("COOKIES.TXT", "r")))
    {
        while(fgets(line, sizeof(line), jar))
            if(strstr(line, "taken")) saved = 1;

        fclose(jar);
    }

    CHECK(saved);
}

static void https(const char *url, const char *port, const char *fingerprint, struct curl_slist *resolve)
{
    buffer                body        = {0};
    dos64_tls_certificate certificate = {0};
    long                  protocol    = 0;
    CURL                 *curl;

    /* The test's CA, which DOS64 does not trust: refused without it. */
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    CHECK(perform(curl) == CURLE_PEER_FAILED_VERIFICATION);
    curl_easy_cleanup(curl);

    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    curl_easy_setopt(curl, CURLOPT_CAINFO, ca_file);
    CHECK(perform(curl) == CURLE_OK && response(curl) == 200 && is_text(&body));
    curl_easy_getinfo(curl, CURLINFO_HTTP_VERSION, &protocol);
    CHECK(protocol == CURL_HTTP_VERSION_2_0);
    curl_easy_cleanup(curl);

    /* Once the user accepts the certificate, no CA is needed. */
    strcpy(certificate.host, "dos64test.local");
    certificate.port = (uint16_t)atoi(port);

    for(int i = 0; i < 32; i++)
    {
        char byte[3] = {fingerprint[i * 2], fingerprint[i * 2 + 1], 0};

        certificate.fingerprint[i] = (uint8_t)strtoul(byte, NULL, 16);
    }

    CHECK(dos64_tls_accept(&certificate, DOS64_TLS_ACCEPT_ONCE) == 0);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    CHECK(perform(curl) == CURLE_OK && is_text(&body));
    curl_easy_cleanup(curl);
}

/* Four transfers at once on two multiplexed HTTP/2 and two plain connections, and a wakeup. */
static void multi(const char *plain, const char *secure, struct curl_slist *resolve)
{
    buffer body[4] = {0};
    CURL  *curl[4];
    CURLM *group   = curl_multi_init();
    int    running = 0;
    int    done    = 0;
    int    queued;
    char   url[256];

    CHECK(curl_multi_wakeup(group) == CURLM_OK);
    CHECK(curl_multi_poll(group, NULL, 0, 30000, NULL) == CURLM_OK);

    for(int i = 0; i < 4; i++)
    {
        snprintf(url, sizeof(url), "%s/big", i < 2 ? plain : secure);
        curl[i] = session(url, &body[i]);
        curl_easy_setopt(curl[i], CURLOPT_RESOLVE, resolve);
        curl_easy_setopt(curl[i], CURLOPT_CAINFO, ca_file);
        curl_multi_add_handle(group, curl[i]);
    }

    do
    {
        if(curl_multi_perform(group, &running) != CURLM_OK) break;

        if(running && curl_multi_poll(group, NULL, 0, 1000, NULL) != CURLM_OK) break;
    }
    while(running);

    for(CURLMsg *message; (message = curl_multi_info_read(group, &queued));)
        if(message->msg == CURLMSG_DONE && message->data.result == CURLE_OK) ++done;

    CHECK(done == 4);

    for(int i = 0; i < 4; i++)
    {
        CHECK(is_pattern(&body[i]));
        curl_multi_remove_handle(group, curl[i]);
        curl_easy_cleanup(curl[i]);
        free(body[i].data);
    }

    curl_multi_cleanup(group);
}

static void ftp(const char *base, const char *named, const char *active, struct curl_slist *resolve)
{
    static const char sent[] = "Uploaded from DOS64.\r\n";
    buffer            body   = {0};
    source            from   = {sent, sizeof(sent) - 1};
    char              url[256];
    CURL             *curl;

    snprintf(url, sizeof(url), "%s/BIG.BIN", base);
    curl = session(url, &body);
    CHECK(perform(curl) == CURLE_OK && is_pattern(&body));
    curl_easy_cleanup(curl);

    snprintf(url, sizeof(url), "%s/UP.TXT", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
    curl_easy_setopt(curl, CURLOPT_READFUNCTION, supply);
    curl_easy_setopt(curl, CURLOPT_READDATA, &from);
    curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, (curl_off_t)(sizeof(sent) - 1));
    CHECK(perform(curl) == CURLE_OK);
    curl_easy_cleanup(curl);

    curl = session(url, &body);
    CHECK(perform(curl) == CURLE_OK && body.length && !strcmp(body.data, sent));
    curl_easy_cleanup(curl);

    snprintf(url, sizeof(url), "%s/", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_DIRLISTONLY, 1L);
    CHECK(perform(curl) == CURLE_OK && body.length && strstr(body.data, "UP.TXT"));
    curl_easy_cleanup(curl);

    /* Active mode: the server connects to the program. */
    snprintf(url, sizeof(url), "%s/HELLO.TXT", base);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_FTPPORT, active);
    CHECK(perform(curl) == CURLE_OK && is_text(&body));
    curl_easy_cleanup(curl);

    /* Explicit FTPS, both connections encrypted. */
    snprintf(url, sizeof(url), "%s/BIG.BIN", named);
    curl = session(url, &body);
    curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    curl_easy_setopt(curl, CURLOPT_USE_SSL, (long)CURLUSESSL_ALL);
    curl_easy_setopt(curl, CURLOPT_CAINFO, ca_file);
    CHECK(perform(curl) == CURLE_OK && is_pattern(&body));
    curl_easy_cleanup(curl);
}

static void files(void)
{
    buffer body = {0};
    FILE  *file = fopen("C:\\CURLFILE.TXT", "wb");
    CURL  *curl;

    CHECK(file != NULL);

    if(!file) return;

    fputs("a file of DOS64's\r\n", file);
    fclose(file);

    curl = session("file:///C:/CURLFILE.TXT", &body);
    CHECK(perform(curl) == CURLE_OK && body.length && !strcmp(body.data, "a file of DOS64's\r\n"));
    curl_easy_cleanup(curl);

    curl = session("file:///C:/", &body);
    CHECK(perform(curl) == CURLE_OK && body.length && strstr(body.data, "CURLFILE.TXT"));
    curl_easy_cleanup(curl);
    remove("C:\\CURLFILE.TXT");
}

static void errors(const char *host)
{
    buffer body = {0};
    char   url[256];
    CURL  *curl;

    /* Nothing listens on port 1. */
    snprintf(url, sizeof(url), "http://%s:1/", host);
    curl = session(url, &body);
    CHECK(perform(curl) == CURLE_COULDNT_CONNECT);
    curl_easy_cleanup(curl);

    curl = session("http://no-such-host.invalid/", &body);
    CHECK(perform(curl) == CURLE_COULDNT_RESOLVE_HOST);
    curl_easy_cleanup(curl);
}

int main(int argc, char **argv)
{
    char               plain[128], secure[128], files_url[128], ftps[128], url[256], active[64], entry[128];
    struct curl_slist *resolve = NULL;

    if(argc != 9)
    {
        puts("usage: curltest host http-port https-port ftp-port ca-file fingerprint guest-address active-port");
        return 1;
    }

    ca_file = argv[5];
    snprintf(plain, sizeof(plain), "http://%s:%s", argv[1], argv[2]);
    snprintf(secure, sizeof(secure), "https://dos64test.local:%s", argv[3]);
    snprintf(files_url, sizeof(files_url), "ftp://dos64:secret@%s:%s", argv[1], argv[4]);
    snprintf(ftps, sizeof(ftps), "ftp://dos64:secret@dos64test.local:%s", argv[4]);
    snprintf(active, sizeof(active), "%s:%s-%s", argv[7], argv[8], argv[8]);
    snprintf(entry, sizeof(entry), "dos64test.local:%s:%s", argv[3], argv[1]);
    resolve = curl_slist_append(resolve, entry);

    CHECK(curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);

    version();
    http(plain);
    cookies(plain);

    snprintf(url, sizeof(url), "%s/hello", secure);
    https(url, argv[3], argv[6], resolve);
    multi(plain, secure, resolve);

    snprintf(entry, sizeof(entry), "dos64test.local:%s:%s", argv[4], argv[1]);
    resolve = curl_slist_append(resolve, entry);
    ftp(files_url, ftps, active, resolve);

    files();
    errors(argv[1]);

    curl_slist_free_all(resolve);
    curl_global_cleanup();

    if(!failures) puts("curltest: ok");

    return failures ? 1 : 0;
}
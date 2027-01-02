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
 * @file ssh2test.c
 * @brief SSH, SFTP and SCP against an OpenSSH server with the SDK's libssh2.
 *
 * SSH2TEST host port user hostkey-sha256 ecdsa-key ecdsa-public-key wide-ecdsa-key rsa-key passphrase directory
 *
 * The directory is one of the server's, for the files the test copies there. While the client waits for the server,
 * another thread counts: it has to have run.
 */
#include <dos64.h>
#include <libssh2.h>
#include <libssh2_sftp.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>

#define FILE_SIZE (300 * 1024)

static LIBSSH2_SESSION *session;
static int              connection = -1;
static atomic_int       turns;
static atomic_int       stop;

static void fail(const char *what)
{
    char *message = "";

    if(session)
        libssh2_session_last_error(session, &message, NULL, 0);
    printf("ssh2test: %s failed: %s (%d)\n", what, message, session ? libssh2_session_last_errno(session) : 0);
    exit(1);
}

#define CHECK(condition) ((condition) ? (void)0 : fail(#condition))

static int counter(void *argument)
{
    (void)argument;
    while(!atomic_load(&stop))
    {
        atomic_fetch_add(&turns, 1);
        thrd_yield();
    }
    return 0;
}

static void connect_to(const char *host, int port, int compress)
{
    uint32_t address;

    CHECK(dos64_net_resolve(host, &address, 1) >= 1);
    connection = (int)dos64_socket(DOS64_SOCKET_STREAM);
    CHECK(connection >= 0);
    CHECK(dos64_connect(connection, address, (uint16_t)port) >= 0);
    session = libssh2_session_init();
    CHECK(session != NULL);
    libssh2_session_set_timeout(session, 60000);
    if(compress)
        CHECK(libssh2_session_flag(session, LIBSSH2_FLAG_COMPRESS, 1) == 0);
    CHECK(libssh2_session_handshake(session, connection) == 0);
}

static void disconnect(void)
{
    CHECK(libssh2_session_disconnect(session, "done") == 0);
    CHECK(libssh2_session_free(session) == 0);
    session = NULL;
    CHECK(dos64_close_socket(connection) >= 0);
}

static void check_host_key(const char *host, int port, const char *expected)
{
    const unsigned char *hash = (const unsigned char *)libssh2_hostkey_hash(session, LIBSSH2_HOSTKEY_HASH_SHA256);
    char                 text[65];
    size_t               length;
    int                  type, i;
    const char          *key;
    LIBSSH2_KNOWNHOSTS  *known;
    struct libssh2_knownhost *entry;

    CHECK(hash != NULL);
    for(i = 0; i < 32; i++) sprintf(text + 2 * i, "%02x", hash[i]);
    CHECK(strcmp(text, expected) == 0);
    puts("ssh2test: the host key is the server's");

    // The key is written to a file of known hosts and found in it again.
    key = libssh2_session_hostkey(session, &length, &type);
    CHECK(key != NULL);
    known = libssh2_knownhost_init(session);
    CHECK(known != NULL);
    CHECK(libssh2_knownhost_addc(known, host, NULL, key, length, NULL, 0,
                                 LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW |
                                     LIBSSH2_KNOWNHOST_KEY_ECDSA_256,
                                 &entry) == 0);
    CHECK(libssh2_knownhost_writefile(known, "C:\\BZ\\KNOWN.TXT", LIBSSH2_KNOWNHOST_FILE_OPENSSH) == 0);
    libssh2_knownhost_free(known);
    known = libssh2_knownhost_init(session);
    CHECK(known != NULL);
    CHECK(libssh2_knownhost_readfile(known, "C:\\BZ\\KNOWN.TXT", LIBSSH2_KNOWNHOST_FILE_OPENSSH) == 1);
    CHECK(libssh2_knownhost_checkp(known, host, port, key, length,
                                   LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW,
                                   &entry) == LIBSSH2_KNOWNHOST_CHECK_MATCH);
    libssh2_knownhost_free(known);
    puts("ssh2test: and is found in the known hosts");
}

// With no public key file, the library makes the public key from the private one: here an ECDSA key's, of the curve
// P-521, once from its file and once from memory.
static void log_in_without_public_key(const char *host, int port, const char *user, const char *path)
{
    char   key[4096];
    size_t length;
    FILE  *file;

    connect_to(host, port, 0);
    CHECK(libssh2_userauth_publickey_fromfile(session, user, NULL, path, NULL) == 0);
    disconnect();

    file = fopen(path, "rb");
    CHECK(file != NULL);
    length = fread(key, 1, sizeof(key), file);
    fclose(file);
    connect_to(host, port, 0);
    CHECK(libssh2_userauth_publickey_frommemory(session, user, strlen(user), NULL, 0, key, length, NULL) == 0);
    disconnect();
    puts("ssh2test: ECDSA keys log in without their public key files");
}

static void run_command(void)
{
    LIBSSH2_CHANNEL *channel = libssh2_channel_open_session(session);
    char             text[64] = "";
    size_t           length = 0;
    ssize_t          got;
    thrd_t           other;

    CHECK(channel != NULL);
    atomic_store(&stop, 0);
    atomic_store(&turns, 0);
    CHECK(thrd_create(&other, counter, NULL) == thrd_success);
    CHECK(libssh2_channel_exec(channel, "sleep 1; echo dos64-ssh; exit 7") == 0);
    while((got = libssh2_channel_read(channel, text + length, sizeof(text) - 1 - length)) > 0) length += (size_t)got;
    CHECK(got == 0);
    atomic_store(&stop, 1);
    thrd_join(other, NULL);
    CHECK(strcmp(text, "dos64-ssh\n") == 0);
    CHECK(atomic_load(&turns) > 100);
    CHECK(libssh2_channel_close(channel) == 0);
    CHECK(libssh2_channel_wait_closed(channel) == 0);
    CHECK(libssh2_channel_get_exit_status(channel) == 7);
    CHECK(libssh2_channel_free(channel) == 0);
    puts("ssh2test: a command answers while other threads run");
}

// The same without waiting inside libssh2: libssh2_poll() tells when there is something to read.
static void run_without_waiting(void)
{
    LIBSSH2_CHANNEL *channel = libssh2_channel_open_session(session);
    char             text[64] = "";
    size_t           length = 0;
    ssize_t          got;
    int              waited = 0;

    CHECK(channel != NULL);
    CHECK(libssh2_channel_exec(channel, "sleep 1; echo polled") == 0);
    libssh2_session_set_blocking(session, 0);
    for(;;)
    {
        got = libssh2_channel_read(channel, text + length, sizeof(text) - 1 - length);
        if(got > 0) length += (size_t)got;
        else if(got == LIBSSH2_ERROR_EAGAIN)
        {
            LIBSSH2_POLLFD poll;

            memset(&poll, 0, sizeof(poll));
            poll.type       = LIBSSH2_POLLFD_CHANNEL;
            poll.fd.channel = channel;
            poll.events     = LIBSSH2_POLLFD_POLLIN;
            CHECK(libssh2_poll(&poll, 1, 10000) >= 0);
            waited++;
        }
        else
            break;
    }
    libssh2_session_set_blocking(session, 1);
    CHECK(got == 0);
    CHECK(waited > 0);
    CHECK(strcmp(text, "polled\n") == 0);
    CHECK(libssh2_channel_free(channel) == 0);
    puts("ssh2test: and without waiting in the library");
}

static void copy_with_sftp(const char *directory, const unsigned char *data, unsigned char *back)
{
    LIBSSH2_SFTP           *sftp = libssh2_sftp_init(session);
    LIBSSH2_SFTP_HANDLE    *handle;
    LIBSSH2_SFTP_ATTRIBUTES attributes;
    char                    sub[300], first[320], second[320], name[64];
    size_t                  done;
    ssize_t                 count;
    int                     found = 0;

    CHECK(sftp != NULL);
    snprintf(sub, sizeof(sub), "%s/sftp", directory);
    snprintf(first, sizeof(first), "%s/first.bin", sub);
    snprintf(second, sizeof(second), "%s/second.bin", sub);
    CHECK(libssh2_sftp_mkdir(sftp, sub, 0755) == 0);

    handle = libssh2_sftp_open(sftp, first, LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC, 0644);
    CHECK(handle != NULL);
    for(done = 0; done < FILE_SIZE; done += (size_t)count)
    {
        count = libssh2_sftp_write(handle, (const char *)data + done, FILE_SIZE - done);
        CHECK(count > 0);
    }
    CHECK(libssh2_sftp_close(handle) == 0);
    CHECK(libssh2_sftp_stat(sftp, first, &attributes) == 0);
    CHECK(attributes.filesize == FILE_SIZE);
    CHECK(libssh2_sftp_rename(sftp, first, second) == 0);

    handle = libssh2_sftp_opendir(sftp, sub);
    CHECK(handle != NULL);
    while(libssh2_sftp_readdir(handle, name, sizeof(name), &attributes) > 0)
        if(strcmp(name, "second.bin") == 0) found = 1;
    CHECK(libssh2_sftp_closedir(handle) == 0);
    CHECK(found);

    handle = libssh2_sftp_open(sftp, second, LIBSSH2_FXF_READ, 0);
    CHECK(handle != NULL);
    for(done = 0; done < FILE_SIZE; done += (size_t)count)
    {
        count = libssh2_sftp_read(handle, (char *)back + done, FILE_SIZE - done);
        CHECK(count > 0);
    }
    CHECK(libssh2_sftp_close(handle) == 0);
    CHECK(memcmp(data, back, FILE_SIZE) == 0);
    CHECK(libssh2_sftp_unlink(sftp, second) == 0);
    CHECK(libssh2_sftp_rmdir(sftp, sub) == 0);
    CHECK(libssh2_sftp_shutdown(sftp) == 0);
    puts("ssh2test: SFTP writes, lists, renames, reads and removes");
}

static void copy_with_scp(const char *directory, const unsigned char *data, unsigned char *back)
{
    LIBSSH2_CHANNEL    *channel;
    libssh2_struct_stat about;
    char                path[320];
    size_t              done;
    ssize_t             count;

    snprintf(path, sizeof(path), "%s/scp.bin", directory);
    channel = libssh2_scp_send64(session, path, 0644, FILE_SIZE, 0, 0);
    CHECK(channel != NULL);
    for(done = 0; done < FILE_SIZE; done += (size_t)count)
    {
        count = libssh2_channel_write(channel, (const char *)data + done, FILE_SIZE - done);
        CHECK(count > 0);
    }
    CHECK(libssh2_channel_send_eof(channel) == 0);
    CHECK(libssh2_channel_wait_eof(channel) == 0);
    CHECK(libssh2_channel_wait_closed(channel) == 0);
    CHECK(libssh2_channel_free(channel) == 0);

    memset(back, 0, FILE_SIZE);
    channel = libssh2_scp_recv2(session, path, &about);
    CHECK(channel != NULL);
    CHECK(about.st_size == FILE_SIZE);
    for(done = 0; done < FILE_SIZE; done += (size_t)count)
    {
        count = libssh2_channel_read(channel, (char *)back + done, FILE_SIZE - done);
        CHECK(count > 0);
    }
    CHECK(libssh2_channel_free(channel) == 0);
    CHECK(memcmp(data, back, FILE_SIZE) == 0);
    puts("ssh2test: SCP copies both ways");
}

int main(int argc, char **argv)
{
    const char    *host, *user, *directory;
    unsigned char *data, *back;
    int            port, i;

    if(argc != 11)
    {
        puts("SSH2TEST host port user hostkey-sha256 ecdsa-key ecdsa-public-key wide-ecdsa-key rsa-key passphrase directory");
        return 2;
    }
    host      = argv[1];
    port      = atoi(argv[2]);
    user      = argv[3];
    directory = argv[10];
    printf("libssh2 %s\n", libssh2_version(0));
    CHECK(libssh2_init(0) == 0);

    data = malloc(FILE_SIZE);
    back = malloc(FILE_SIZE);
    CHECK(data && back);
    for(i = 0; i < FILE_SIZE; i++) data[i] = (unsigned char)(i / 7 + i % 251);

    connect_to(host, port, 0);
    check_host_key(host, port, argv[4]);
    // With mbedTLS the library takes an ECDSA key's public half from its own file.
    CHECK(libssh2_userauth_publickey_fromfile(session, user, argv[6], argv[5], NULL) == 0);
    puts("ssh2test: an ECDSA key logs in");
    run_command();
    run_without_waiting();
    copy_with_sftp(directory, data, back);
    copy_with_scp(directory, data, back);
    disconnect();

    connect_to(host, port, 1);
    CHECK(strstr(libssh2_session_methods(session, LIBSSH2_METHOD_COMP_CS), "zlib") != NULL);
    CHECK(libssh2_userauth_publickey_fromfile(session, user, NULL, argv[8], "wrong") != 0);
    CHECK(libssh2_userauth_publickey_fromfile(session, user, NULL, argv[8], argv[9]) == 0);
    puts("ssh2test: an encrypted RSA key logs in, over a compressed connection");
    copy_with_scp(directory, data, back);
    disconnect();

    log_in_without_public_key(host, port, user, argv[7]);

    libssh2_exit();
    free(data);
    free(back);
    puts("ssh2test: ok");
    return 0;
}
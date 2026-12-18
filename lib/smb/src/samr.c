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
 * @file samr.c
 * @brief SAMR's password change (MS-SAMR 3.1.5.10.3), for NET PASSWORD.
 */

#include <base/string.h>
#include <smb/crypto.h>
#include <smb/ntlm.h>
#include <smb/samr.h>

#define OPNUM_CHANGE_PASSWORD 55
#define REQUEST_HEADER        24
#define ENCRYPTED_PASSWORD    516

const smb_rpc_interface smb_rpc_samr = {
    {0x12, 0x34, 0x57, 0x78, 0x12, 0x34, 0xAB, 0xCD, 0xEF, 0x00, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAC},
    1, 0
};

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); }

/** A password's NT hash, the MD4 of its UTF-16: false when it is too long. */
static bool nt_hash(const char *password, uint8_t hash[16])
{
    uint8_t units[2 * SMB_PASSWORD_MAX];
    size_t  bytes = smb_utf16(password, units, sizeof(units));

    if(!bytes && *password) return false;

    smb_md4(units, bytes, hash);
    return true;
}

/** MS-SAMR 2.2.11.1.2: 7 bytes of key spread over 8, each with a parity bit left at 0. */
static void transform_key(const uint8_t in[7], uint8_t out[8])
{
    out[0] = in[0] >> 1;
    out[1] = (uint8_t)((in[0] & 0x01) << 6 | in[1] >> 2);
    out[2] = (uint8_t)((in[1] & 0x03) << 5 | in[2] >> 3);
    out[3] = (uint8_t)((in[2] & 0x07) << 4 | in[3] >> 4);
    out[4] = (uint8_t)((in[3] & 0x0F) << 3 | in[4] >> 5);
    out[5] = (uint8_t)((in[4] & 0x1F) << 2 | in[5] >> 6);
    out[6] = (uint8_t)((in[5] & 0x3F) << 1 | in[6] >> 7);
    out[7] = in[6] & 0x7F;

    for(int i = 0; i < 8; i++) out[i] = (uint8_t)(out[i] << 1);
}

void smb_samr_encrypt_hash(const uint8_t hash[16], const uint8_t key[16], uint8_t out[16])
{
    uint8_t des_key[8];

    transform_key(key, des_key);
    smb_des_encrypt(des_key, hash, out);
    transform_key(key + 7, des_key);
    smb_des_encrypt(des_key, hash + 8, out + 8);
}

size_t smb_samr_change_password_request(const char *user, const char *old_password, const char *new_password,
                                        const uint8_t random[512], uint8_t *out, size_t size)
{
    uint8_t name[2 * 256];
    size_t  name_bytes = smb_utf16(user, name, sizeof(name));
    size_t  name_end   = (24 + name_bytes + 3) & ~(size_t)3;
    size_t  total      = name_end + 4 + ENCRYPTED_PASSWORD + 4 + 16 + 4 + 4 + 4;

    if(!name_bytes || total > size) return 0;

    uint8_t old_hash[16], new_hash[16];

    if(!nt_hash(old_password, old_hash) || !nt_hash(new_password, new_hash)) return 0;

    // The new password at the end of 512 random bytes, its length in bytes after them.
    uint8_t password[ENCRYPTED_PASSWORD];
    size_t  password_bytes = smb_utf16(new_password, password, sizeof(password));

    if(!password_bytes && *new_password) return 0;

    base_memmove(password + 512 - password_bytes, password, password_bytes);
    base_memcpy(password, random, 512 - password_bytes);
    put32(password + 512, (uint32_t)password_bytes);
    smb_rc4(old_hash, 16, password, sizeof(password));

    base_memset(out, 0, total);
    put32(out, 0);  // No server name: the pipe's server is the one.

    // UserName: an RPC_UNICODE_STRING, its characters right after it, as a parameter's pointees follow it.
    put16(out + 4, (uint16_t)name_bytes);
    put16(out + 6, (uint16_t)name_bytes);
    put32(out + 8, 0x00020000);
    put32(out + 12, (uint32_t)(name_bytes / 2));
    put32(out + 16, 0);
    put32(out + 20, (uint32_t)(name_bytes / 2));
    base_memcpy(out + 24, name, name_bytes);

    size_t at = name_end;

    put32(out + at, 0x00020004);
    base_memcpy(out + at + 4, password, ENCRYPTED_PASSWORD);
    at += 4 + ENCRYPTED_PASSWORD;

    put32(out + at, 0x00020008);
    smb_samr_encrypt_hash(old_hash, new_hash, out + at + 4);
    at += 4 + 16;

    out[at] = 0;  // No LM hashes,
    at += 4;
    put32(out + at, 0);  // nor their encryptions.
    put32(out + at + 4, 0);

    base_memset(old_hash, 0, sizeof(old_hash));
    base_memset(new_hash, 0, sizeof(new_hash));
    base_memset(password, 0, sizeof(password));
    return at + 8;
}

smb_status smb_change_password(smb_client *client, const char *server, const char *user, const char *old_password,
                               const char *new_password, uint8_t *buffer, size_t size)
{
    char ipc[300] = "\\\\";

    base_strlcpy(ipc + 2, server, sizeof(ipc) - 8);
    base_strlcpy(ipc + base_strlen(ipc), "\\IPC$", sizeof(ipc) - base_strlen(ipc));

    uint32_t   tree;
    smb_status status = smb_tree_connect_ipc(client, ipc, &tree);

    if(status != SMB_STATUS_SUCCESS) return status;

    smb_rpc_pipe pipe;

    status = smb_rpc_open(client, tree, "samr", &smb_rpc_samr, &pipe);

    if(status == SMB_STATUS_SUCCESS)
    {
        uint8_t random[512];

        client->transport->random(client->transport->context, random, sizeof(random));

        size_t stub = size > REQUEST_HEADER
                          ? smb_samr_change_password_request(user, old_password, new_password, random,
                                                             buffer + REQUEST_HEADER, size - REQUEST_HEADER)
                          : 0;
        size_t length;

        base_memset(random, 0, sizeof(random));
        status = stub ? smb_rpc_call(&pipe, OPNUM_CHANGE_PASSWORD, buffer + REQUEST_HEADER, stub, buffer, size, &length)
                      : SMB_STATUS_INVALID_PARAMETER;

        // The response is the call's status alone.
        if(status == SMB_STATUS_SUCCESS)
            status = length >= 4 ? get32(buffer + length - 4) : SMB_STATUS_INVALID_NETWORK_RESPONSE;

        smb_rpc_close(&pipe);
    }

    smb_tree_disconnect(client, tree);
    return status;
}
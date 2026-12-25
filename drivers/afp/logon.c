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
 * @file logon.c
 * @brief The UAMs' exchanges, FPLogout and FPChangePassword, from Apple's AFP Programming Guide and Reference (D398).
 */

#include "logon.h"

#include <base/string.h>
#include <mbedtls/bignum.h>
#include <smb/crypto.h>
#include <smb/ntlm.h>
#include "afpproto.h"
#include "cast128.h"

#define REQUEST_MAX 1400  ///< The largest request a logon sends: DHX2's with a 4096-bit prime.

// DHCAST128's prime and generator, and the IVs both Diffie-Hellman UAMs use.
static const uint8_t dhx_prime[16] = {0xBA, 0x28, 0x73, 0xDF, 0xB0, 0x60, 0x57, 0xD4,
                                      0x3F, 0x20, 0x24, 0x74, 0x4C, 0xEE, 0xE7, 0x5B};
static const uint8_t dhx_generator = 7;
static const uint8_t c2s_iv[8]     = {0x4C, 0x57, 0x61, 0x6C, 0x6C, 0x61, 0x63, 0x65};  // "LWallace"
static const uint8_t s2c_iv[8]     = {0x43, 0x4A, 0x61, 0x6C, 0x62, 0x65, 0x72, 0x74};  // "CJalbert"

/** A request being written: sticky once it runs out of room. */
typedef struct
{
    uint8_t data[REQUEST_MAX];
    size_t  length;
    bool    full;
} request;

static void put(request *r, const void *bytes, size_t length)
{
    if(r->full || r->length + length > sizeof(r->data))
    {
        r->full = true;
        return;
    }

    if(length) base_memcpy(r->data + r->length, bytes, length);

    r->length += length;
}

static void put8(request *r, uint8_t value) { put(r, &value, 1); }

static void put16(request *r, uint16_t value)
{
    uint8_t bytes[2] = {(uint8_t)(value >> 8), (uint8_t)value};

    put(r, bytes, 2);
}

/** A Pascal string: false when it is longer than 255 bytes. */
static bool put_pascal(request *r, const char *text)
{
    size_t length = base_strlen(text);

    if(length > 255) return false;

    put8(r, (uint8_t)length);
    put(r, text, length);
    return true;
}

/** A zero byte where the request's length is odd, so that what follows starts at an even offset. */
static void align(request *r)
{
    if(r->length & 1) put8(r, 0);
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/** Wipes a secret where the compiler cannot drop it. */
static void wipe(void *secret, size_t length)
{
    volatile uint8_t *p = secret;

    while(length--) *p++ = 0;
}

/** Sends @p r, then wipes it, and gives the reply's result code, or an AFP_E_* one. */
static int32_t send_request(dsi_session *dsi, request *r)
{
    if(r->full) return AFP_E_NAME_TOO_LONG;

    dsi_status status = dsi_command(dsi, r->data, r->length);

    wipe(r->data, r->length);
    return status == DSI_OK ? dsi->error : AFP_E_DSI(status);
}

/** Adds one to a big-endian number of @p length bytes, as the UAMs' nonces are answered. */
static void increment(uint8_t *number, size_t length)
{
    for(size_t i = length; i-- > 0;)
        if(++number[i]) break;
}

/** @p password, of @p length bytes, padded with zeros to @p size bytes: false when it is longer. */
static bool padded(const uint8_t *password, size_t length, uint8_t *out, size_t size)
{
    if(length > size) return false;

    base_memset(out, 0, size);

    if(length) base_memcpy(out, password, length);

    return true;
}

/**
 * Diffie-Hellman: @p mine = g ^ secret mod p, and @p shared = theirs ^ secret mod p where @p theirs is given, each of
 * @p length bytes, padded with zeros in front.
 */
static int32_t diffie_hellman(const uint8_t *prime, size_t length, uint32_t generator, const uint8_t *secret,
                              size_t secret_length, const uint8_t *theirs, uint8_t *mine, uint8_t *shared)
{
    mbedtls_mpi p, g, x, y, them, limit;
    int32_t     result = 0;

    mbedtls_mpi_init(&p);
    mbedtls_mpi_init(&g);
    mbedtls_mpi_init(&x);
    mbedtls_mpi_init(&y);
    mbedtls_mpi_init(&them);
    mbedtls_mpi_init(&limit);

    if(mbedtls_mpi_read_binary(&p, prime, length) || mbedtls_mpi_lset(&g, generator) ||
       mbedtls_mpi_read_binary(&x, secret, secret_length) || mbedtls_mpi_sub_int(&limit, &p, 1))
        result = AFP_E_NO_MEMORY;
    else if(mbedtls_mpi_get_bit(&p, 0) == 0 || mbedtls_mpi_cmp_int(&p, 3) < 0)
        result = AFP_E_BAD_REPLY;  // Not an odd prime: no exponentiation can be done.
    else if(mine && (mbedtls_mpi_exp_mod(&y, &g, &x, &p, NULL) || mbedtls_mpi_write_binary(&y, mine, length)))
        result = AFP_E_NO_MEMORY;
    else if(theirs && mbedtls_mpi_read_binary(&them, theirs, length))
        result = AFP_E_NO_MEMORY;
    else if(theirs && (mbedtls_mpi_cmp_int(&them, 1) <= 0 || mbedtls_mpi_cmp_mpi(&them, &limit) >= 0))
        result = AFP_E_BAD_REPLY;  // The server's number lies at an end of the group, or past it.
    else if(theirs && (mbedtls_mpi_exp_mod(&y, &them, &x, &p, NULL) || mbedtls_mpi_write_binary(&y, shared, length)))
        result = AFP_E_NO_MEMORY;

    mbedtls_mpi_free(&p);
    mbedtls_mpi_free(&g);
    mbedtls_mpi_free(&x);
    mbedtls_mpi_free(&y);
    mbedtls_mpi_free(&them);
    mbedtls_mpi_free(&limit);
    return result;
}

/** Encrypts @p length bytes in place with @p key (16 bytes), in CBC from the client's IV. */
static void encrypt_c2s(const uint8_t key[16], uint8_t *data, size_t length)
{
    cast128_key schedule;
    uint8_t     iv[8];

    base_memcpy(iv, c2s_iv, sizeof(iv));
    cast128_set_key(&schedule, key, 16);
    cast128_cbc_encrypt(&schedule, iv, data, data, length);
    wipe(&schedule, sizeof(schedule));
}

/** Decrypts @p length bytes in place with @p key (16 bytes), in CBC from the server's IV. */
static void decrypt_s2c(const uint8_t key[16], uint8_t *data, size_t length)
{
    cast128_key schedule;
    uint8_t     iv[8];

    base_memcpy(iv, s2c_iv, sizeof(iv));
    cast128_set_key(&schedule, key, 16);
    cast128_cbc_decrypt(&schedule, iv, data, data, length);
    wipe(&schedule, sizeof(schedule));
}

/** The UAM's name as FPLogin and FPChangePassword send it: the server's spelling where given. */
static const char *uam_name(const afp_logon *logon, afp_uam uam)
{ return logon->uam_name && logon->uam == uam ? logon->uam_name : afp_uam_string(uam); }

/**
 * The start of a logon: FPLogin with the version and UAM, the user's name after them on AFP 2, or FPLoginExt with the
 * name in its own field on AFP 3. The guest always uses FPLogin, with nothing after.
 */
static bool login_start(request *r, const afp_logon *logon)
{
    bool ext = logon->version >= AFP_VERSION_3_0 && logon->uam != AFP_UAM_GUEST;

    put8(r, ext ? AFP_LOGIN_EXT : AFP_LOGIN);

    if(ext)
    {
        size_t length = base_strlen(logon->user);

        put8(r, 0);
        put16(r, 0);  // Flags.

        if(!put_pascal(r, afp_version_string(logon->version)) || !put_pascal(r, uam_name(logon, logon->uam)) ||
           length > 255)
            return false;

        put8(r, AFP_UTF8_NAME);
        put16(r, (uint16_t)length);
        put(r, logon->user, length);
        put8(r, AFP_UTF8_NAME);  // The Open Directory path: none.
        put16(r, 0);
        align(r);
        return true;
    }

    if(!put_pascal(r, afp_version_string(logon->version)) || !put_pascal(r, uam_name(logon, logon->uam))) return false;

    if(logon->uam == AFP_UAM_GUEST) return true;

    if(!put_pascal(r, logon->user)) return false;

    align(r);
    return true;
}

/** FPLoginCont's start: the command, a pad byte and the ID. */
static void login_cont(request *r, uint16_t id)
{
    put8(r, AFP_LOGIN_CONT);
    put8(r, 0);
    put16(r, id);
}

/**
 * FPChangePassword's start: the command, the UAM, and the user's name at an even offset, as Inside AppleTalk gives it,
 * or two zero bytes on AFP 3, as the AFP Reference does.
 */
static bool change_start(request *r, const afp_logon *logon, afp_uam uam)
{
    put8(r, AFP_CHANGE_PASSWORD);
    put8(r, 0);

    if(!put_pascal(r, uam_name(logon, uam))) return false;

    align(r);

    if(logon->version >= AFP_VERSION_3_0)
        put16(r, 0);
    else if(!put_pascal(r, logon->user))
        return false;

    align(r);
    return true;
}

/** Randnum Exchange's key: the password, padded to eight bytes, each byte shifted left once for 2-Way Randnum. */
static bool randnum_key(const uint8_t *password, size_t length, bool two_way, uint8_t key[8])
{
    if(!padded(password, length, key, 8)) return false;

    if(two_way)
        for(int i = 0; i < 8; i++) key[i] = (uint8_t)(key[i] << 1);

    return true;
}

static int32_t login_randnum(dsi_session *dsi, const afp_logon *logon, bool two_way)
{
    request r = {0};
    uint8_t key[8];

    if(!randnum_key(logon->password, logon->password_length, two_way, key)) return AFP_E_PASSWORD_TOO_LONG;
    if(!login_start(&r, logon)) return AFP_E_NAME_TOO_LONG;

    int32_t result = send_request(dsi, &r);

    if(result != AFP_AUTH_CONTINUE || dsi->length < 10)
    {
        wipe(key, sizeof(key));
        return result && result != AFP_AUTH_CONTINUE ? result : AFP_E_BAD_REPLY;
    }

    uint16_t id = get16(dsi->buffer);
    uint8_t  answer[8], mine[8];

    smb_des_encrypt(key, dsi->buffer + 2, answer);

    r = (request){0};
    login_cont(&r, id);
    put(&r, answer, 8);

    if(two_way)
    {
        logon->random(logon->random_context, mine, sizeof(mine));
        put(&r, mine, 8);
    }

    result = send_request(dsi, &r);

    if(result == AFP_NO_ERR && two_way)
    {
        // The server proves it knows the password: it gives the client's bytes encrypted as the client would.
        uint8_t expected[8];

        smb_des_encrypt(key, mine, expected);

        if(dsi->length < 8 || base_memcmp(expected, dsi->buffer, 8)) result = AFP_E_SERVER_NOT_AUTHENTIC;
    }

    wipe(key, sizeof(key));
    return result;
}

static int32_t login_cleartext(dsi_session *dsi, const afp_logon *logon)
{
    request r = {0};
    uint8_t password[8];

    if(!padded(logon->password, logon->password_length, password, sizeof(password))) return AFP_E_PASSWORD_TOO_LONG;
    if(!login_start(&r, logon)) return AFP_E_NAME_TOO_LONG;

    put(&r, password, sizeof(password));
    wipe(password, sizeof(password));
    return send_request(dsi, &r);
}

/**
 * DHCAST128's first half, for a logon or a password change begun in @p r: Ma sent, Mb and the nonce read into
 * @p id, @p key and @p nonce. AFP_AUTH_CONTINUE when it went as it should.
 */
static int32_t dhx_exchange(dsi_session *dsi, const afp_logon *logon, request *r, uint16_t *id, uint8_t key[16],
                            uint8_t nonce[16])
{
    uint8_t secret[32], mine[16], encrypted[32];

    logon->random(logon->random_context, secret, sizeof(secret));

    int32_t result = diffie_hellman(dhx_prime, 16, dhx_generator, secret, sizeof(secret), NULL, mine, NULL);

    if(!result)
    {
        put(r, mine, 16);
        result = send_request(dsi, r);

        // ID, Mb, then the nonce and the server's signature, encrypted.
        if(result == AFP_AUTH_CONTINUE && dsi->length < 2 + 16 + 32) result = AFP_E_BAD_REPLY;
    }

    if(result == AFP_AUTH_CONTINUE)
    {
        *id = get16(dsi->buffer);
        base_memcpy(encrypted, dsi->buffer + 18, sizeof(encrypted));
        result = diffie_hellman(dhx_prime, 16, dhx_generator, secret, sizeof(secret), dsi->buffer + 2, NULL, key);

        if(!result)
        {
            decrypt_s2c(key, encrypted, sizeof(encrypted));
            base_memcpy(nonce, encrypted, 16);
            wipe(encrypted, sizeof(encrypted));
            result = AFP_AUTH_CONTINUE;
        }
    }
    else if(!result)
        result = AFP_E_BAD_REPLY;

    wipe(secret, sizeof(secret));
    return result;
}

static int32_t login_dhx(dsi_session *dsi, const afp_logon *logon)
{
    request  r = {0};
    uint8_t  key[16], nonce[16], answer[16 + 64];
    uint16_t id;

    if(logon->password_length > 64) return AFP_E_PASSWORD_TOO_LONG;
    if(!login_start(&r, logon)) return AFP_E_NAME_TOO_LONG;

    int32_t result = dhx_exchange(dsi, logon, &r, &id, key, nonce);

    if(result != AFP_AUTH_CONTINUE) return result;

    increment(nonce, sizeof(nonce));
    base_memcpy(answer, nonce, 16);
    padded(logon->password, logon->password_length, answer + 16, 64);
    encrypt_c2s(key, answer, sizeof(answer));

    r = (request){0};
    login_cont(&r, id);
    put(&r, answer, sizeof(answer));
    result = send_request(dsi, &r);

    wipe(key, sizeof(key));
    wipe(nonce, sizeof(nonce));
    wipe(answer, sizeof(answer));
    return result;
}

/** DHX2's parameters and key, from the server's first reply. */
typedef struct
{
    uint16_t id;
    size_t   length;  ///< Bytes of p, Ma and Mb.
    uint8_t  mine[AFP_DHX2_PRIME_MAX];
    uint8_t  key[16];
} dhx2_state;

/** DHX2's first reply read (ID, g, len, p, Mb), Ma made and the key derived. */
static int32_t dhx2_keys(dsi_session *dsi, const afp_logon *logon, dhx2_state *state)
{
    if(dsi->length < 8) return AFP_E_BAD_REPLY;

    uint32_t generator = (uint32_t)dsi->buffer[2] << 24 | (uint32_t)dsi->buffer[3] << 16 |
                         (uint32_t)dsi->buffer[4] << 8 | dsi->buffer[5];

    state->id     = get16(dsi->buffer);
    state->length = get16(dsi->buffer + 6);

    if(state->length < 64 || state->length > AFP_DHX2_PRIME_MAX || dsi->length < 8 + 2 * state->length || !generator)
        return AFP_E_BAD_REPLY;

    uint8_t prime[AFP_DHX2_PRIME_MAX], theirs[AFP_DHX2_PRIME_MAX], secret[AFP_DHX2_PRIME_MAX],
        shared[AFP_DHX2_PRIME_MAX];

    base_memcpy(prime, dsi->buffer + 8, state->length);
    base_memcpy(theirs, dsi->buffer + 8 + state->length, state->length);
    logon->random(logon->random_context, secret, state->length);

    int32_t result =
        diffie_hellman(prime, state->length, generator, secret, state->length, theirs, state->mine, shared);

    if(!result) smb_md5(shared, state->length, state->key);

    wipe(secret, sizeof(secret));
    wipe(shared, sizeof(shared));
    return result;
}

/**
 * DHX2's middle: Ma and the client's nonce sent after what @p r holds, the server's answer read: the client's nonce
 * plus one, checked, and the server's nonce, given in @p server_nonce, with the next ID in @p state.
 * AFP_AUTH_CONTINUE when it went as it should.
 */
static int32_t dhx2_nonces(dsi_session *dsi, const afp_logon *logon, request *r, dhx2_state *state,
                           uint8_t server_nonce[16])
{
    uint8_t nonce[16], encrypted[16], answer[32];

    logon->random(logon->random_context, nonce, sizeof(nonce));
    base_memcpy(encrypted, nonce, sizeof(nonce));
    encrypt_c2s(state->key, encrypted, sizeof(encrypted));

    put(r, state->mine, state->length);
    put(r, encrypted, sizeof(encrypted));

    int32_t result = send_request(dsi, r);

    if(result != AFP_AUTH_CONTINUE) return result ? result : AFP_E_BAD_REPLY;
    if(dsi->length < 2 + 32) return AFP_E_BAD_REPLY;

    state->id = get16(dsi->buffer);
    base_memcpy(answer, dsi->buffer + 2, sizeof(answer));
    decrypt_s2c(state->key, answer, sizeof(answer));
    increment(nonce, sizeof(nonce));

    if(base_memcmp(answer, nonce, 16)) result = AFP_E_SERVER_NOT_AUTHENTIC;

    base_memcpy(server_nonce, answer + 16, 16);
    wipe(answer, sizeof(answer));
    wipe(nonce, sizeof(nonce));
    return result;
}

static int32_t login_dhx2(dsi_session *dsi, const afp_logon *logon)
{
    request    r = {0};
    dhx2_state state;
    uint8_t    server_nonce[16], answer[16 + 256];

    if(logon->password_length > 256) return AFP_E_PASSWORD_TOO_LONG;
    if(!login_start(&r, logon)) return AFP_E_NAME_TOO_LONG;

    int32_t result = send_request(dsi, &r);

    if(result != AFP_AUTH_CONTINUE) return result ? result : AFP_E_BAD_REPLY;
    if((result = dhx2_keys(dsi, logon, &state))) return result;

    r = (request){0};
    login_cont(&r, state.id);
    result = dhx2_nonces(dsi, logon, &r, &state, server_nonce);

    if(result == AFP_AUTH_CONTINUE)
    {
        increment(server_nonce, sizeof(server_nonce));
        base_memcpy(answer, server_nonce, 16);
        padded(logon->password, logon->password_length, answer + 16, 256);
        encrypt_c2s(state.key, answer, sizeof(answer));

        r = (request){0};
        login_cont(&r, state.id);
        put(&r, answer, sizeof(answer));
        result = send_request(dsi, &r);
        wipe(answer, sizeof(answer));
    }

    wipe(&state, sizeof(state));
    wipe(server_nonce, sizeof(server_nonce));
    return result;
}

// Microsoft's UAMs (D398): FPLogin's reply is eight random bytes, then the server's OEM code page for the Macintosh
// characters 80h to FFh, FFh where it has none.

#define MS_CHALLENGE 8    ///< The server's random bytes.
#define MS_TABLE     128  ///< Its table of characters, after them.
#define MS_REPLY     (MS_CHALLENGE + MS_TABLE)
#define MS_OEM_MAX   14     ///< Microsoft V1.0's and MS2.0's changes: LM's limit.
#define MS_BUFFER    516    ///< SAMR's encrypted password: 512 bytes and the length.
#define MS3_CHANGE   0x120  ///< MS3.0's change: its structure's length.

/** Mac Roman's lower-case letters from 80h and their capitals, as Microsoft's UAM upper-cases a password for LM. */
static const uint8_t mac_roman_capitals[][2] = {
    {0x87, 0xE7},
    {0x88, 0xCB},
    {0x89, 0xE5},
    {0x8A, 0x80},
    {0x8B, 0xCC},
    {0x8C, 0x81},
    {0x8D, 0x82},
    {0x8E, 0x83},
    {0x8F, 0xE9},
    {0x90, 0xE6},
    {0x91, 0xE8},
    {0x92, 0xEA},
    {0x93, 0xED},
    {0x94, 0xEB},
    {0x95, 0xEC},
    {0x96, 0x84},
    {0x97, 0xEE},
    {0x98, 0xF1},
    {0x99, 0xEF},
    {0x9A, 0x85},
    {0x9B, 0xCD},
    {0x9C, 0xF2},
    {0x9D, 0xF4},
    {0x9E, 0xF3},
    {0x9F, 0x86},
    {0xBE, 0xAE},
    {0xBF, 0xAF},
    {0xCF, 0xCE},
    {0xD8, 0xD9},
};

static void put32le(request *r, uint32_t value)
{
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};

    put(r, bytes, 4);
}

/** DES with a key of seven bytes, spread over eight with the parity bits left out, as LM and NTLM use it. */
static void des7(const uint8_t key[7], const uint8_t in[8], uint8_t out[8])
{
    uint8_t spread[8] = {key[0],
                         (uint8_t)(key[0] << 7 | key[1] >> 1),
                         (uint8_t)(key[1] << 6 | key[2] >> 2),
                         (uint8_t)(key[2] << 5 | key[3] >> 3),
                         (uint8_t)(key[3] << 4 | key[4] >> 4),
                         (uint8_t)(key[4] << 3 | key[5] >> 5),
                         (uint8_t)(key[5] << 2 | key[6] >> 6),
                         (uint8_t)(key[6] << 1)};

    smb_des_encrypt(spread, in, out);
    wipe(spread, sizeof(spread));
}

/** Sixteen bytes encrypted with a key of sixteen: each half with seven bytes of it, as SAMR hides one hash by another.
 */
static void des16(const uint8_t key[16], const uint8_t in[16], uint8_t out[16])
{
    des7(key, in, out);
    des7(key + 7, in + 8, out + 8);
}

/** LM's hash of an OEM password, upper-cased already, of at most 14 bytes. */
static void lm_hash(const uint8_t *password, size_t length, uint8_t hash[16])
{
    static const uint8_t magic[8] = {'K', 'G', 'S', '!', '@', '#', '$', '%'};
    uint8_t              padded14[14];

    padded(password, length, padded14, sizeof(padded14));
    des7(padded14, magic, hash);
    des7(padded14 + 7, magic, hash + 8);
    wipe(padded14, sizeof(padded14));
}

/** LM's response: the challenge encrypted with the hash, padded with zeros to 21 bytes, in three keys. */
static void lm_response(const uint8_t hash[16], const uint8_t challenge[8], uint8_t response[24])
{
    uint8_t key[21] = {0};

    base_memcpy(key, hash, 16);
    des7(key, challenge, response);
    des7(key + 7, challenge, response + 8);
    des7(key + 14, challenge, response + 16);
    wipe(key, sizeof(key));
}

/**
 * A password in the Macintosh encoding as Microsoft's UAM gives it to LM: at most 14 bytes, upper-cased where @p upper
 * (ASCII's letters and Mac Roman's), each byte from 80h through the server's @p table. In @p out, @p *out_length
 * bytes.
 */
static int32_t ms_oem(const uint8_t *password, size_t length, const uint8_t table[MS_TABLE], bool upper,
                      uint8_t out[MS_OEM_MAX], size_t *out_length)
{
    if(length > MS_OEM_MAX) return AFP_E_PASSWORD_TOO_LONG;

    for(size_t i = 0; i < length; i++)
    {
        uint8_t c = password[i];

        if(upper && c >= 'a' && c <= 'z') c = (uint8_t)(c - ('a' - 'A'));

        if(upper && c >= 0x80)
            for(size_t k = 0; k < sizeof(mac_roman_capitals) / sizeof(mac_roman_capitals[0]); k++)
                if(mac_roman_capitals[k][0] == c)
                {
                    c = mac_roman_capitals[k][1];
                    break;
                }

        if(c >= 0x80)
        {
            c = table[c - 0x80];

            if(c == 0xFF)
            {
                wipe(out, MS_OEM_MAX);
                return AFP_E_PASSWORD_CHARACTER;
            }
        }

        out[i] = c;
    }

    *out_length = length;
    return 0;
}

/** A password as a C string, for lib/smb's NTLM: its UTF-8 where given, else its bytes as they are. */
static int32_t ms_unicode(const char *utf8, const uint8_t *password, size_t length, char out[65])
{
    if(!utf8)
    {
        if(length > 64) return AFP_E_PASSWORD_TOO_LONG;

        base_memcpy(out, password, length);
        out[length] = 0;
        return 0;
    }

    if(base_strlen(utf8) > 64) return AFP_E_PASSWORD_TOO_LONG;

    base_strlcpy(out, utf8, 65);
    return 0;
}

/**
 * Microsoft's FPLogin: the version, the UAM, the user's name as typed ("DOMAIN\user" too) and the computer's name,
 * or two zero bytes for Microsoft V1.0 without one. The server's random bytes and table are left in @p reply.
 */
static int32_t ms_login_start(dsi_session *dsi, const afp_logon *logon, uint8_t reply[MS_REPLY])
{
    request r = {0};

    put8(&r, AFP_LOGIN);

    if(!put_pascal(&r, afp_version_string(logon->version)) || !put_pascal(&r, uam_name(logon, logon->uam)) ||
       !put_pascal(&r, logon->user))
        return AFP_E_NAME_TOO_LONG;

    if(logon->workstation && *logon->workstation)
    {
        if(!put_pascal(&r, logon->workstation)) return AFP_E_NAME_TOO_LONG;
    }
    else if(logon->uam == AFP_UAM_MS1)
        put16(&r, 0);

    align(&r);

    int32_t result = send_request(dsi, &r);

    if(result != AFP_AUTH_CONTINUE) return result ? result : AFP_E_BAD_REPLY;
    if(dsi->length < MS_REPLY) return AFP_E_BAD_REPLY;

    base_memcpy(reply, dsi->buffer, MS_REPLY);
    return result;
}

/**
 * LMv2's response for MS2.0 and MS3.0: NTOWFv2 of the UTF-8 password over the user's name and the domain, which a
 * "DOMAIN\user" name gives (none otherwise), and eight random bytes of the client's.
 */
static int32_t ms_lmv2(const afp_logon *logon, const uint8_t challenge[8], uint8_t response[24])
{
    const char *name       = logon->utf8_user ? logon->utf8_user : logon->user;
    const char *slash      = name;
    char        domain[16] = {0}, user[256], password[65];
    uint8_t     key[16], mine[8];

    while(*slash && *slash != '\\') slash++;

    if(*slash)
    {
        size_t n = (size_t)(slash - name);

        if(n >= sizeof(domain)) return AFP_E_NAME_TOO_LONG;

        base_memcpy(domain, name, n);
        name = slash + 1;
    }

    if(base_strlen(name) >= sizeof(user)) return AFP_E_NAME_TOO_LONG;

    base_strlcpy(user, name, sizeof(user));

    int32_t result = ms_unicode(logon->utf8_password, logon->password, logon->password_length, password);

    if(result) return result;

    smb_ntowfv2(user, domain, password, key);
    logon->random(logon->random_context, mine, sizeof(mine));
    smb_lmv2_response(key, challenge, mine, response);
    wipe(password, sizeof(password));
    wipe(key, sizeof(key));
    return 0;
}

/** Microsoft V1.0, MS2.0 and MS3.0: FPLogin, then FPLoginCont with the response alone. The table in @p table. */
static int32_t login_ms(dsi_session *dsi, const afp_logon *logon, uint8_t table[MS_TABLE])
{
    uint8_t reply[MS_REPLY], response[24];

    if(logon->password_length > afp_uam_password_max(logon->uam)) return AFP_E_PASSWORD_TOO_LONG;

    int32_t result = ms_login_start(dsi, logon, reply);

    if(result != AFP_AUTH_CONTINUE) return result;

    if(logon->uam == AFP_UAM_MS1)
    {
        uint8_t oem[MS_OEM_MAX], hash[16];
        size_t  length;

        result = ms_oem(logon->password, logon->password_length, reply + MS_CHALLENGE, true, oem, &length);

        if(result) return result;

        lm_hash(oem, length, hash);
        lm_response(hash, reply, response);
        wipe(oem, sizeof(oem));
        wipe(hash, sizeof(hash));
    }
    else if((result = ms_lmv2(logon, reply, response)))
        return result;

    request r = {0};

    put8(&r, AFP_LOGIN_CONT);
    put8(&r, 0);
    put(&r, response, sizeof(response));
    wipe(response, sizeof(response));

    if(table) base_memcpy(table, reply + MS_CHALLENGE, MS_TABLE);

    // A logon that succeeds answers with four bytes, the seconds until the password expires, which are not used.
    return send_request(dsi, &r);
}

/** Microsoft's FPChangePassword: the length of the new password, the UAM and the user's name, each at an even offset.
 */
static bool ms_change_start(request *r, const afp_logon *logon, size_t length)
{
    put8(r, AFP_CHANGE_PASSWORD);
    put8(r, (uint8_t)length);

    if(!put_pascal(r, uam_name(logon, logon->uam))) return false;

    align(r);

    if(!put_pascal(r, logon->user)) return false;

    align(r);
    return true;
}

/** SAMR's encrypted password: @p length bytes of @p password at the end of 512 random ones, its length, under RC4. */
static void ms_buffer(const afp_logon *logon, const uint8_t key[16], const uint8_t *password, size_t length,
                      uint8_t buffer[MS_BUFFER])
{
    logon->random(logon->random_context, buffer, 512 - length);
    base_memcpy(buffer + 512 - length, password, length);
    buffer[512] = (uint8_t)length;
    buffer[513] = (uint8_t)(length >> 8);
    buffer[514] = 0;
    buffer[515] = 0;
    smb_rc4(key, 16, buffer, MS_BUFFER);
}

static int32_t change_ms(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length,
                         const char *utf8_password)
{
    if(logon->uam != AFP_UAM_MS3 && (logon->password_length > MS_OEM_MAX || length > MS_OEM_MAX))
        return AFP_E_PASSWORD_TOO_LONG;
    if(length > 64) return AFP_E_PASSWORD_TOO_LONG;

    uint8_t table[MS_TABLE];
    int32_t result = login_ms(dsi, logon, table);

    if(result) return result;

    request r = {0};
    uint8_t old_hash[16], new_hash[16], verifier[16], buffer[MS_BUFFER], old_oem[MS_OEM_MAX], new_oem[MS_OEM_MAX],
        new_as_typed[MS_OEM_MAX];
    size_t old_length = 0, new_length = 0, typed_length = 0;

    if(!ms_change_start(&r, logon, length)) return AFP_E_NAME_TOO_LONG;

    if(logon->uam == AFP_UAM_MS3)
    {
        // SAMR's Unicode change: the NT hashes, the new password in UTF-16LE, and the second half of the buffer.
        char    old_text[65], new_text[65];
        uint8_t utf16[128];

        if((result = ms_unicode(logon->utf8_password, logon->password, logon->password_length, old_text)) ||
           (result = ms_unicode(utf8_password, password, length, new_text)))
            return result;

        size_t n = smb_utf16(new_text, utf16, sizeof(utf16));

        if(!n && *new_text) result = AFP_E_PASSWORD_TOO_LONG;

        smb_nt_hash(old_text, old_hash);
        smb_nt_hash(new_text, new_hash);
        wipe(old_text, sizeof(old_text));
        wipe(new_text, sizeof(new_text));

        if(!result)
        {
            ms_buffer(logon, old_hash, utf16, n, buffer);
            des16(new_hash, old_hash, verifier);
            put(&r, "ChP", 4);
            put32le(&r, MS3_CHANGE);
            put32le(&r, 1);
            put(&r, buffer + MS_BUFFER / 2, MS_BUFFER / 2);
            put(&r, verifier, sizeof(verifier));
            put16(&r, 0);
        }

        wipe(utf16, sizeof(utf16));
    }
    else if(!(result = ms_oem(logon->password, logon->password_length, table, true, old_oem, &old_length)) &&
            !(result = ms_oem(password, length, table, true, new_oem, &new_length)))
    {
        lm_hash(old_oem, old_length, old_hash);
        lm_hash(new_oem, new_length, new_hash);

        if(logon->uam == AFP_UAM_MS1)
        {
            // Both LM hashes, the old then the new.
            put(&r, old_hash, 16);
            put(&r, new_hash, 16);
        }
        else if(!(result = ms_oem(password, length, table, false, new_as_typed, &typed_length)))
        {
            // SAMR's OEM change: the old LM hash under the new, then the new password as typed under the old hash.
            des16(new_hash, old_hash, verifier);
            ms_buffer(logon, old_hash, new_as_typed, typed_length, buffer);
            put(&r, verifier, sizeof(verifier));
            put(&r, buffer, sizeof(buffer));
        }
    }

    if(!result) result = send_request(dsi, &r);

    wipe(&r, sizeof(r));
    wipe(old_hash, sizeof(old_hash));
    wipe(new_hash, sizeof(new_hash));
    wipe(verifier, sizeof(verifier));
    wipe(buffer, sizeof(buffer));
    wipe(old_oem, sizeof(old_oem));
    wipe(new_oem, sizeof(new_oem));
    wipe(new_as_typed, sizeof(new_as_typed));
    return result;
}

int32_t afp_login(dsi_session *dsi, const afp_logon *logon)
{
    switch(logon->uam)
    {
        case AFP_UAM_GUEST:
        {
            request r = {0};

            login_start(&r, logon);
            return send_request(dsi, &r);
        }
        case AFP_UAM_CLEARTEXT:
            return login_cleartext(dsi, logon);
        case AFP_UAM_RANDNUM:
            return login_randnum(dsi, logon, false);
        case AFP_UAM_TWO_WAY:
            return login_randnum(dsi, logon, true);
        case AFP_UAM_DHCAST128:
            return login_dhx(dsi, logon);
        case AFP_UAM_DHX2:
            return login_dhx2(dsi, logon);
        case AFP_UAM_MS1:
        case AFP_UAM_MS2:
        case AFP_UAM_MS3:
            return login_ms(dsi, logon, NULL);
        default:
            return AFP_E_BAD_UAM;
    }
}

int32_t afp_logout(dsi_session *dsi)
{
    request r = {0};

    put8(&r, AFP_LOGOUT);
    put8(&r, 0);
    return send_request(dsi, &r);
}

static int32_t change_cleartext(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length)
{
    request r = {0};
    uint8_t old[8], new[8];

    if(!padded(logon->password, logon->password_length, old, 8) || !padded(password, length, new, 8))
        return AFP_E_PASSWORD_TOO_LONG;

    if(change_start(&r, logon, AFP_UAM_CLEARTEXT))
    {
        put(&r, old, 8);
        put(&r, new, 8);
    }
    else
        r.full = true;

    wipe(old, sizeof(old));
    wipe(new, sizeof(new));
    return send_request(dsi, &r);
}

static int32_t change_randnum(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length)
{
    request r = {0};
    uint8_t old[8], new[8], old_by_new[8], new_by_old[8];

    if(!randnum_key(logon->password, logon->password_length, false, old) || !randnum_key(password, length, false, new))
        return AFP_E_PASSWORD_TOO_LONG;

    if(change_start(&r, logon, AFP_UAM_RANDNUM))
    {
        // The old password encrypted with the new one, then the new one with the old.
        smb_des_encrypt(new, old, old_by_new);
        smb_des_encrypt(old, new, new_by_old);
        put(&r, old_by_new, 8);
        put(&r, new_by_old, 8);
    }
    else
        r.full = true;

    wipe(old, sizeof(old));
    wipe(new, sizeof(new));
    return send_request(dsi, &r);
}

static int32_t change_dhx(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length)
{
    request  r = {0};
    uint8_t  key[16], nonce[16], answer[16 + 64 + 64];
    uint16_t id;

    if(logon->password_length > 64 || length > 64) return AFP_E_PASSWORD_TOO_LONG;
    if(!change_start(&r, logon, AFP_UAM_DHCAST128)) return AFP_E_NAME_TOO_LONG;

    put16(&r, 0);  // The ID, none yet.

    int32_t result = dhx_exchange(dsi, logon, &r, &id, key, nonce);

    if(result != AFP_AUTH_CONTINUE) return result;

    // The nonce plus one, the new password, then the old.
    increment(nonce, sizeof(nonce));
    base_memcpy(answer, nonce, 16);
    padded(password, length, answer + 16, 64);
    padded(logon->password, logon->password_length, answer + 80, 64);
    encrypt_c2s(key, answer, sizeof(answer));

    r = (request){0};
    change_start(&r, logon, AFP_UAM_DHCAST128);
    put16(&r, id);
    put(&r, answer, sizeof(answer));
    result = send_request(dsi, &r);

    wipe(key, sizeof(key));
    wipe(nonce, sizeof(nonce));
    wipe(answer, sizeof(answer));
    return result;
}

static int32_t change_dhx2(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length)
{
    request    r = {0};
    dhx2_state state;
    uint8_t    server_nonce[16], answer[16 + 256 + 256];

    if(logon->password_length > 256 || length > 256) return AFP_E_PASSWORD_TOO_LONG;
    if(!change_start(&r, logon, AFP_UAM_DHX2)) return AFP_E_NAME_TOO_LONG;

    put16(&r, 0);

    int32_t result = send_request(dsi, &r);

    if(result != AFP_AUTH_CONTINUE) return result ? result : AFP_E_BAD_REPLY;
    if((result = dhx2_keys(dsi, logon, &state))) return result;

    r = (request){0};
    change_start(&r, logon, AFP_UAM_DHX2);
    put16(&r, state.id);
    result = dhx2_nonces(dsi, logon, &r, &state, server_nonce);

    if(result == AFP_AUTH_CONTINUE)
    {
        increment(server_nonce, sizeof(server_nonce));
        base_memcpy(answer, server_nonce, 16);
        padded(password, length, answer + 16, 256);
        padded(logon->password, logon->password_length, answer + 272, 256);
        encrypt_c2s(state.key, answer, sizeof(answer));

        r = (request){0};
        change_start(&r, logon, AFP_UAM_DHX2);
        put16(&r, state.id);
        put(&r, answer, sizeof(answer));
        result = send_request(dsi, &r);
        wipe(answer, sizeof(answer));
    }

    wipe(&state, sizeof(state));
    wipe(server_nonce, sizeof(server_nonce));
    return result;
}

int32_t afp_change_password(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length,
                            const char *utf8_password)
{
    switch(logon->uam)
    {
        case AFP_UAM_CLEARTEXT:
            return change_cleartext(dsi, logon, password, length);
        case AFP_UAM_RANDNUM:
        case AFP_UAM_TWO_WAY:
            return change_randnum(dsi, logon, password, length);
        case AFP_UAM_DHCAST128:
            return change_dhx(dsi, logon, password, length);
        case AFP_UAM_DHX2:
            return change_dhx2(dsi, logon, password, length);
        case AFP_UAM_MS1:
        case AFP_UAM_MS2:
        case AFP_UAM_MS3:
            return change_ms(dsi, logon, password, length, utf8_password);
        default:
            return AFP_E_BAD_UAM;
    }
}
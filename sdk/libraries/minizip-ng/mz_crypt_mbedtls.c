// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the terms of minizip-ng's own license, zlib's, as the library it is a part of: see its LICENSE.
 */
/**
 * @file mz_crypt_mbedtls.c
 * @brief minizip-ng's hashes and ciphers on the SDK's mbedTLS, as mz_crypt_openssl.c on OpenSSL.
 *
 * Random numbers are DOS64's, mz_os_rand()'s.
 */

#include "mz.h"
#include "mz_crypt.h"
#include "mz_os.h"

#include <stdlib.h>
#include <string.h>

#include <mbedtls/aes.h>
#include <mbedtls/constant_time.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>

#define GCM_IV_SIZE 12

int32_t mz_crypt_rand(uint8_t *buf, int32_t size) { return mz_os_rand(buf, size); }

/** mbedTLS's digest for a MZ_HASH_*, or NULL. */
static const mbedtls_md_info_t *digest_of(uint16_t algorithm)
{
    switch(algorithm)
    {
        case MZ_HASH_SHA1: return mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);
        case MZ_HASH_SHA224: return mbedtls_md_info_from_type(MBEDTLS_MD_SHA224);
        case MZ_HASH_SHA256: return mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        case MZ_HASH_SHA384: return mbedtls_md_info_from_type(MBEDTLS_MD_SHA384);
        case MZ_HASH_SHA512: return mbedtls_md_info_from_type(MBEDTLS_MD_SHA512);
        default: return NULL;
    }
}

// ----- Hashes

typedef struct
{
    mbedtls_md_context_t context;
    int                  started;
    uint16_t             algorithm;
} hash;

void mz_crypt_sha_reset(void *handle)
{
    hash *sha = handle;

    mbedtls_md_free(&sha->context);
    mbedtls_md_init(&sha->context);
    sha->started = 0;
}

int32_t mz_crypt_sha_begin(void *handle)
{
    hash *sha = handle;

    if(!sha) return MZ_PARAM_ERROR;

    mz_crypt_sha_reset(sha);

    const mbedtls_md_info_t *digest = digest_of(sha->algorithm);

    if(!digest) return MZ_PARAM_ERROR;

    if(mbedtls_md_setup(&sha->context, digest, 0)) return MZ_MEM_ERROR;

    if(mbedtls_md_starts(&sha->context)) return MZ_HASH_ERROR;

    sha->started = 1;
    return MZ_OK;
}

int32_t mz_crypt_sha_update(void *handle, const void *buf, int32_t size)
{
    hash *sha = handle;

    if(!sha || !buf || size < 0 || !sha->started) return MZ_PARAM_ERROR;

    return mbedtls_md_update(&sha->context, buf, (size_t)size) ? MZ_HASH_ERROR : size;
}

int32_t mz_crypt_sha_end(void *handle, uint8_t *digest, int32_t digest_size)
{
    hash *sha = handle;

    if(!sha || !digest || !sha->started) return MZ_PARAM_ERROR;

    if(digest_size < mbedtls_md_get_size(digest_of(sha->algorithm))) return MZ_PARAM_ERROR;

    return mbedtls_md_finish(&sha->context, digest) ? MZ_HASH_ERROR : MZ_OK;
}

int32_t mz_crypt_sha_set_algorithm(void *handle, uint16_t algorithm)
{
    if(!digest_of(algorithm)) return MZ_PARAM_ERROR;

    ((hash *)handle)->algorithm = algorithm;
    return MZ_OK;
}

void *mz_crypt_sha_create(void)
{
    hash *sha = calloc(1, sizeof(hash));

    if(sha) sha->algorithm = MZ_HASH_SHA256;

    return sha;
}

void mz_crypt_sha_delete(void **handle)
{
    if(!handle) return;

    if(*handle) mz_crypt_sha_reset(*handle);

    free(*handle);
    *handle = NULL;
}

// ----- AES

typedef struct
{
    int32_t mode;
    int     keyed;  ///< The key is set.
    union
    {
        mbedtls_aes_context aes;
        mbedtls_gcm_context gcm;
    };
    int     has_gcm;  ///< Which of the two contexts there is.
    uint8_t iv[MZ_AES_BLOCK_SIZE];
} cipher;

void mz_crypt_aes_reset(void *handle)
{
    cipher *aes = handle;

    if(aes->keyed && aes->has_gcm)
        mbedtls_gcm_free(&aes->gcm);
    else if(aes->keyed)
        mbedtls_aes_free(&aes->aes);

    mbedtls_platform_zeroize(aes->iv, sizeof(aes->iv));
    aes->keyed = 0;
}

static int32_t set_key(cipher *aes, const void *key, int32_t key_length, const void *iv, int32_t iv_length,
                       int encrypt)
{
    if(!aes || !key || (key_length != 16 && key_length != 24 && key_length != 32)) return MZ_PARAM_ERROR;

    mz_crypt_aes_reset(aes);

    int failed;

    switch(aes->mode)
    {
        case MZ_AES_MODE_GCM:
            if(!iv || iv_length < GCM_IV_SIZE) return MZ_PARAM_ERROR;

            mbedtls_gcm_init(&aes->gcm);
            aes->has_gcm = 1;
            failed       = mbedtls_gcm_setkey(&aes->gcm, MBEDTLS_CIPHER_ID_AES, key, (unsigned)key_length * 8) ||
                     mbedtls_gcm_starts(&aes->gcm, encrypt ? MBEDTLS_GCM_ENCRYPT : MBEDTLS_GCM_DECRYPT, iv,
                                        (size_t)iv_length);
            break;
        case MZ_AES_MODE_ECB:
        case MZ_AES_MODE_CBC:
            if(iv && iv_length != MZ_AES_BLOCK_SIZE) return MZ_PARAM_ERROR;

            if(iv) memcpy(aes->iv, iv, MZ_AES_BLOCK_SIZE);

            mbedtls_aes_init(&aes->aes);
            aes->has_gcm = 0;
            failed       = encrypt ? mbedtls_aes_setkey_enc(&aes->aes, key, (unsigned)key_length * 8)
                                   : mbedtls_aes_setkey_dec(&aes->aes, key, (unsigned)key_length * 8);
            break;
        default: return MZ_PARAM_ERROR;
    }

    aes->keyed = 1;

    if(!failed) return MZ_OK;

    mz_crypt_aes_reset(aes);
    return MZ_CRYPT_ERROR;
}

int32_t mz_crypt_aes_set_encrypt_key(void *handle, const void *key, int32_t key_length, const void *iv,
                                     int32_t iv_length)
{
    return set_key(handle, key, key_length, iv, iv_length, 1);
}

int32_t mz_crypt_aes_set_decrypt_key(void *handle, const void *key, int32_t key_length, const void *iv,
                                     int32_t iv_length)
{
    return set_key(handle, key, key_length, iv, iv_length, 0);
}

/** Whole blocks, in place; @p operation is MBEDTLS_AES_ENCRYPT or MBEDTLS_AES_DECRYPT. Returns their size. */
static int32_t crypt(cipher *aes, const void *aad, int32_t aad_size, uint8_t *buf, int32_t size, int operation)
{
    if(!aes || !buf || size < 0 || size % MZ_AES_BLOCK_SIZE || !aes->keyed) return MZ_PARAM_ERROR;

    int has_aad = aad && aad_size > 0;

    if(aes->has_gcm)
    {
        size_t done = 0;

        if(has_aad && mbedtls_gcm_update_ad(&aes->gcm, aad, (size_t)aad_size)) return MZ_CRYPT_ERROR;

        if(mbedtls_gcm_update(&aes->gcm, buf, (size_t)size, buf, (size_t)size, &done) || done != (size_t)size)
            return MZ_CRYPT_ERROR;

        return size;
    }

    if(has_aad) return MZ_PARAM_ERROR;

    if(aes->mode == MZ_AES_MODE_CBC)
        return mbedtls_aes_crypt_cbc(&aes->aes, operation, (size_t)size, aes->iv, buf, buf) ? MZ_CRYPT_ERROR : size;

    for(int32_t at = 0; at < size; at += MZ_AES_BLOCK_SIZE)
        if(mbedtls_aes_crypt_ecb(&aes->aes, operation, buf + at, buf + at)) return MZ_CRYPT_ERROR;

    return size;
}

int32_t mz_crypt_aes_encrypt(void *handle, const void *aad, int32_t aad_size, uint8_t *buf, int32_t size)
{
    return crypt(handle, aad, aad_size, buf, size, MBEDTLS_AES_ENCRYPT);
}

int32_t mz_crypt_aes_decrypt(void *handle, const void *aad, int32_t aad_size, uint8_t *buf, int32_t size)
{
    return crypt(handle, aad, aad_size, buf, size, MBEDTLS_AES_DECRYPT);
}

/** GCM's last bytes, any number of them, in place, and its tag in @p tag. */
static int32_t finish(cipher *aes, uint8_t *buf, int32_t size, uint8_t *tag, int32_t tag_size)
{
    size_t done = 0;

    if(!aes || !tag || !aes->keyed || !aes->has_gcm || size < 0 || tag_size < 4 || tag_size > MZ_AES_BLOCK_SIZE)
        return MZ_PARAM_ERROR;

    if(buf && size &&
       (mbedtls_gcm_update(&aes->gcm, buf, (size_t)size, buf, (size_t)size, &done) || done != (size_t)size))
        return MZ_CRYPT_ERROR;

    return mbedtls_gcm_finish(&aes->gcm, NULL, 0, &done, tag, (size_t)tag_size) ? MZ_CRYPT_ERROR : size;
}

int32_t mz_crypt_aes_encrypt_final(void *handle, uint8_t *buf, int32_t size, uint8_t *tag, int32_t tag_size)
{
    return finish(handle, buf, size, tag, tag_size);
}

int32_t mz_crypt_aes_decrypt_final(void *handle, uint8_t *buf, int32_t size, const uint8_t *tag, int32_t tag_size)
{
    uint8_t made[MZ_AES_BLOCK_SIZE];

    if(!tag) return MZ_PARAM_ERROR;

    int32_t result = finish(handle, buf, size, made, tag_size);

    if(result >= 0 && mbedtls_ct_memcmp(made, tag, (size_t)tag_size)) result = MZ_CRYPT_ERROR;

    mbedtls_platform_zeroize(made, sizeof(made));
    return result;
}

void mz_crypt_aes_set_mode(void *handle, int32_t mode) { ((cipher *)handle)->mode = mode; }

void *mz_crypt_aes_create(void) { return calloc(1, sizeof(cipher)); }

void mz_crypt_aes_delete(void **handle)
{
    if(!handle) return;

    if(*handle) mz_crypt_aes_reset(*handle);

    free(*handle);
    *handle = NULL;
}

// ----- HMAC

/** From two hashes, as mbedTLS does not copy its own HMAC's state, which mz_crypt_pbkdf2() does at each step. */
typedef struct
{
    mbedtls_md_context_t inner, outer;  ///< With the key hashed in.
    int                  keyed;
    uint16_t             algorithm;
} keyed_hash;

void mz_crypt_hmac_reset(void *handle)
{
    keyed_hash *hmac = handle;

    mbedtls_md_free(&hmac->inner);
    mbedtls_md_free(&hmac->outer);
    mbedtls_md_init(&hmac->inner);
    mbedtls_md_init(&hmac->outer);
    hmac->keyed = 0;
}

int32_t mz_crypt_hmac_init(void *handle, const void *key, int32_t key_length)
{
    keyed_hash *hmac = handle;

    if(!hmac || !key || key_length < 0) return MZ_PARAM_ERROR;

    mz_crypt_hmac_reset(hmac);

    const mbedtls_md_info_t *digest = digest_of(hmac->algorithm);

    if(!digest) return MZ_PARAM_ERROR;

    if(mbedtls_md_setup(&hmac->inner, digest, 0) || mbedtls_md_setup(&hmac->outer, digest, 0)) return MZ_MEM_ERROR;

    size_t  block = hmac->algorithm == MZ_HASH_SHA384 || hmac->algorithm == MZ_HASH_SHA512 ? 128 : 64;
    uint8_t inner[128] = {0}, outer[128];
    int     failed = 0;

    // A key longer than a block is its hash.
    if((size_t)key_length > block)
        failed = mbedtls_md(digest, key, (size_t)key_length, inner);
    else
        memcpy(inner, key, (size_t)key_length);

    for(size_t i = 0; i < block; i++)
    {
        outer[i] = inner[i] ^ 0x5C;
        inner[i] ^= 0x36;
    }

    failed = failed || mbedtls_md_starts(&hmac->inner) || mbedtls_md_update(&hmac->inner, inner, block) ||
             mbedtls_md_starts(&hmac->outer) || mbedtls_md_update(&hmac->outer, outer, block);
    mbedtls_platform_zeroize(inner, sizeof(inner));
    mbedtls_platform_zeroize(outer, sizeof(outer));

    if(failed) return MZ_HASH_ERROR;

    hmac->keyed = 1;
    return MZ_OK;
}

int32_t mz_crypt_hmac_update(void *handle, const void *buf, int32_t size)
{
    keyed_hash *hmac = handle;

    if(!hmac || !buf || size < 0 || !hmac->keyed) return MZ_PARAM_ERROR;

    return mbedtls_md_update(&hmac->inner, buf, (size_t)size) ? MZ_HASH_ERROR : MZ_OK;
}

int32_t mz_crypt_hmac_end(void *handle, uint8_t *digest, int32_t digest_size)
{
    keyed_hash *hmac = handle;
    uint8_t     inner[MBEDTLS_MD_MAX_SIZE];

    if(!hmac || !digest || !hmac->keyed) return MZ_PARAM_ERROR;

    size_t size = mbedtls_md_get_size(digest_of(hmac->algorithm));

    if(digest_size < 0 || (size_t)digest_size < size) return MZ_BUF_ERROR;

    int failed = mbedtls_md_finish(&hmac->inner, inner) || mbedtls_md_update(&hmac->outer, inner, size) ||
                 mbedtls_md_finish(&hmac->outer, digest);

    // Both have ended: the next needs the key again, or a copy.
    hmac->keyed = 0;
    return failed ? MZ_HASH_ERROR : MZ_OK;
}

int32_t mz_crypt_hmac_copy(void *src_handle, void *target_handle)
{
    keyed_hash *source = src_handle, *target = target_handle;

    if(!source || !target || !source->keyed) return MZ_PARAM_ERROR;

    const mbedtls_md_info_t *digest = digest_of(source->algorithm);

    // The contexts are kept when they are of the same hash, as a key's thousand steps copy them each time.
    if(mbedtls_md_info_from_ctx(&target->inner) != digest || mbedtls_md_info_from_ctx(&target->outer) != digest)
    {
        mz_crypt_hmac_reset(target);

        if(mbedtls_md_setup(&target->inner, digest, 0) || mbedtls_md_setup(&target->outer, digest, 0))
            return MZ_MEM_ERROR;
    }

    if(mbedtls_md_clone(&target->inner, &source->inner) || mbedtls_md_clone(&target->outer, &source->outer))
        return MZ_HASH_ERROR;

    target->algorithm = source->algorithm;
    target->keyed     = 1;
    return MZ_OK;
}

void mz_crypt_hmac_set_algorithm(void *handle, uint16_t algorithm) { ((keyed_hash *)handle)->algorithm = algorithm; }

void *mz_crypt_hmac_create(void)
{
    keyed_hash *hmac = calloc(1, sizeof(keyed_hash));

    if(hmac) hmac->algorithm = MZ_HASH_SHA256;

    return hmac;
}

void mz_crypt_hmac_delete(void **handle)
{
    if(!handle) return;

    if(*handle) mz_crypt_hmac_reset(*handle);

    free(*handle);
    *handle = NULL;
}
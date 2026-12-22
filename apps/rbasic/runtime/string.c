// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file string.c
 * @brief RBASIC's strings: descriptors, the string space and its collector, and QBasic's string functions (D321).
 *
 * Each string in the string space is a block: a header naming its owner descriptor and its length, then its
 * characters. A freed block has no owner, and is garbage until the collector, run when an allocation finds no room,
 * moves the live blocks down over it.
 */

#include "runtime/string.h"

#include "common/errors.h"
#include "runtime/format.h"

#include <string.h>

typedef struct
{
    rbrt_str *owner;  ///< NULL once freed.
    size_t    len;
} block;

#define ALIGN(n) (((n) + sizeof(void *) - 1) & ~(sizeof(void *) - 1))

static size_t block_size(size_t len) { return ALIGN(sizeof(block) + len); }

static bool in_heap(const rbrt_heap *h, const uint8_t *p) { return p >= h->base && p < h->base + h->size; }

static block *block_of(const rbrt_str *s) { return (block *)(s->data - sizeof(block)); }

void rbrt_heap_init(rbrt_heap *h, void *memory, size_t size, uint32_t origin)
{
    h->base   = memory;
    h->size   = size & ~(sizeof(void *) - 1);
    h->top    = 0;
    h->origin = origin;
}

size_t rbrt_heap_collect(rbrt_heap *h)
{
    size_t from = 0, to = 0;
    while(from < h->top)
    {
        block *b    = (block *)(h->base + from);
        size_t size = block_size(b->len);
        if(b->owner != NULL)
        {
            if(to != from) memmove(h->base + to, b, size);
            block *moved       = (block *)(h->base + to);
            moved->owner->data = h->base + to + sizeof(block);
            to += size;
        }
        from += size;
    }
    h->top = to;
    return h->size - h->top;
}

uint32_t rbrt_sadd(const rbrt_heap *h, const rbrt_str *s)
{
    if(s->len == 0 || !in_heap(h, s->data)) return 0;
    return h->origin + (uint32_t)(s->data - h->base);
}

size_t rbrt_str_room(const rbrt_heap *h, const rbrt_str *s)
{
    if(s->data == NULL || !in_heap(h, s->data)) return s->len;
    return block_of(s)->len;
}

bool rbrt_heap_header(const rbrt_heap *h, size_t offset)
{
    size_t at = 0;
    while(at < h->top)
    {
        const block *b = (const block *)(h->base + at);
        if(offset < at + sizeof(block)) return offset >= at;
        at += block_size(b->len);
    }
    return false;
}

bool rbrt_heap_intact(const rbrt_heap *h)
{
    size_t at = 0;
    while(at < h->top)
    {
        const block *b = (const block *)(h->base + at);
        if(b->len > RB_STRING_MAX || at + block_size(b->len) > h->top) return false;
        if(b->owner != NULL && (b->owner->data != (const uint8_t *)(b + 1) || b->owner->len != b->len)) return false;
        at += block_size(b->len);
    }
    return true;
}

void rbrt_str_free(rbrt_heap *h, rbrt_str *s)
{
    if(s->data != NULL && in_heap(h, s->data)) block_of(s)->owner = NULL;
    s->data = NULL;
    s->len  = 0;
}

/** Allocates len characters for a new string owned by s, which must be empty; collects when there is no room. */
static int allocate(rbrt_heap *h, rbrt_str *s, size_t len)
{
    s->data = NULL;
    s->len  = 0;
    if(len == 0) return RB_OK;
    if(len > RB_STRING_MAX) return RB_ERR_OUT_OF_STRING_SPACE;
    size_t size = block_size(len);
    if(h->top + size > h->size) rbrt_heap_collect(h);
    if(h->top + size > h->size) return RB_ERR_OUT_OF_STRING_SPACE;
    block *b = (block *)(h->base + h->top);
    b->owner = s;
    b->len   = len;
    h->top += size;
    s->data = (uint8_t *)(b + 1);
    s->len  = (uint16_t)len;
    return RB_OK;
}

void rbrt_str_move(rbrt_heap *h, rbrt_str *dst, rbrt_str *src)
{
    if(dst == src) return;
    rbrt_str_free(h, dst);
    *dst = *src;
    if(dst->data != NULL && in_heap(h, dst->data)) block_of(dst)->owner = dst;
    src->data = NULL;
    src->len  = 0;
}

int rbrt_str_set(rbrt_heap *h, rbrt_str *dst, const void *data, size_t len)
{
    rbrt_str tmp;
    int      err = allocate(h, &tmp, len);
    if(err) return err;
    if(len) memcpy(tmp.data, data, len);
    rbrt_str_move(h, dst, &tmp);
    return RB_OK;
}

int rbrt_str_copy(rbrt_heap *h, rbrt_str *dst, const rbrt_str *src)
{
    if(dst == src) return RB_OK;
    rbrt_str tmp;
    int      err = allocate(h, &tmp, src->len);
    if(err) return err;
    if(tmp.len) memcpy(tmp.data, src->data, tmp.len);
    rbrt_str_move(h, dst, &tmp);
    return RB_OK;
}

int rbrt_str_compare(const rbrt_str *a, const rbrt_str *b)
{
    size_t n = a->len < b->len ? a->len : b->len;
    int    c = n ? memcmp(a->data, b->data, n) : 0;
    if(c) return c;
    return (int)a->len - (int)b->len;
}

/** Makes out a copy of part of s: count characters from position from (0-based), both within s. */
static int substring(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, size_t from, size_t count)
{
    rbrt_str tmp;
    int      err = allocate(h, &tmp, count);
    if(err) return err;
    if(count) memcpy(tmp.data, s->data + from, count);
    rbrt_str_move(h, out, &tmp);
    return RB_OK;
}

int rbrt_concat(rbrt_heap *h, rbrt_str *out, const rbrt_str *a, const rbrt_str *b)
{
    rbrt_str tmp;
    int      err = allocate(h, &tmp, (size_t)a->len + b->len);
    if(err) return err;
    size_t alen = a->len;
    if(alen) memcpy(tmp.data, a->data, alen);
    if(b->len) memcpy(tmp.data + alen, b->data, b->len);
    rbrt_str_move(h, out, &tmp);
    return RB_OK;
}

int rbrt_left(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, int n)
{
    if(n < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    return substring(h, out, s, 0, (size_t)n < s->len ? (size_t)n : s->len);
}

int rbrt_right(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, int n)
{
    if(n < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    size_t count = (size_t)n < s->len ? (size_t)n : s->len;
    return substring(h, out, s, s->len - count, count);
}

int rbrt_mid(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, int start, int length)
{
    if(start < 1) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(length < 0 && length != RBRT_NO_LENGTH) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if((size_t)start > s->len) return substring(h, out, s, 0, 0);
    size_t rest  = s->len - (size_t)(start - 1);
    size_t count = length == RBRT_NO_LENGTH || (size_t)length > rest ? rest : (size_t)length;
    return substring(h, out, s, (size_t)start - 1, count);
}

int rbrt_instr(const rbrt_str *s, const rbrt_str *find, int start, rb_integer *out)
{
    if(start < 1) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    *out = 0;
    if((size_t)start > s->len) return RB_OK;
    if(find->len == 0)
    {
        *out = (rb_integer)start;
        return RB_OK;
    }
    for(size_t i = (size_t)start - 1; i + find->len <= s->len; i++)
        if(memcmp(s->data + i, find->data, find->len) == 0)
        {
            *out = (rb_integer)(i + 1);
            return RB_OK;
        }
    return RB_OK;
}

static int change_case(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, bool upper)
{
    rbrt_str tmp;
    int      err = allocate(h, &tmp, s->len);
    if(err) return err;
    for(size_t i = 0; i < tmp.len; i++)
    {
        uint8_t c = s->data[i];
        if(upper && c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
        if(!upper && c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
        tmp.data[i] = c;
    }
    rbrt_str_move(h, out, &tmp);
    return RB_OK;
}

int rbrt_lcase(rbrt_heap *h, rbrt_str *out, const rbrt_str *s) { return change_case(h, out, s, false); }

int rbrt_ucase(rbrt_heap *h, rbrt_str *out, const rbrt_str *s) { return change_case(h, out, s, true); }

int rbrt_ltrim(rbrt_heap *h, rbrt_str *out, const rbrt_str *s)
{
    size_t from = 0;
    while(from < s->len && s->data[from] == ' ') from++;
    return substring(h, out, s, from, s->len - from);
}

int rbrt_rtrim(rbrt_heap *h, rbrt_str *out, const rbrt_str *s)
{
    size_t len = s->len;
    while(len > 0 && s->data[len - 1] == ' ') len--;
    return substring(h, out, s, 0, len);
}

static int repeat(rbrt_heap *h, rbrt_str *out, int n, uint8_t c)
{
    if(n < 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    rbrt_str tmp;
    int      err = allocate(h, &tmp, (size_t)n);
    if(err) return err;
    if(n) memset(tmp.data, c, (size_t)n);
    rbrt_str_move(h, out, &tmp);
    return RB_OK;
}

int rbrt_space(rbrt_heap *h, rbrt_str *out, int n) { return repeat(h, out, n, ' '); }

int rbrt_string_code(rbrt_heap *h, rbrt_str *out, int n, int code) { return repeat(h, out, n, (uint8_t)code); }

int rbrt_string_char(rbrt_heap *h, rbrt_str *out, int n, const rbrt_str *s)
{
    if(s->len == 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    return repeat(h, out, n, s->data[0]);
}

int rbrt_chr(rbrt_heap *h, rbrt_str *out, int code)
{
    if(code < 0 || code > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    uint8_t c = (uint8_t)code;
    return rbrt_str_set(h, out, &c, 1);
}

int rbrt_asc(const rbrt_str *s, rb_integer *out)
{
    if(s->len == 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    *out = s->data[0];
    return RB_OK;
}

int rbrt_str_number(rbrt_heap *h, rbrt_str *out, rbrt_num n)
{
    char   text[RBRT_NUMBER_TEXT_MAX];
    size_t len;
    int    err = rbrt_number_text(n, text, &len);
    if(err) return err;
    return rbrt_str_set(h, out, text, len);
}

int rbrt_val_string(const rbrt_str *s, rb_double *out) { return rbrt_val(s->data, s->len, out); }

int rbrt_hex_string(rbrt_heap *h, rbrt_str *out, rbrt_num n)
{
    char text[RBRT_NUMBER_TEXT_MAX];
    int  err = rbrt_hex(n, text);
    if(err) return err;
    return rbrt_str_set(h, out, text, strlen(text));
}

int rbrt_oct_string(rbrt_heap *h, rbrt_str *out, rbrt_num n)
{
    char text[RBRT_NUMBER_TEXT_MAX];
    int  err = rbrt_oct(n, text);
    if(err) return err;
    return rbrt_str_set(h, out, text, strlen(text));
}

/* MKI$ and its kin; the host and DOS64 are little-endian, as the bytes QBasic writes. */

int rbrt_mki(rbrt_heap *h, rbrt_str *out, rb_integer v) { return rbrt_str_set(h, out, &v, sizeof(v)); }

int rbrt_mkl(rbrt_heap *h, rbrt_str *out, rb_long v) { return rbrt_str_set(h, out, &v, sizeof(v)); }

/** /MBF: MKS$, MKD$, CVS and CVD in Microsoft Binary Format, for every program the process runs. */
static bool mbf_switch;

void rbrt_set_mbf(bool on) { mbf_switch = on; }

bool rbrt_mbf(void) { return mbf_switch; }

int rbrt_mks(rbrt_heap *h, rbrt_str *out, rb_single v)
{
    if(mbf_switch) return rbrt_mksmbf(h, out, v);
    return rbrt_str_set(h, out, &v, sizeof(v));
}

int rbrt_mkd(rbrt_heap *h, rbrt_str *out, rb_double v)
{
    if(mbf_switch) return rbrt_mkdmbf(h, out, v);
    return rbrt_str_set(h, out, &v, sizeof(v));
}

static int bytes_of(const rbrt_str *s, void *out, size_t size)
{
    if(s->len < size) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    memcpy(out, s->data, size);
    return RB_OK;
}

int rbrt_cvi(const rbrt_str *s, rb_integer *out) { return bytes_of(s, out, sizeof(*out)); }

int rbrt_cvl(const rbrt_str *s, rb_long *out) { return bytes_of(s, out, sizeof(*out)); }

int rbrt_cvs(const rbrt_str *s, rb_single *out)
{
    if(mbf_switch) return rbrt_cvsmbf(s, out);
    return bytes_of(s, out, sizeof(*out));
}

int rbrt_cvd(const rbrt_str *s, rb_double *out)
{
    if(mbf_switch) return rbrt_cvdmbf(s, out);
    return bytes_of(s, out, sizeof(*out));
}

/* Microsoft Binary Format */

int rbrt_single_to_mbf(rb_single v, uint8_t mbf[4])
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    uint32_t exponent = (bits >> 23) & 0xFF;
    memset(mbf, 0, 4);
    if(exponent == 0xFF || exponent + 2 > 0xFF) return RB_ERR_OVERFLOW;
    if(exponent == 0) return RB_OK;  // zero, or a denormal MBF cannot hold
    mbf[0] = (uint8_t)bits;
    mbf[1] = (uint8_t)(bits >> 8);
    mbf[2] = (uint8_t)(((bits >> 16) & 0x7F) | ((bits >> 24) & 0x80));
    mbf[3] = (uint8_t)(exponent + 2);
    return RB_OK;
}

int rbrt_double_to_mbf(rb_double v, uint8_t mbf[8])
{
    uint64_t bits;
    memcpy(&bits, &v, sizeof(bits));
    int exponent = (int)((bits >> 52) & 0x7FF);
    memset(mbf, 0, 8);
    if(exponent == 0x7FF || exponent - 894 > 0xFF) return RB_ERR_OVERFLOW;
    if(exponent == 0 || exponent - 894 <= 0) return RB_OK;
    uint64_t mantissa = (bits & 0xFFFFFFFFFFFFFULL) << 3;
    for(int i = 0; i < 7; i++) mbf[i] = (uint8_t)(mantissa >> (8 * i));
    mbf[6] = (uint8_t)((mbf[6] & 0x7F) | ((bits >> 56) & 0x80));
    mbf[7] = (uint8_t)(exponent - 894);
    return RB_OK;
}

rb_single rbrt_mbf_to_single(const uint8_t mbf[4])
{
    if(mbf[3] <= 2) return 0;  // zero, or below IEEE 754's normal numbers: QBasic gives 0
    uint32_t  bits = ((uint32_t)(mbf[2] & 0x80) << 24) | ((uint32_t)(mbf[3] - 2) << 23) |
                     ((uint32_t)(mbf[2] & 0x7F) << 16) | ((uint32_t)mbf[1] << 8) | mbf[0];
    rb_single v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

rb_double rbrt_mbf_to_double(const uint8_t mbf[8])
{
    if(mbf[7] == 0) return 0;
    uint64_t mantissa = 0;
    for(int i = 0; i < 7; i++) mantissa |= (uint64_t)mbf[i] << (8 * i);
    mantissa &= 0x7FFFFFFFFFFFFFULL;  // 55 bits
    uint64_t exponent = (uint64_t)mbf[7] + 894;
    // Round the 55 bits to IEEE 754's 52, to nearest, ties to even; a carry goes into the exponent.
    uint64_t rest     = mantissa & 7;
    mantissa >>= 3;
    if(rest > 4 || (rest == 4 && (mantissa & 1))) mantissa++;
    uint64_t  bits = ((uint64_t)(mbf[6] & 0x80) << 56) | ((exponent << 52) + mantissa);
    rb_double v;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

int rbrt_mksmbf(rbrt_heap *h, rbrt_str *out, rb_single v)
{
    uint8_t mbf[4];
    int     err = rbrt_single_to_mbf(v, mbf);
    if(err) return err;
    return rbrt_str_set(h, out, mbf, sizeof(mbf));
}

int rbrt_mkdmbf(rbrt_heap *h, rbrt_str *out, rb_double v)
{
    uint8_t mbf[8];
    int     err = rbrt_double_to_mbf(v, mbf);
    if(err) return err;
    return rbrt_str_set(h, out, mbf, sizeof(mbf));
}

int rbrt_cvsmbf(const rbrt_str *s, rb_single *out)
{
    if(s->len < 4) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    *out = rbrt_mbf_to_single(s->data);
    return RB_OK;
}

int rbrt_cvdmbf(const rbrt_str *s, rb_double *out)
{
    if(s->len < 8) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    *out = rbrt_mbf_to_double(s->data);
    return RB_OK;
}

/* Statements that change a string in place */

int rbrt_mid_assign(rbrt_str *target, int start, int length, const rbrt_str *s)
{
    if(start < 1 || (size_t)start > target->len) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(length < 0 && length != RBRT_NO_LENGTH) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    size_t room  = target->len - (size_t)(start - 1);
    size_t count = s->len;
    if(length >= 0 && (size_t)length < count) count = (size_t)length;
    if(count > room) count = room;
    if(count) memmove(target->data + start - 1, s->data, count);
    return RB_OK;
}

void rbrt_fixed_assign(uint8_t *fixed, size_t width, const rbrt_str *s)
{
    size_t count = s->len < width ? s->len : width;
    if(count) memmove(fixed, s->data, count);
    memset(fixed + count, ' ', width - count);
}

void rbrt_lset(rbrt_str *target, const rbrt_str *s) { rbrt_fixed_assign(target->data, target->len, s); }

void rbrt_rset(rbrt_str *target, const rbrt_str *s)
{
    size_t width = target->len;
    if(s->len >= width)
    {
        if(width) memmove(target->data, s->data, width);
        return;
    }
    memmove(target->data + width - s->len, s->data, s->len);
    memset(target->data, ' ', width - s->len);
}
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file string.h
 * @brief RBASIC's strings: descriptors, the string space and its collector, and QBasic's string functions (D321).
 *
 * A variable-length string is a descriptor, rbrt_str, which variables, array elements and temporaries hold. Its
 * characters live in the string space, rbrt_heap, a block of memory the runtime manages as QBasic did: each string's
 * block records the descriptor that owns it, so that the collector can move the strings together to free space and
 * update their descriptors. FRE("") collects and tells the free space, and SADD a string's place in it, in QBasic's
 * terms. A descriptor may also point outside the string space (a constant, a fixed-length string): the runtime reads
 * such strings and never moves or frees them.
 *
 * Every function that makes a string writes it to an output descriptor, freeing what that held, and reads its
 * arguments through their descriptors after it has allocated, so that a collection in between does no harm and the
 * output may be one of the arguments (A$ = LEFT$(A$, 2)). Numeric arguments are INTEGERs the caller has converted
 * (with rbrt_to_integer, whose Overflow is QBasic's for LEFT$(A$, 32768)). Bad arguments are Illegal function call,
 * as QBasic gives them: a negative length or count, a start position below 1, CHR$ of a code outside 0 to 255, ASC
 * of an empty string, CVI of a string too short.
 */

#ifndef RBASIC_RUNTIME_STRING_H
#define RBASIC_RUNTIME_STRING_H

#include "common/rbasic.h"
#include "runtime/number.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A string descriptor: its length and where its characters are. */
    typedef struct rbrt_str
    {
        uint8_t *data;  ///< NULL for the empty string.
        uint16_t len;
    } rbrt_str;

    /** The string space. */
    typedef struct
    {
        uint8_t *base;    ///< Its memory.
        size_t   size;    ///< Its size in bytes.
        size_t   top;     ///< Where the next block goes; blocks below are live or garbage.
        uint32_t origin;  ///< The address SADD gives for the first byte of the space.
    } rbrt_heap;

    /** Makes a string space of the memory given, which must stay valid and be aligned for a pointer. */
    void     rbrt_heap_init(rbrt_heap *h, void *memory, size_t size, uint32_t origin);
    /** Moves the live strings together and returns the free space: FRE(""). */
    size_t   rbrt_heap_collect(rbrt_heap *h);
    /** SADD: where a string's characters are, from the space's origin; 0 for the empty string. */
    uint32_t rbrt_sadd(const rbrt_heap *h, const rbrt_str *s);

    /*
     * What the model of the PC (hw/) asks of the space when a program POKEs into descriptors and strings (D339): how
     * many characters a string's block holds, whether a byte of the space is a block's own bookkeeping rather than
     * characters, and whether every live string's descriptor still matches its block, as QBasic checks when FRE("")
     * moves its strings ("String space corrupt").
     */
    size_t rbrt_str_room(const rbrt_heap *h, const rbrt_str *s);
    bool   rbrt_heap_header(const rbrt_heap *h, size_t offset);
    bool   rbrt_heap_intact(const rbrt_heap *h);

    /** A descriptor of characters outside the string space (a constant), which the runtime will not free. */
    static inline rbrt_str rbrt_str_view(const void *data, size_t len)
    {
        rbrt_str s = {(uint8_t *)data, (uint16_t)len};
        return s;
    }

    /** Frees what a descriptor holds and makes it the empty string. */
    void rbrt_str_free(rbrt_heap *h, rbrt_str *s);
    /** Assigns bytes that are not in the string space to a string. */
    int  rbrt_str_set(rbrt_heap *h, rbrt_str *dst, const void *data, size_t len);
    /** Assigns a string to another: A$ = B$. */
    int  rbrt_str_copy(rbrt_heap *h, rbrt_str *dst, const rbrt_str *src);
    /** Gives a string's characters to another descriptor, leaving the first empty: a temporary to a variable. */
    void rbrt_str_move(rbrt_heap *h, rbrt_str *dst, rbrt_str *src);
    /** Compares two strings byte by byte, a shorter one before the longer it starts: <0, 0 or >0. */
    int  rbrt_str_compare(const rbrt_str *a, const rbrt_str *b);

    /* String functions */
    int rbrt_concat(rbrt_heap *h, rbrt_str *out, const rbrt_str *a, const rbrt_str *b);
    int rbrt_left(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, int n);
    int rbrt_right(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, int n);
/** The length of MID$ when it is not given: no INTEGER has this value. */
#define RBRT_NO_LENGTH (-65536)

    /** MID$(s, start[, length]): length is RBRT_NO_LENGTH when it is not given. */
    int rbrt_mid(rbrt_heap *h, rbrt_str *out, const rbrt_str *s, int start, int length);
    /** INSTR([start,] s, find): start is 1 when it is not given. */
    int rbrt_instr(const rbrt_str *s, const rbrt_str *find, int start, rb_integer *out);
    int rbrt_lcase(rbrt_heap *h, rbrt_str *out, const rbrt_str *s);
    int rbrt_ucase(rbrt_heap *h, rbrt_str *out, const rbrt_str *s);
    int rbrt_ltrim(rbrt_heap *h, rbrt_str *out, const rbrt_str *s);
    int rbrt_rtrim(rbrt_heap *h, rbrt_str *out, const rbrt_str *s);
    int rbrt_space(rbrt_heap *h, rbrt_str *out, int n);
    /** STRING$(n, code): the code's low byte, as QBasic takes it (STRING$(3, 256) is three CHR$(0)). */
    int rbrt_string_code(rbrt_heap *h, rbrt_str *out, int n, int code);
    /** STRING$(n, s$): s$'s first character; an empty s$ is Illegal function call. */
    int rbrt_string_char(rbrt_heap *h, rbrt_str *out, int n, const rbrt_str *s);
    int rbrt_chr(rbrt_heap *h, rbrt_str *out, int code);
    int rbrt_asc(const rbrt_str *s, rb_integer *out);
    int rbrt_str_number(rbrt_heap *h, rbrt_str *out, rbrt_num n);  ///< STR$
    int rbrt_val_string(const rbrt_str *s, rb_double *out);        ///< VAL
    int rbrt_hex_string(rbrt_heap *h, rbrt_str *out, rbrt_num n);  ///< HEX$
    int rbrt_oct_string(rbrt_heap *h, rbrt_str *out, rbrt_num n);  ///< OCT$

    /*
     * MKI$, MKL$, MKS$, MKD$ and their inverses: the numbers' bytes, little-endian, IEEE 754 for SINGLE and DOUBLE; in
     * Microsoft Binary Format for SINGLE and DOUBLE while /MBF is on, as MKSMBF$ and its kin give them.
     */
    int  rbrt_mki(rbrt_heap *h, rbrt_str *out, rb_integer v);
    int  rbrt_mkl(rbrt_heap *h, rbrt_str *out, rb_long v);
    int  rbrt_mks(rbrt_heap *h, rbrt_str *out, rb_single v);
    int  rbrt_mkd(rbrt_heap *h, rbrt_str *out, rb_double v);
    int  rbrt_cvi(const rbrt_str *s, rb_integer *out);
    int  rbrt_cvl(const rbrt_str *s, rb_long *out);
    int  rbrt_cvs(const rbrt_str *s, rb_single *out);
    int  rbrt_cvd(const rbrt_str *s, rb_double *out);
    /**
     * QBasic's /MBF: MKS$, MKD$, CVS and CVD as MKSMBF$, MKDMBF$, CVSMBF and CVDMBF, for every program the process
     * runs (RBASIC's IDE, or a compiled program whose header says so). Off at the start. Nothing else changes: PUT and
     * GET of SINGLE and DOUBLE variables still write and read IEEE 754.
     */
    void rbrt_set_mbf(bool on);
    bool rbrt_mbf(void);

    /*
     * Microsoft Binary Format, as MKSMBF$, MKDMBF$, CVSMBF and CVDMBF (and /MBF) use it: a byte of exponent biased by
     * 129 after the significand, whose top bit is the sign. A number too large for it is Overflow; one too small for
     * it, or for IEEE 754 without denormals, is 0.
     */
    int       rbrt_single_to_mbf(rb_single v, uint8_t mbf[4]);
    int       rbrt_double_to_mbf(rb_double v, uint8_t mbf[8]);
    rb_single rbrt_mbf_to_single(const uint8_t mbf[4]);
    rb_double rbrt_mbf_to_double(const uint8_t mbf[8]);
    int       rbrt_mksmbf(rbrt_heap *h, rbrt_str *out, rb_single v);
    int       rbrt_mkdmbf(rbrt_heap *h, rbrt_str *out, rb_double v);
    int       rbrt_cvsmbf(const rbrt_str *s, rb_single *out);
    int       rbrt_cvdmbf(const rbrt_str *s, rb_double *out);

    /**
     * MID$(target, start[, length]) = s: overwrites characters in place, never changing the length; length is
     * RBRT_NO_LENGTH when it is not given.
     */
    int  rbrt_mid_assign(rbrt_str *target, int start, int length, const rbrt_str *s);
    /** LSET: s at the start of the target, padded with spaces or cut to its length. */
    void rbrt_lset(rbrt_str *target, const rbrt_str *s);
    /** RSET: s at the end of the target, padded before with spaces, or cut at its end to the target's length. */
    void rbrt_rset(rbrt_str *target, const rbrt_str *s);
    /** Assignment to a fixed-length string (STRING * width): as LSET. */
    void rbrt_fixed_assign(uint8_t *fixed, size_t width, const rbrt_str *s);

#ifdef __cplusplus
}
#endif

#endif
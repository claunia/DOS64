// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sap_gpos.h
 * @brief GPOS kerning for Sapphire's TrueType text (D269).
 *
 * FreeType reads only the legacy 'kern' table, which current fonts do not carry, so the GPOS
 * table's 'kern' features are parsed here: pair positioning, format 1 (explicit pairs) and format 2
 * (class pairs), taking each pair's x advance adjustment.
 */

#ifndef DOS64_SAPPHIRE_SAP_GPOS_H
#define DOS64_SAPPHIRE_SAP_GPOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Parsed GPOS kerning. */
    typedef struct sap_gpos sap_gpos;

    /** Parses the GPOS table at @p data (@p size bytes) for its kerning. Returns NULL when there is
     *  no usable kerning or the table is malformed; kerning is then simply absent, not an error.
     *  Every read is bounds-checked, so arbitrary bytes are safe. Fuzzed on the host with libFuzzer
     *  (tests/fuzz/fuzz_ttf.c). */
    sap_gpos *sap_gpos_parse(const unsigned char *data, size_t size);

    /** Frees the parsed kerning; NULL is safe. */
    void sap_gpos_free(sap_gpos *gpos);

    /** The x advance adjustment in font units after glyph @p first when @p second follows it: in each kerning
     *  lookup the first subtable that matches the pair applies, and the lookups' adjustments add up; 0 when there
     *  is none. */
    int sap_gpos_kern(const sap_gpos *gpos, uint16_t first, uint16_t second);

#ifdef __cplusplus
}
#endif

#endif  /* DOS64_SAPPHIRE_SAP_GPOS_H */

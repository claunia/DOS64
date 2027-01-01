// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdcdisp.c
 * @brief Drawing: curses' cells to the screen's, their characters from Unicode to its code page.
 */

#include "pdcdos64.h"

#include <nls/codepage.h>
#include <nls/console.h>

// acs_map, with the Unicode characters of lines and symbols.
#include <common/acsuni.h>

static const nls_codepage *codepage;

void PDC_dos64_codepage(void)
{
    const int64_t number = dos64_get_codepage(NULL);

    codepage = number > 0 ? nls_codepage_find((uint16_t)number) : NULL;

    if(!codepage) codepage = nls_codepage_find(437);
}

/** ASCII for a line, block or symbol that the code page has nothing near to. */
static unsigned char ascii(unsigned character)
{
    if(character >= 0x2500 && character <= 0x257F)
        return character == 0x2500 || character == 0x2501 || character == 0x2550   ? '-'
               : character == 0x2502 || character == 0x2503 || character == 0x2551 ? '|'
                                                                                  : '+';

    if(character >= 0x2580 && character <= 0x259F) return '#';

    return '?';
}

unsigned char PDC_dos64_byte(unsigned character)
{
    uint8_t byte;

    if(character < 0x80) return (unsigned char)character;

    // A byte that begins a pair of a double-byte code page shows nothing by itself.
    if(nls_unicode_to_byte(codepage, character, &byte) && !nls_is_lead_byte(codepage, byte)) return byte;

    const int near = nls_console_byte(codepage, character);

    if(near > 0 && near != NLS_CONSOLE_UNKNOWN && !nls_is_lead_byte(codepage, (uint8_t)near))
        return (unsigned char)near;

    return ascii(character);
}

unsigned PDC_dos64_character(unsigned char byte)
{ return byte < 0x80 ? byte : (unsigned)nls_byte_to_unicode(codepage, byte); }

void PDC_gotoyx(int row, int col)
{
    PDC_LOG(("PDC_gotoyx() - called: row %d col %d\n", row, col));

    dos64_video_set_cursor((unsigned)row, (unsigned)col, 0);
}

/** The screen's attribute for curses' attributes. */
static unsigned attribute(attr_t attr)
{
    short fore, back;

    PDC_pair_content(PAIR_NUMBER(attr), &fore, &back);

    if(attr & A_BOLD) fore |= 8;
    if(attr & A_BLINK) back |= 8;

    if(attr & A_REVERSE)
        return (SP->termattrs & A_BLINK) ? (unsigned)((back & 7) | (((fore & 7) | (back & 8)) << 4))
                                         : (unsigned)(back | (fore << 4));

    return (unsigned)(fore | (back << 4));
}

void PDC_transform_line(int lineno, int x, int len, const chtype *srcp)
{
    uint16_t cells[256];
    attr_t   last  = 0;
    unsigned color = 0;

    PDC_LOG(("PDC_transform_line() - called: lineno=%d\n", lineno));

    while(len > 0)
    {
        const int count = len < 256 ? len : 256;

        for(int i = 0; i < count; i++)
        {
            chtype ch = srcp[i];

            const attr_t attr = ch & (A_ATTRIBUTES ^ A_ALTCHARSET);

            if(!i || attr != last)
            {
                last  = attr;
                color = attribute(attr);
            }

            if((ch & A_ALTCHARSET) && (ch & A_CHARTEXT) < 128) ch = acs_map[ch & 0x7F];

            cells[i] = (uint16_t)(PDC_dos64_byte((unsigned)(ch & A_CHARTEXT)) | (color << 8));
        }

        dos64_video_write_cells((unsigned)lineno, (unsigned)x, cells, (size_t)count);

        x += count;
        srcp += count;
        len -= count;
    }
}
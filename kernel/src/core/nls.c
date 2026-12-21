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
 * @file nls.c
 * @brief National language support: the country, the code page, and the console fonts that go with it.
 *
 * The country's information and tables come from DOS64's COUNTRY.SYS (lib/nls/country.h), read when COUNTRY= sets the
 * country and again when the code page or the country changes. A code page is only taken when the console can show it:
 * code page 437 has the built-in font, others need a font a program prepared (MODE) or one of the CPI files in
 * \\DOS64. As on MS-DOS, changing either needs NLSFUNC, which here only tells the kernel it may (D048). The double-byte
 * code pages need the pairs of \\DOS64\\DBCS.SYS and the glyphs of \\DOS64\\DBCSFONT.SYS, read the first time one is
 * selected and kept (D056).
 */

#include <base/format.h>
#include <base/string.h>
#include <cpi/cpi.h>
#include <fs/path.h>
#include <kbd/keyfile.h>
#include <nls/codepage.h>
#include <nls/country.h>
#include <nls/font.h>

#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/nls.h"
#include "core/syscall.h"
#include "dev/font.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"

_Static_assert(sizeof(nls_country) == sizeof(dos64_country_info), "dos64_country_info mirrors nls_country");
_Static_assert(DOS64_DBCS_TABLE_SIZE == NLS_DBCS_TABLE_SIZE, "DBCS tables have the same size");

#define COUNTRY_FILE_MAX (1U << 20)
#define CPI_FILE_MAX     (1U << 20)
#define FONTS_MAX        16

static nls_country current;
static uint8_t     current_dbcs[NLS_DBCS_TABLE_SIZE] = {2, 0, 0, 0};  ///< The DBCS lead byte table of INT 21h 6507h.
static uint16_t    system_codepage                   = 437;
static bool        nlsfunc;
static char        country_file[FS_PATH_MAX];

/** A code page's console fonts. */
typedef struct
{
    uint16_t codepage;
    bool     has16, has8;
    uint8_t  font16[256 * 16];
    uint8_t  font8[256 * 8];
} codepage_font;

static codepage_font *fonts[FONTS_MAX];

#define DBCS_FILE_MAX (4U << 20)
#define DBCS_PAGES    4

/// The double-byte code pages' pairs and glyphs, read once (D056).
static struct
{
    uint8_t        *pairs_file;
    size_t          pairs_size;
    uint8_t        *font_file;
    size_t          font_size;
    nls_dbcs        pairs[DBCS_PAGES];  ///< Registered with lib/nls for every program of the kernel's, lib/fs included.
    unsigned        count;
    const nls_dbcs *shown_pairs;  ///< Those of the code page on the screen, and its glyphs.
    nls_font        shown_font;
} dbcs;

const nls_country *nls_current(void) { return &current; }

/// The country CONFIG.SYS's COUNTRY named, or a program chose since; 0 while none was.
static uint16_t named_country;

uint16_t nls_named_country(void) { return named_country; }

/** Reads a whole file into the kernel heap; NULL when it cannot. */
static uint8_t *read_file(const char *path, size_t max, size_t *size, int64_t *error)
{
    fs_volume *volume;
    fs_entry   entry;
    fs_status  status = vfs_lookup(path, &volume, &entry);

    if(status != FS_OK || entry.size == 0 || entry.size > max)
    {
        *error = status == FS_OK ? SYSCALL_ERROR(DOS64_E_BAD_FORMAT) : SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);
        return NULL;
    }

    uint8_t *data = kmalloc((size_t)entry.size);

    if(!data)
    {
        *error = SYSCALL_ERROR(DOS64_E_NO_MEMORY);
        return NULL;
    }

    if(vfs_read_file(path, data, (size_t)entry.size, size) != FS_OK || *size != entry.size)
    {
        kfree(data);
        *error = SYSCALL_ERROR(DOS64_E_READ_FAULT);
        return NULL;
    }

    return data;
}

/** Looks a country and code page up in the country file. */
static int64_t find_country(uint16_t country, uint16_t codepage, nls_country *out)
{
    size_t   size;
    int64_t  error = 0;
    uint8_t *file  = read_file(country_file, COUNTRY_FILE_MAX, &size, &error);

    if(!file) return error;

    nls_country_status status = nls_country_find(file, size, country, codepage, out);

    kfree(file);

    switch(status)
    {
        case NLS_COUNTRY_OK:
            return 0;
        case NLS_COUNTRY_BAD_FILE:
            return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_DATA);
    }
}

/** The DBCS lead byte table of a country and code page, from the country file. */
static int64_t find_dbcs(uint16_t country, uint16_t codepage, uint8_t *table)
{
    size_t   size;
    int64_t  error = 0;
    uint8_t *file  = read_file(country_file, COUNTRY_FILE_MAX, &size, &error);

    if(!file) return error;

    bool found = nls_country_dbcs(file, size, country, codepage, table);

    kfree(file);

    return found ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_DATA);
}

static codepage_font *cached_font(uint16_t codepage)
{
    for(unsigned i = 0; i < FONTS_MAX; i++)
        if(fonts[i] && fonts[i]->codepage == codepage) return fonts[i];

    return NULL;
}

static codepage_font *new_font(uint16_t codepage)
{
    for(unsigned i = 0; i < FONTS_MAX; i++)
        if(!fonts[i])
        {
            fonts[i] = kzalloc(sizeof(codepage_font));

            if(fonts[i]) fonts[i]->codepage = codepage;

            return fonts[i];
        }

    return NULL;
}

/**
 * Puts ASCII's glyphs back where a code page's font moved them. Bytes 00h-7Fh are ASCII in every code page DOS64
 * knows (D051), but FreeDOS's font for code page 60258 has Azeri's dotted capital I on the letter I, and the I at F2h,
 * which lib/nls's table gives the dotted capital I, as DOSBox Staging does (nls_codepage_moved_ascii).
 */
static void ascii_glyphs(codepage_font *font, uint8_t height)
{
    uint8_t *glyphs = height == 16 ? font->font16 : font->font8;
    uint8_t  ascii, moved;

    if(!nls_codepage_moved_ascii(font->codepage, &ascii, &moved)) return;

    for(unsigned row = 0; row < height; row++)
    {
        uint8_t saved = glyphs[ascii * height + row];

        glyphs[ascii * height + row] = glyphs[moved * height + row];
        glyphs[moved * height + row] = saved;
    }
}

/** Copies a font of a CPI file into the cache entry; 14-line fonts are not used by the console. */
static void take_glyphs(codepage_font *font, const uint8_t *file, size_t size, uint8_t height)
{
    cpi_font found;

    if(cpi_find_font(file, size, font->codepage, height, &found) != CPI_OK || found.width != 8 || found.count < 256)
        return;

    base_memcpy(height == 16 ? font->font16 : font->font8, found.glyphs, 256U * height);
    ascii_glyphs(font, height);

    if(height == 16)
        font->has16 = true;
    else
        font->has8 = true;
}

typedef struct
{
    char     directory[FS_PATH_MAX];
    uint16_t codepage;
    char     found[FS_PATH_MAX];
} cpi_search;

static bool ends_with_cpi(const char *name)
{
    size_t length = base_strlen(name);

    return length > 4 && name[length - 4] == '.' && (name[length - 3] | 0x20) == 'c' &&
           (name[length - 2] | 0x20) == 'p' && (name[length - 1] | 0x20) == 'i';
}

/** Visits \\DOS64's files: stops at the first CPI file with a screen font for the code page. */
static bool visit_cpi(void *context, const fs_entry *entry)
{
    cpi_search *search = context;

    if((entry->attributes & FS_ATTR_DIRECTORY) || !ends_with_cpi(entry->name) || entry->size > CPI_FILE_MAX)
        return true;

    char path[FS_PATH_MAX];

    base_snprintf(path, sizeof(path), "%s\\%s", search->directory, entry->name);

    size_t   size;
    int64_t  error;
    uint8_t *file = read_file(path, CPI_FILE_MAX, &size, &error);

    if(!file) return true;

    cpi_font font;
    bool     has = cpi_find_font(file, size, search->codepage, 16, &font) == CPI_OK;

    kfree(file);

    if(!has) return true;

    base_strlcpy(search->found, path, sizeof(search->found));

    return false;
}

/** The console fonts of a code page: prepared ones, or those of a CPI file in \\DOS64. NULL when there are none. */
static codepage_font *font_for(uint16_t codepage)
{
    codepage_font *font = cached_font(codepage);

    if(font && font->has16) return font;

    int boot = drives_boot();

    if(boot < 0) return NULL;

    cpi_search search = {.codepage = codepage};

    base_snprintf(search.directory, sizeof(search.directory), "%c:\\DOS64", 'A' + boot);
    vfs_list(search.directory, visit_cpi, &search);

    if(!search.found[0]) return NULL;

    size_t   size;
    int64_t  error;
    uint8_t *file = read_file(search.found, CPI_FILE_MAX, &size, &error);

    if(!file) return NULL;

    if(!font) font = new_font(codepage);

    if(font)
    {
        take_glyphs(font, file, size, 16);

        if(!font->has8) take_glyphs(font, file, size, 8);

        klog("nls", "code page %u font from %s", codepage, search.found);
    }

    kfree(file);

    return font && font->has16 ? font : NULL;
}

/**
 * Reads DBCS.SYS and DBCSFONT.SYS from \\DOS64 and registers the pairs of every code page DBCS.SYS has, once both
 * are there; they are kept from then on.
 */
static bool load_dbcs(void)
{
    if(dbcs.pairs_file && dbcs.font_file) return true;

    int boot = drives_boot();

    if(boot < 0) return false;

    char    path[FS_PATH_MAX];
    int64_t error;

    base_snprintf(path, sizeof(path), "%c:\\DOS64\\DBCS.SYS", 'A' + boot);
    dbcs.pairs_file = read_file(path, DBCS_FILE_MAX, &dbcs.pairs_size, &error);
    base_snprintf(path, sizeof(path), "%c:\\DOS64\\DBCSFONT.SYS", 'A' + boot);
    dbcs.font_file = read_file(path, DBCS_FILE_MAX, &dbcs.font_size, &error);

    if(!dbcs.pairs_file || !dbcs.font_file)
    {
        if(dbcs.pairs_file) kfree(dbcs.pairs_file);
        if(dbcs.font_file) kfree(dbcs.font_file);

        dbcs.pairs_file = dbcs.font_file = NULL;
        klog("nls", "no DBCS.SYS or DBCSFONT.SYS: double-byte code pages cannot be shown");
        return false;
    }

    for(unsigned i = 0; i < nls_codepage_count && dbcs.count < DBCS_PAGES; i++)
    {
        const nls_codepage *codepage = &nls_codepages[i];

        if(nls_codepage_is_dbcs(codepage) &&
           nls_dbcs_find(dbcs.pairs_file, dbcs.pairs_size, codepage->number, &dbcs.pairs[dbcs.count]))
        {
            nls_dbcs_register(codepage->number, &dbcs.pairs[dbcs.count]);
            dbcs.count++;
        }
    }

    return true;
}

/**
 * The console fonts of a double-byte code page: code page 437's glyphs for bytes 0x00-0x7F and DBCSFONT.SYS's for the
 * single bytes from 0x80, the 8-line ones made from the 16-line ones two lines at a time. NULL without the files.
 */
static codepage_font *dbcs_font_for(uint16_t codepage, nls_font *glyphs)
{
    if(!load_dbcs() || !nls_dbcs_registered(codepage) ||
       !nls_font_find(dbcs.font_file, dbcs.font_size, codepage, glyphs))
        return NULL;

    codepage_font *font = cached_font(codepage);

    if(font && font->has16) return font;

    if(!font && !(font = new_font(codepage))) return NULL;

    base_memcpy(font->font16, font_cp437_8x16, 128 * 16);
    base_memcpy(font->font16 + 128 * 16, glyphs->narrow, 128 * 16);
    base_memcpy(font->font8, font_cp437_8x8, 128 * 8);

    for(unsigned i = 0; i < 128 * 8; i++)
        font->font8[128 * 8 + i] = (uint8_t)(glyphs->narrow[i * 2] | glyphs->narrow[i * 2 + 1]);

    font->has16 = font->has8 = true;

    return font;
}

/** The glyph of a pair of the code page on the screen. */
static const uint8_t *wide_glyph(uint8_t lead, uint8_t trail)
{
    uint32_t character = nls_dbcs_to_unicode(dbcs.shown_pairs, lead, trail);

    return character == NLS_REPLACEMENT_CHARACTER ? NULL : nls_font_wide(&dbcs.shown_font, character);
}

/** Shows a code page's font on the console. */
static void show_font(uint16_t codepage)
{
    const nls_codepage *table = nls_codepage_find(codepage);
    nls_font            glyphs;
    codepage_font      *font;

    if(nls_codepage_is_dbcs(table) && (font = dbcs_font_for(codepage, &glyphs)))
    {
        dbcs.shown_pairs = nls_dbcs_registered(codepage);
        dbcs.shown_font  = glyphs;
        screen_set_dbcs(table->lead_bytes, wide_glyph);
    }
    else
    {
        screen_set_dbcs(NULL, NULL);
        font = codepage == 437 ? cached_font(437) : font_for(codepage);
    }

    if(!font || !font->has16)
    {
        screen_set_codepage_font(NULL, NULL);
        return;
    }

    // Without an 8-line font, 43 and 50-line modes keep code page 437's.
    screen_set_codepage_font(font->font16, font->has8 ? font->font8 : NULL);
}

/** Makes a country and code page current, when the console can show the code page. */
static int64_t select(uint16_t country, uint16_t codepage)
{
    nls_country found;
    int64_t     status = find_country(country, codepage, &found);

    if(status < 0) return status;

    // Double-byte code pages are shown with the glyphs of DBCSFONT.SYS, characters of two bytes two cells wide (D056).
    nls_font glyphs;

    if(nls_codepage_is_dbcs(nls_codepage_find(found.codepage)))
    {
        if(!dbcs_font_for(found.codepage, &glyphs)) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
    }
    else if(found.codepage != 437 && !font_for(found.codepage))
        return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    uint8_t dbcs[NLS_DBCS_TABLE_SIZE];

    if(find_dbcs(country, found.codepage, dbcs) < 0)
        nls_codepage_dbcs_table(nls_codepage_find(found.codepage), dbcs, sizeof(dbcs));

    current = found;
    base_memcpy(current_dbcs, dbcs, sizeof(current_dbcs));
    show_font(found.codepage);
    keyboard_set_codepage(found.codepage);
    con_set_codepage(found.codepage);

    // Short names follow the code page (D052); one whose table DOS64 lacks leaves them in 437.
    const nls_codepage *names = nls_codepage_find(found.codepage);

    if(!names) klog("nls", "no table of code page %u for short names: they stay in 437", found.codepage);

    vfs_set_codepage(names);

    klog("nls", "country %u, code page %u", country, found.codepage);

    return 0;
}

/** The country file COUNTRY= names, or \\DOS64\\COUNTRY.SYS on the boot drive. */
static void set_country_file(const char *file)
{
    if(file && file[0])
        base_strlcpy(country_file, file, sizeof(country_file));
    else
        base_snprintf(country_file, sizeof(country_file), "%c:\\DOS64\\COUNTRY.SYS",
                      'A' + (drives_boot() >= 0 ? drives_boot() : 2));
}

bool nls_startup(uint16_t country, uint16_t codepage, const char *file, bool given)
{
    nls_country_default(&current);
    nls_codepage_dbcs_table(nls_codepage_find(437), current_dbcs, sizeof(current_dbcs));
    set_country_file(file);

    int64_t status = select(given ? country : 1, given ? codepage : 0);

    system_codepage = current.codepage;

    if(status < 0 && given) klog("nls", "COUNTRY=%u,%u: error %d", country, codepage, (int)-status);

    named_country = given && status >= 0 ? current.country : 0;
    return status >= 0 || !given;
}

uint16_t nls_country_codepage(uint16_t country, uint16_t codepage, const char *file)
{
    if(!codepage)
    {
        nls_country found;

        set_country_file(file);

        if(find_country(country, 0, &found) < 0) return 0;

        codepage = found.codepage;
    }

    if(nls_codepage_is_dbcs(nls_codepage_find(codepage))) load_dbcs();

    return codepage;
}

static int64_t sys_country_info(syscall_frame *frame)
{
    uint16_t    country  = (uint16_t)SYSCALL_ARG0(frame);
    uint16_t    codepage = (uint16_t)SYSCALL_ARG1(frame);
    nls_country found    = current;

    if((country && country != current.country) || (codepage && codepage != current.codepage))
    {
        int64_t status = find_country(country ? country : current.country, codepage, &found);

        if(status < 0) return status;
    }

    if(user_write((void *)SYSCALL_ARG2(frame), &found, sizeof(found)) < 0) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // RDX held the buffer's address until now.
    frame->rdx = found.codepage;

    return found.country;
}

static int64_t sys_dbcs(syscall_frame *frame)
{
    uint16_t country  = (uint16_t)SYSCALL_ARG0(frame);
    uint16_t codepage = (uint16_t)SYSCALL_ARG1(frame);
    size_t   max      = SYSCALL_ARG3(frame);
    uint8_t  table[NLS_DBCS_TABLE_SIZE];

    base_memcpy(table, current_dbcs, sizeof(table));

    if((country && country != current.country) || (codepage && codepage != current.codepage))
    {
        int64_t status = find_dbcs(country ? country : current.country, codepage, table);

        if(status < 0) return status;
    }

    size_t length = (size_t)(table[0] | table[1] << 8) + 2;

    if(max < length) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(user_write((void *)SYSCALL_ARG2(frame), table, length) < 0) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return (int64_t)length;
}

static int64_t sys_set_country(syscall_frame *frame)
{
    uint16_t country = (uint16_t)SYSCALL_ARG0(frame);

    if(!country) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    if(country == current.country) return 0;

    if(!nlsfunc) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    // The code page stays when the new country has it.
    int64_t status = select(country, current.codepage);

    if(status == SYSCALL_ERROR(DOS64_E_INVALID_DATA)) status = select(country, 0);

    if(status >= 0) named_country = current.country;

    return status;
}

static int64_t sys_get_codepage(syscall_frame *frame)
{
    frame->rdx = system_codepage;

    return current.codepage;
}

static int64_t sys_set_codepage(syscall_frame *frame)
{
    uint16_t codepage = (uint16_t)SYSCALL_ARG0(frame);

    if(!codepage) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    if(codepage == current.codepage) return 0;

    // MODE CON CP SELECT needs no NLSFUNC, as on MS-DOS, where it only spoke to the display (D050).
    if(!nlsfunc && !(SYSCALL_ARG1(frame) & DOS64_NLS_SELECT_DEVICE)) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    return select(current.country, codepage);
}

static int64_t sys_install(syscall_frame *frame)
{
    const char *from = (const char *)SYSCALL_ARG0(frame);

    if(!from) return nlsfunc ? 1 : 0;

    if(nlsfunc) return 1;

    char    path[FS_PATH_MAX];
    int64_t status = user_string(path, from, sizeof(path));

    if(status < 0) return status;

    // NLSFUNC may name another country file, which must hold the current country.
    char saved[FS_PATH_MAX];

    base_strlcpy(saved, country_file, sizeof(saved));

    if(path[0])
    {
        int  drive;
        char canonical[FS_PATH_MAX];

        if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK)
            return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

        base_strlcpy(country_file, canonical, sizeof(country_file));
    }

    nls_country check;

    if((status = find_country(current.country, current.codepage, &check)) < 0)
    {
        base_strlcpy(country_file, saved, sizeof(country_file));
        return status;
    }

    nlsfunc = true;
    klog("nls", "NLSFUNC installed, %s", country_file);

    return 0;
}

static int64_t sys_codepages(syscall_frame *frame)
{
    uint16_t pages[32];
    size_t   size;
    int64_t  error = 0;
    uint8_t *file  = read_file(country_file, COUNTRY_FILE_MAX, &size, &error);

    if(!file)
    {
        // Without the file there is the code page in use.
        pages[0] = current.codepage;
        size     = 1;
    }
    else
    {
        size = nls_country_codepages(file, size, current.country, pages, 32);
        kfree(file);
    }

    size_t max   = SYSCALL_ARG1(frame);
    size_t count = size < 32 ? size : 32;

    if(user_write((void *)SYSCALL_ARG0(frame), pages, (count < max ? count : max) * sizeof(uint16_t)) < 0)
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return (int64_t)count;
}

static int64_t sys_prepare_font(syscall_frame *frame)
{
    uint16_t       codepage = (uint16_t)SYSCALL_ARG0(frame);
    uint32_t       height   = (uint32_t)SYSCALL_ARG1(frame);
    const uint8_t *glyphs   = (const uint8_t *)SYSCALL_ARG2(frame);
    codepage_font *font     = cached_font(codepage);

    if(!codepage) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    if(!glyphs)
    {
        for(unsigned i = 0; font && i < FONTS_MAX; i++)
            if(fonts[i] == font)
            {
                kfree(font);
                fonts[i] = NULL;
            }

        if(codepage == current.codepage) show_font(codepage);

        return 0;
    }

    if(height != 16 && height != 8) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!font && !(font = new_font(codepage))) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(user_read(height == 16 ? font->font16 : font->font8, glyphs, 256U * height) < 0)
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    ascii_glyphs(font, height);

    if(height == 16)
        font->has16 = true;
    else
        font->has8 = true;

    if(codepage == current.codepage) show_font(codepage);

    return 0;
}

static int64_t sys_font_codepages(syscall_frame *frame)
{
    uint16_t pages[FONTS_MAX + 1];
    unsigned count = 0;

    pages[count++] = 437;

    for(unsigned i = 0; i < FONTS_MAX; i++)
        if(fonts[i] && fonts[i]->has16 && fonts[i]->codepage != 437) pages[count++] = fonts[i]->codepage;

    size_t max = SYSCALL_ARG1(frame);

    if(user_write((void *)SYSCALL_ARG0(frame), pages, (count < max ? count : max) * sizeof(uint16_t)) < 0)
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return count;
}

#define LAYOUT_MAX (64U * 1024)

static int64_t sys_keyb_install(syscall_frame *frame)
{
    const void *record = (const void *)SYSCALL_ARG0(frame);
    size_t      size   = SYSCALL_ARG1(frame);

    if(!record) return keyboard_install(NULL, 0) ? 0 : SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);

    if(size < sizeof(kbd_file_layout) || size > LAYOUT_MAX) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    void *copy = kmalloc(size);

    if(!copy) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status = user_read(copy, record, size);

    if(status == 0 && !keyboard_install(copy, size)) status = SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    kfree(copy);

    return status;
}

static int64_t sys_keyb_info(syscall_frame *frame)
{
    dos64_keyb_info info;

    keyboard_info(&info);

    return user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));
}

static int64_t sys_keyb_select(syscall_frame *frame)
{
    dos64_keyb_info info;

    keyboard_info(&info);

    if(SYSCALL_ARG0(frame) && !info.installed) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    keyboard_select(SYSCALL_ARG0(frame) != 0);

    return 0;
}

void nls_syscalls_init(void)
{
    nls_country_default(&current);

    syscall_register(DOS64_SYS_NLS_COUNTRY_INFO, sys_country_info);
    syscall_register(DOS64_SYS_NLS_SET_COUNTRY, sys_set_country);
    syscall_register(DOS64_SYS_NLS_GET_CODEPAGE, sys_get_codepage);
    syscall_register(DOS64_SYS_NLS_SET_CODEPAGE, sys_set_codepage);
    syscall_register(DOS64_SYS_NLS_INSTALL, sys_install);
    syscall_register(DOS64_SYS_NLS_CODEPAGES, sys_codepages);
    syscall_register(DOS64_SYS_NLS_PREPARE_FONT, sys_prepare_font);
    syscall_register(DOS64_SYS_NLS_FONT_CODEPAGES, sys_font_codepages);
    syscall_register(DOS64_SYS_KEYB_INSTALL, sys_keyb_install);
    syscall_register(DOS64_SYS_KEYB_INFO, sys_keyb_info);
    syscall_register(DOS64_SYS_KEYB_SELECT, sys_keyb_select);
    syscall_register(DOS64_SYS_NLS_DBCS, sys_dbcs);
}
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
 * @file fep.c
 * @brief FEP: the front-end processor, which types Japanese, Korean and Chinese in the double-byte code pages.
 *
 * FEP [/P] [/?]
 *
 * DOS64's front-end processor (decision D060), as DOS/V's and the Korean and Chinese DOSes' were: a resident program
 * that takes the keys while it is on and gives programs the characters of the double-byte code pages they make. It
 * follows the active code page: Japanese in 932 (romaji or Kana Lock's kana, converted to kanji), Korean in 949
 * (Hangul, and hanja with F9), Chinese in 936 (pinyin) and 950 (zhuyin, or pinyin with /P). Alt+` or the Kanji key
 * turns Japanese on and off, Shift+Space Korean and Ctrl+Space Chinese. What is being composed is shown at the cursor,
 * and the method and its candidates on the bottom row, over the screen and without changing it. ime.c and the
 * methods beside it do the composing; the dictionaries, DBCS.SYS and FEP.EXE are in \DOS64.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <nls/codepage.h>

#include "ime.h"

#define SERVICE    "FEP"
#define FILE_MAX   (8U << 20)
#define PATH_BYTES 260
#define LINE_MAX   160
#define CELLS_MAX  320

/// Colours: what is typed, what is converted, the segment being converted, and the status row.
#define INPUT_ATTRIBUTE   0x1F
#define CONVERT_ATTRIBUTE 0x1E
#define FOCUS_ATTRIBUTE   0x70
#define STATUS_ATTRIBUTE  0x70
#define CHOSEN_ATTRIBUTE  0x1F

enum
{
    EXIT_OK        = 0,
    EXIT_INVALID   = 1,
    EXIT_INSTALLED = 2,
    EXIT_FAILED    = 3,
};

enum
{
    DICT_JAPANESE,
    DICT_KOREAN,
    DICT_CHINESE,
    DICTS
};

static const char *const dict_names[DICTS] = {"FEPJA.DIC", "FEPKO.DIC", "FEPZH.DIC"};

static ime                 method;
static ime_dict            dicts[DICTS];
static bool                have_dict[DICTS];
static uint8_t            *pairs_file;
static size_t              pairs_size;
static nls_dbcs            pairs;
static bool                have_pairs;
static const nls_codepage *codepage;
static unsigned            codepage_number;
static bool                pinyin_950;
static bool                overlays_shown;

static unsigned active_codepage(void) { return (unsigned)dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0); }

/** Reads a whole file; NULL when it cannot. */
static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    uint8_t *data = malloc(FILE_MAX);
    size_t   done = data ? fread(data, 1, FILE_MAX, f) : 0;

    fclose(f);

    if(!data || !done)
    {
        free(data);
        return NULL;
    }

    uint8_t *smaller = realloc(data, done);

    *size = done;
    return smaller ? smaller : data;
}

/** The directory FEP.EXE is in, with its backslash, where its files are. */
static void own_directory(char *path, size_t size)
{
    const dos64_pib *pib       = dos64_get_pib();
    const char      *program   = pib && pib->program ? pib->program : "";
    const char      *separator = strrchr(program, '\\');

    snprintf(path, size, "%.*s", separator ? (int)(separator - program + 1) : 0, program);
}

static bool can_show(void *context, uint32_t character)
{
    char out[2];

    (void)context;

    return character >= ' ' && nls_codepage_encode(codepage, have_pairs ? &pairs : NULL, character, out) > 0;
}

/** Puts a character's bytes in @p out as cells; '?' for one the code page lacks. Returns the cells. */
static size_t cells_of(uint32_t character, uint8_t attribute, uint16_t *out)
{
    char   bytes[2];
    size_t count = codepage ? nls_codepage_encode(codepage, have_pairs ? &pairs : NULL, character, bytes) : 0;

    if(!count)
    {
        bytes[0] = '?';
        count    = 1;
    }

    for(size_t i = 0; i < count; i++) out[i] = (uint16_t)((uint8_t)bytes[i] | attribute << 8);

    return count;
}

/** Puts UTF-8 text as cells; returns the cells. */
static size_t text_cells(const char *text, uint8_t attribute, uint16_t *out, size_t room)
{
    size_t done = 0;

    while(*text && done + 2 <= room)
    {
        uint32_t c;

        text += nls_utf8_decode(text, strlen(text), &c);
        done += cells_of(c, attribute, out + done);
    }

    return done;
}

static void overlay(unsigned index, uint32_t column, uint32_t row, const uint16_t *cells, size_t count, int64_t cursor)
{ dos64_syscall(DOS64_SYS_CONSOLE_OVERLAY, index, column, row, (uint64_t)cells, count, (uint64_t)cursor); }

/** Shows the composition at the cursor and the method, with its candidates, on the bottom row. */
static void show(void)
{
    static uint16_t  cells[CELLS_MAX];
    static ime_cell  composed[IME_TEXT_MAX * 2];
    dos64_video_mode mode;

    if(!method.on)
    {
        if(overlays_shown)
        {
            overlay(0, 0, 0, NULL, 0, -1);
            overlay(1, 0, 0, NULL, 0, -1);
            overlays_shown = false;
        }

        return;
    }

    if(dos64_syscall(DOS64_SYS_VIDEO_GET_MODE, (uint64_t)&mode, 0, 0, 0, 0, 0) < 0 || mode.graphics) return;

    overlays_shown = true;

    // What is being composed, over the text at the cursor, the cursor where the method has it.
    size_t caret, count = ime_composition(&method, composed, sizeof(composed) / sizeof(composed[0]), &caret);
    size_t used = 0, cursor = 0;

    for(size_t i = 0; i < count && used + 2 <= CELLS_MAX; i++)
    {
        uint8_t attribute = composed[i].kind == IME_CELL_FOCUS       ? FOCUS_ATTRIBUTE
                            : composed[i].kind == IME_CELL_CONVERTED ? CONVERT_ATTRIBUTE
                                                                     : INPUT_ATTRIBUTE;

        if(i == caret) cursor = used;

        used += cells_of(composed[i].character, attribute, cells + used);
    }

    if(caret >= count) cursor = used;

    overlay(0, DOS64_OVERLAY_AT_CURSOR, 0, cells, used, used ? (int64_t)cursor : -1);

    // The bottom row: the method, and the candidates when a list is open.
    uint16_t        chosen;
    const ime_list *list    = ime_candidates(&method, &chosen);
    size_t          columns = mode.columns, row = mode.rows - 1;
    char            label[32];

    snprintf(label, sizeof(label), "[%s]", ime_mode(&method));
    used = text_cells(label, STATUS_ATTRIBUTE, cells, CELLS_MAX);

    if(!list)
    {
        overlay(1, (uint32_t)(columns - used), (uint32_t)row, cells, used, -1);
        return;
    }

    uint16_t first = (uint16_t)(chosen / IME_PAGE * IME_PAGE);

    for(uint16_t i = first; i < list->count && i < first + IME_PAGE; i++)
    {
        char number[4];

        snprintf(number, sizeof(number), " %u", i - first + 1);
        used += text_cells(number, STATUS_ATTRIBUTE, cells + used, columns - used);
        used +=
            text_cells(list->items[i], i == chosen ? CHOSEN_ATTRIBUTE : STATUS_ATTRIBUTE, cells + used, columns - used);
    }

    snprintf(label, sizeof(label), " %u/%u", chosen + 1, list->count);
    used += text_cells(label, STATUS_ATTRIBUTE, cells + used, columns - used);

    while(used < columns) cells[used++] = (uint16_t)(' ' | STATUS_ATTRIBUTE << 8);

    overlay(1, 0, (uint32_t)row, cells, used, -1);
}

/** Gives the program what the method made, before the key it is deciding about. */
static void give(void)
{
    uint16_t words[IME_COMMIT_MAX * 2];
    size_t   count = 0;

    for(uint16_t i = 0; i < method.commit_length; i++)
    {
        char   bytes[2];
        size_t made = nls_codepage_encode(codepage, have_pairs ? &pairs : NULL, method.commit[i], bytes);

        for(size_t k = 0; k < made; k++) words[count++] = (uint8_t)bytes[k];
    }

    if(count) dos64_syscall(DOS64_SYS_KEYBOARD_INSERT, (uint64_t)words, count, 0, 0, 0, 0);
}

/** The method of a code page, with its dictionary. */
static void follow_codepage(unsigned number)
{
    ime_method chosen = IME_NONE;
    int        dict   = -1;

    if(method.on)
    {
        ime_off(&method);
        give();
    }

    switch(number)
    {
        case 932:
            chosen = IME_JAPANESE;
            dict   = DICT_JAPANESE;
            break;
        case 949:
            chosen = IME_KOREAN;
            dict   = DICT_KOREAN;
            break;
        case 936:
            chosen = IME_PINYIN;
            dict   = DICT_CHINESE;
            break;
        case 950:
            chosen = pinyin_950 ? IME_PINYIN : IME_ZHUYIN;
            dict   = DICT_CHINESE;
            break;
        default:
            break;
    }

    codepage_number = number;
    codepage        = nls_codepage_find((uint16_t)number);
    have_pairs      = pairs_file && nls_dbcs_find(pairs_file, pairs_size, (uint16_t)number, &pairs);

    if(!codepage || !have_pairs) chosen = IME_NONE;

    ime_init(&method, chosen, dict >= 0 && have_dict[dict] ? &dicts[dict] : NULL, can_show, NULL);
    show();
}

static uint64_t keyboard_hook(void *context, uint64_t word)
{
    (void)context;

    unsigned now = active_codepage();

    if(now != codepage_number) follow_codepage(now);

    if(method.method == IME_NONE) return 0;

    uint8_t    shifts = (uint8_t)dos64_syscall(DOS64_SYS_KEYBOARD_KEY_SHIFTS, 0, 0, 0, 0, 0, 0);
    ime_result result = ime_key(&method, (uint16_t)word, shifts);

    give();
    show();

    return result == IME_TAKEN;
}

static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;
    (void)argument;

    // 1: whether FEP is installed.
    return function == 1 ? 1 : -1;
}

static void usage(void)
{
    printf("Installs the front-end processor that types Japanese, Korean and Chinese.\n\n"
           "FEP [/P]\n\n"
           "  /P  Types code page 950's Chinese in pinyin rather than zhuyin.\n\n"
           "It follows the active code page:\n"
           "  932  Japanese  Alt+` or Kanji turns it on and off; romaji or Kana Lock's\n"
           "                 kana, Space or Henkan converts, Enter takes the conversion.\n"
           "  949  Korean    Shift+Space turns it on and off; F9 gives a syllable's hanja.\n"
           "  936  Chinese   Ctrl+Space turns it on and off; pinyin.\n"
           "  950  Chinese   Ctrl+Space turns it on and off; zhuyin, its tone ending each\n"
           "                 syllable.\n"
           "Candidates are chosen with 1 to 9, and Page Up and Page Down show others.\n");
}

int main(int argc, char **argv)
{
    char directory[PATH_BYTES], path[PATH_BYTES];

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if((a[0] == '/' || a[0] == '-') && !strcmp(a + 1, "?"))
        {
            usage();
            return EXIT_OK;
        }

        if((a[0] == '/' || a[0] == '-') && (a[1] == 'P' || a[1] == 'p') && !a[2])
        {
            pinyin_950 = true;
            continue;
        }

        printf("Invalid parameter - %s\n", a);
        return EXIT_INVALID;
    }

    if(dos64_service_call(SERVICE, 1, 0) == 1)
    {
        printf("FEP is already installed\n");
        return EXIT_INSTALLED;
    }

    own_directory(directory, sizeof(directory));

    snprintf(path, sizeof(path), "%sDBCS.SYS", directory);
    pairs_file = read_file(path, &pairs_size);

    if(!pairs_file) printf("Cannot read %s: no double-byte code page can be typed\n", path);

    for(int i = 0; i < DICTS; i++)
    {
        size_t   size;
        uint8_t *data;

        snprintf(path, sizeof(path), "%s%s", directory, dict_names[i]);
        data = read_file(path, &size);

        if(data && ime_dict_open(&dicts[i], data, size))
            have_dict[i] = true;
        else
        {
            free(data);
            printf("Cannot read %s: its conversions are left out\n", path);
        }
    }

    follow_codepage(active_codepage());

    if(dos64_hook(DOS64_HOOK_KEYBOARD, (void *)keyboard_hook, NULL) <= 0 ||
       dos64_service_add(SERVICE, (void *)service, NULL) < 0)
    {
        printf("Cannot install FEP\n");
        return EXIT_FAILED;
    }

    printf("FEP installed; FEP /? tells the keys that turn it on\n");
    dos64_keep_resident(EXIT_OK, 0);
}
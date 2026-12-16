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
 * @file keyfile.c
 * @brief DOS64's KEYBOARD.SYS: keyboard layouts in Unicode, and building a layout for a code page from one.
 */

#include <base/string.h>
#include <kbd/keyfile.h>

_Static_assert(sizeof(kbd_file_name) == 16, "kbd_file_name is 16 bytes in the file");
_Static_assert(sizeof(kbd_file_key) == 24, "kbd_file_key is 24 bytes in the file");
_Static_assert(sizeof(kbd_file_layout) == 56, "kbd_file_layout is 56 bytes in the file");
_Static_assert(sizeof(kbd_file_extension) == 16, "kbd_file_extension is 16 bytes in the file");
_Static_assert(sizeof(kbd_file_plane) == 8, "kbd_file_plane is 8 bytes in the file");
_Static_assert(sizeof(kbd_file_release) == 52, "kbd_file_release is 52 bytes in the file");

/// Characters a layout's strings may have in the file, before they are built for a code page.
#define STRING_CHARS_MAX 4096

#define HEADER_SIZE 16

static uint16_t read16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t read32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static const kbd_file_layer *layers_of(const kbd_file_layout *layout) { return (const kbd_file_layer *)(layout + 1); }

static const kbd_file_dead *dead_of(const kbd_file_layout *layout)
{ return (const kbd_file_dead *)(layers_of(layout) + layout->layers); }

static const kbd_file_pair *pairs_of(const kbd_file_layout *layout)
{ return (const kbd_file_pair *)(dead_of(layout) + layout->dead_count); }

static const kbd_file_extension *extension_of(const kbd_file_layout *layout)
{ return (const kbd_file_extension *)(pairs_of(layout) + layout->pair_count); }

static const kbd_file_plane *planes_of(const kbd_file_layout *layout)
{ return (const kbd_file_plane *)(extension_of(layout) + 1); }

/** What each key gives in each plane, layer by layer. */
static const uint32_t *plane_values_of(const kbd_file_layout *layout)
{ return (const uint32_t *)(planes_of(layout) + extension_of(layout)->plane_count); }

/** The number of plane values, and of their scan codes, in an extended layout. */
static size_t plane_value_count(const kbd_file_layout *layout)
{ return (size_t)layout->layers * KBD_LAYOUT_KEYS * extension_of(layout)->plane_count; }

/** The scan codes of the plane values. */
static const uint8_t *plane_scans_of(const kbd_file_layout *layout)
{ return (const uint8_t *)(plane_values_of(layout) + plane_value_count(layout)); }

static const kbd_file_release *releases_of(const kbd_file_layout *layout)
{ return (const kbd_file_release *)(plane_scans_of(layout) + ((plane_value_count(layout) + 3) & ~(size_t)3)); }

/** Where each string starts, and the end. */
static const uint32_t *string_starts_of(const kbd_file_layout *layout)
{ return (const uint32_t *)(releases_of(layout) + extension_of(layout)->release_count); }

static const uint32_t *string_chars_of(const kbd_file_layout *layout)
{ return string_starts_of(layout) + extension_of(layout)->string_count + 1; }

/** Whether a key's character or plane value names a dead key and a string the layout has. */
static bool valid_value(uint32_t value, unsigned dead_count, unsigned string_count)
{
    if(value & KBD_FILE_DEAD) return (value & ~KBD_FILE_DEAD) < dead_count;
    if(value & KBD_FILE_STRING) return (value & ~KBD_FILE_STRING) < string_count;

    return true;
}

bool kbd_file_check(const void *record, size_t size)
{
    const kbd_file_layout *layout = record;

    if(!record || ((uintptr_t)record & 3) || size < sizeof(kbd_file_layout)) return false;

    if(layout->layers < 1 || layout->layers > KBD_FILE_LAYERS || layout->dead_count > KBD_DEAD_MAX ||
       layout->pair_count > KBD_PAIRS_MAX)
        return false;

    size_t needed = sizeof(kbd_file_layout) + layout->layers * sizeof(kbd_file_layer) +
                    layout->dead_count * sizeof(kbd_file_dead) + layout->pair_count * sizeof(kbd_file_pair);

    unsigned planes = 0, strings = 0;

    if(layout->flags & KBD_FILE_EXTENDED)
    {
        if(size < needed + sizeof(kbd_file_extension)) return false;

        const kbd_file_extension *extension = extension_of(layout);

        planes  = extension->plane_count;
        strings = extension->string_count;

        if(planes > KBD_PLANES_MAX || strings > KBD_STRINGS_MAX || extension->string_chars > STRING_CHARS_MAX ||
           extension->release_count > KBD_RELEASES_MAX * KBD_FILE_LAYERS)
            return false;

        size_t values = (size_t)layout->layers * KBD_LAYOUT_KEYS * planes;

        needed += sizeof(kbd_file_extension) + planes * sizeof(kbd_file_plane) + values * 4 + ((values + 3) & ~3U) +
                  extension->release_count * sizeof(kbd_file_release) + (strings + 1 + extension->string_chars) * 4;
    }

    if(layout->size != needed || size < needed) return false;

    const kbd_file_dead *dead = dead_of(layout);

    for(unsigned i = 0; i < layout->dead_count; i++)
        if((uint32_t)dead[i].first + dead[i].count > layout->pair_count) return false;

    for(unsigned l = 0; l < layout->layers; l++)
        for(unsigned k = 0; k < KBD_LAYOUT_KEYS; k++)
            for(unsigned c = 0; c < 4; c++)
                if(!valid_value(layers_of(layout)[l].keys[k].chars[c], layout->dead_count, strings)) return false;

    if(!(layout->flags & KBD_FILE_EXTENDED)) return true;

    const uint32_t *values = plane_values_of(layout);

    for(size_t i = 0; i < (size_t)layout->layers * KBD_LAYOUT_KEYS * planes; i++)
        if(!valid_value(values[i], layout->dead_count, strings)) return false;

    const kbd_file_release *releases = releases_of(layout);

    for(unsigned r = 0; r < extension_of(layout)->release_count; r++)
    {
        if(releases[r].key >= KBD_LAYOUT_KEYS || releases[r].layer >= layout->layers) return false;

        // A release gives a character or a command, not a dead key or a string.
        for(unsigned c = 0; c < KBD_FILE_COLUMNS; c++)
            if(releases[r].values[c] & (KBD_FILE_DEAD | KBD_FILE_STRING)) return false;
    }

    const uint32_t *starts = string_starts_of(layout);

    for(unsigned i = 0; i < strings; i++)
        if(starts[i] > starts[i + 1]) return false;

    return starts[strings] <= extension_of(layout)->string_chars;
}

kbd_file_status kbd_file_find(const void *file, size_t size, const char *name, uint16_t id,
                              const kbd_file_layout **layout)
{
    static const char magic[] = KBD_FILE_MAGIC;
    const uint8_t    *data    = file;

    if(!data || size < HEADER_SIZE || base_memcmp(data, magic, 8) || read16(data + 8) != KBD_FILE_VERSION ||
       read32(data + 12) > size)
        return KBD_FILE_BAD;

    unsigned count = read16(data + 10);

    if(HEADER_SIZE + (size_t)count * sizeof(kbd_file_name) > size) return KBD_FILE_BAD;

    // The name in the file's form: upper case, eight bytes, zero after a shorter one.
    char wanted[8] = {0};

    for(unsigned i = 0; i < 8 && name[i]; i++) wanted[i] = (char)base_toupper((unsigned char)name[i]);

    if(base_strlen(name) > 8) return KBD_FILE_NO_LAYOUT;

    bool seen = false;

    for(unsigned i = 0; i < count; i++)
    {
        const uint8_t *entry = data + HEADER_SIZE + i * sizeof(kbd_file_name);

        if(base_memcmp(entry, wanted, 8)) continue;

        seen = true;

        if(read16(entry + 8) != id) continue;

        uint32_t offset = read32(entry + 12);

        if(offset >= size || !kbd_file_check(data + offset, size - offset)) return KBD_FILE_BAD;

        *layout = (const kbd_file_layout *)(data + offset);

        return KBD_FILE_OK;
    }

    return seen ? KBD_FILE_NO_ID : KBD_FILE_NO_LAYOUT;
}

static bool listed(const uint16_t *codepages, uint16_t codepage)
{
    for(unsigned i = 0; i < KBD_FILE_CODEPAGES && codepages[i]; i++)
        if(codepages[i] == codepage) return true;

    return false;
}

bool kbd_file_has_codepage(const kbd_file_layout *layout, uint16_t codepage)
{ return listed(layout->codepages, codepage); }

unsigned kbd_file_layers(const kbd_file_layout *layout, uint16_t codepage)
{
    // The layers after the first are other alphabets, which only the code pages that have them can type.
    unsigned count = 1;

    while(count < layout->layers && listed(layers_of(layout)[count].codepages, codepage)) count++;

    return count;
}

/** A Unicode character in the code page, or 0 when it lacks it. */
static uint8_t to_byte(const nls_codepage *codepage, uint32_t character)
{
    uint8_t byte;

    if(!character || character > 0xFFFF) return 0;

    return nls_unicode_to_byte(codepage, character, &byte) ? byte : 0;
}

/**
 * The byte of the characters at the start of a string: a control character, the byte of a letter and the combining
 * marks after it that one byte stands for (D059), or the byte of a character; 0 when the code page lacks it.
 * @return The characters it took, at least 1.
 */
static size_t string_byte(const nls_codepage *codepage, const uint32_t *chars, size_t count, uint8_t *byte)
{
    uint32_t characters[NLS_SEQUENCE_MAX];
    size_t   n = 0;

    if(chars[0] < 0x20)
    {
        *byte = (uint8_t)chars[0];
        return 1;
    }

    while(n < count && n < NLS_SEQUENCE_MAX && (!n || nls_is_combining(chars[n])))
    {
        characters[n] = chars[n];
        n++;
    }

    size_t taken = nls_characters_to_byte(codepage, characters, n, byte);

    if(taken) return taken;

    *byte = 0;
    return 1;
}

/** The byte of a dead key's result: a character, or a string that one byte of the code page stands for; or 0. */
static uint8_t result_byte(const kbd_file_layout *layout, const nls_codepage *codepage, uint32_t result)
{
    if(!(result & KBD_FILE_STRING)) return to_byte(codepage, result);

    const kbd_file_extension *extension = extension_of(layout);
    uint32_t                  index     = result & ~KBD_FILE_STRING;

    if(!(layout->flags & KBD_FILE_EXTENDED) || index >= extension->string_count) return 0;

    const uint32_t *starts = string_starts_of(layout);
    uint8_t         byte   = 0;
    size_t          count  = starts[index + 1] - starts[index];

    return count && string_byte(codepage, string_chars_of(layout) + starts[index], count, &byte) == count ? byte : 0;
}

/** A key's character or plane value for the code page. */
static uint16_t build_value(const kbd_layout *out, const nls_codepage *codepage, uint32_t value, bool plane)
{
    if(value & KBD_FILE_DEAD)
    {
        unsigned d = value & ~KBD_FILE_DEAD;

        // A dead key the code page can do nothing with gives nothing.
        if(out->dead[d].character || out->dead[d].count) return (uint16_t)(KBD_DEAD_KEY + d);

        return plane ? KBD_COMMAND_NOTHING : 0;
    }

    if(value & KBD_FILE_STRING) return (uint16_t)(KBD_STRING + (value & ~KBD_FILE_STRING));

    if(value & KBD_FILE_COMMAND)
    {
        uint32_t command = value & ~KBD_FILE_COMMAND;

        if(!plane) return 0;
        if(command == 161) return out->decimal ? out->decimal : '.';

        return command <= 0xFF ? (uint16_t)(KBD_COMMAND + command) : KBD_COMMAND_DEFAULT;
    }

    if(value < 0x20) return (uint16_t)value;

    uint8_t byte = to_byte(codepage, value);

    return byte ? byte : plane ? KBD_COMMAND_NOTHING : 0;
}

/** The decimal character, planes and strings of an extended layout. */
static void build_extension(const kbd_file_layout *layout, unsigned layer, const nls_codepage *codepage,
                            kbd_layout *out)
{
    const kbd_file_extension *extension = extension_of(layout);
    const kbd_file_plane     *planes    = planes_of(layout);
    const uint32_t           *values    = plane_values_of(layout);
    const uint32_t           *starts    = string_starts_of(layout);
    const uint32_t           *chars     = string_chars_of(layout);

    out->decimal = extension->decimal ? to_byte(codepage, extension->decimal) : 0;

    // Strings keep the characters the code page has, as many as fit.
    unsigned length = 0;

    out->string_count = extension->string_count;

    for(unsigned i = 0; i < extension->string_count; i++)
    {
        out->string_first[i] = (uint16_t)length;

        for(uint32_t c = starts[i]; c < starts[i + 1];)
        {
            uint8_t byte  = 0;
            size_t  taken = string_byte(codepage, chars + c, starts[i + 1] - c, &byte);

            if(byte && length < KBD_STRING_CHARS_MAX) out->string_chars[length++] = byte;

            c += (uint32_t)taken;
        }
    }

    out->string_first[extension->string_count] = (uint16_t)length;
    out->plane_count                           = (uint8_t)extension->plane_count;

    for(unsigned p = 0; p < extension->plane_count; p++)
    {
        out->planes[p].required       = planes[p].required;
        out->planes[p].forbidden      = planes[p].forbidden;
        out->planes[p].user_required  = planes[p].user_required;
        out->planes[p].user_forbidden = planes[p].user_forbidden;
    }

    size_t          first    = (size_t)layer * KBD_LAYOUT_KEYS * extension->plane_count;
    const uint32_t *of_layer = values + first;
    const uint8_t  *scans    = plane_scans_of(layout) + first;

    for(unsigned k = 0; k < KBD_LAYOUT_KEYS; k++)
        for(unsigned p = 0; p < extension->plane_count; p++)
        {
            out->plane_chars[k][p] = build_value(out, codepage, of_layer[k * extension->plane_count + p], true);
            out->plane_scans[k][p] = scans[k * extension->plane_count + p];
        }

    // What keys do when they are released, in this layer.
    const kbd_file_release *releases = releases_of(layout);

    for(unsigned r = 0; r < extension->release_count && out->release_count < KBD_RELEASES_MAX; r++)
    {
        if(releases[r].layer != layer) continue;

        kbd_release *release = &out->releases[out->release_count++];

        release->key = releases[r].key;

        for(unsigned c = 0; c < KBD_FILE_COLUMNS; c++)
        {
            uint32_t value = releases[r].values[c];

            release->scans[c] = releases[r].scans[c];

            release->values[c] = build_value(out, codepage, value, true);
        }
    }
}

/** A byte, or the byte it trades places with. */
static uint8_t swapped(uint8_t byte, uint8_t a, uint8_t b) { return byte == a ? b : byte == b ? a : byte; }

/** A key's value: a byte trades places with the other, while dead keys, strings and commands stay. */
static uint16_t swapped_value(uint16_t value, uint8_t a, uint8_t b)
{ return value < 0x100 ? swapped((uint8_t)value, a, b) : value; }

/**
 * A FreeDOS layout made for a code page whose font has an ASCII glyph at another byte types the bytes of the font's
 * order: AZ types 49h with Shift and the I key for the dotted capital I that 60258's font draws there. As DOS64 keeps
 * 49h ASCII and swaps the glyphs (nls_codepage_moved_ascii), the layout's two bytes are swapped as well (D059).
 */
static void swap_moved_ascii(const kbd_file_layout *layout, const nls_codepage *codepage, kbd_layout *out)
{
    uint8_t a, b;

    if(!nls_codepage_moved_ascii(codepage->number, &a, &b) || !kbd_file_has_codepage(layout, codepage->number)) return;

    for(unsigned k = 0; k < KBD_LAYOUT_KEYS; k++)
    {
        kbd_key_chars *key = &out->keys[k];

        key->normal       = swapped_value(key->normal, a, b);
        key->shifted      = swapped_value(key->shifted, a, b);
        key->alt_gr       = swapped_value(key->alt_gr, a, b);
        key->shift_alt_gr = swapped_value(key->shift_alt_gr, a, b);

        for(unsigned p = 0; p < KBD_PLANES_MAX; p++)
            out->plane_chars[k][p] = swapped_value(out->plane_chars[k][p], a, b);
    }

    for(unsigned d = 0; d < out->dead_count && d < KBD_DEAD_MAX; d++)
        out->dead[d].character = swapped(out->dead[d].character, a, b);

    for(unsigned p = 0; p < out->pair_count; p++)
    {
        out->pairs[p].base   = swapped(out->pairs[p].base, a, b);
        out->pairs[p].result = swapped(out->pairs[p].result, a, b);
    }

    for(unsigned r = 0; r < out->release_count; r++)
        for(unsigned c = 0; c < 2 + KBD_PLANES_MAX; c++)
            out->releases[r].values[c] = swapped_value(out->releases[r].values[c], a, b);

    for(unsigned i = 0; i < out->string_first[out->string_count]; i++)
        out->string_chars[i] = swapped(out->string_chars[i], a, b);

    out->decimal = swapped(out->decimal, a, b);
}

void kbd_file_build(const kbd_file_layout *layout, unsigned layer, const nls_codepage *codepage, kbd_layout *out)
{
    const kbd_file_layer *from = &layers_of(layout)[layer < layout->layers ? layer : 0];
    const kbd_file_dead  *dead = dead_of(layout);
    const kbd_file_pair  *pair = pairs_of(layout);

    base_memset(out, 0, sizeof(*out));
    base_memcpy(out->name, layout->name, sizeof(layout->name));
    out->has_alt_gr = layout->flags & KBD_FILE_ALT_GR;

    // Dead keys keep their numbers; their combinations are those the code page has both characters of. When a letter
    // is listed more than once, the first the code page can show is taken.
    out->dead_count = layout->dead_count;

    for(unsigned d = 0; d < layout->dead_count; d++)
    {
        kbd_dead *built = &out->dead[d];

        built->character = to_byte(codepage, dead[d].character);
        built->first     = out->pair_count;

        for(unsigned p = dead[d].first; p < (unsigned)dead[d].first + dead[d].count; p++)
        {
            uint8_t base = to_byte(codepage, pair[p].base), result = result_byte(layout, codepage, pair[p].result);

            if(!base || !result || out->pair_count >= KBD_PAIRS_MAX) continue;

            bool taken = false;

            for(unsigned q = built->first; q < out->pair_count; q++) taken |= out->pairs[q].base == base;

            if(taken) continue;

            out->pairs[out->pair_count].base   = base;
            out->pairs[out->pair_count].result = result;
            out->pair_count++;
            built->count++;
        }
    }

    for(unsigned k = 0; k < KBD_LAYOUT_KEYS; k++)
    {
        const kbd_file_key *key = &from->keys[k];
        uint16_t            chars[4];

        for(unsigned c = 0; c < 4; c++) chars[c] = build_value(out, codepage, key->chars[c], false);

        out->keys[k].normal       = chars[0];
        out->keys[k].shifted      = chars[1];
        out->keys[k].alt_gr       = chars[2];
        out->keys[k].shift_alt_gr = chars[3];
        out->keys[k].scan         = key->scan;
        out->keys[k].flags        = key->flags;

        // A character 0 with a scan code gives the scan code alone; a character the code page lacks gives nothing.
        for(unsigned c = 0; c < 4; c++) out->keys[k].scans[c] = key->chars[c] && !chars[c] ? 0 : key->scans[c];
    }

    if(layout->flags & KBD_FILE_EXTENDED) build_extension(layout, layer < layout->layers ? layer : 0, codepage, out);

    swap_moved_ascii(layout, codepage, out);
}
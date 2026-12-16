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
_Static_assert(sizeof(kbd_file_key) == 20, "kbd_file_key is 20 bytes in the file");
_Static_assert(sizeof(kbd_file_layout) == 56, "kbd_file_layout is 56 bytes in the file");

#define HEADER_SIZE 16

static uint16_t read16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t read32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static const kbd_file_layer *layers_of(const kbd_file_layout *layout) { return (const kbd_file_layer *)(layout + 1); }

static const kbd_file_dead *dead_of(const kbd_file_layout *layout)
{ return (const kbd_file_dead *)(layers_of(layout) + layout->layers); }

static const kbd_file_pair *pairs_of(const kbd_file_layout *layout)
{ return (const kbd_file_pair *)(dead_of(layout) + layout->dead_count); }

bool kbd_file_check(const void *record, size_t size)
{
    const kbd_file_layout *layout = record;

    if(!record || ((uintptr_t)record & 3) || size < sizeof(kbd_file_layout)) return false;

    if(layout->layers < 1 || layout->layers > KBD_FILE_LAYERS || layout->dead_count > KBD_DEAD_MAX ||
       layout->pair_count > KBD_PAIRS_MAX)
        return false;

    size_t needed = sizeof(kbd_file_layout) + layout->layers * sizeof(kbd_file_layer) +
                    layout->dead_count * sizeof(kbd_file_dead) + layout->pair_count * sizeof(kbd_file_pair);

    if(layout->size != needed || size < needed) return false;

    const kbd_file_dead *dead = dead_of(layout);

    for(unsigned i = 0; i < layout->dead_count; i++)
        if((uint32_t)dead[i].first + dead[i].count > layout->pair_count) return false;

    for(unsigned l = 0; l < layout->layers; l++)
        for(unsigned k = 0; k < KBD_LAYOUT_KEYS; k++)
            for(unsigned c = 0; c < 4; c++)
            {
                uint32_t value = layers_of(layout)[l].keys[k].chars[c];

                if((value & KBD_FILE_DEAD) && (value & ~KBD_FILE_DEAD) >= layout->dead_count) return false;
            }

    return true;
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
    // The second layer is another alphabet, which only the code pages that have it can type.
    return layout->layers > 1 && listed(layers_of(layout)[1].codepages, codepage) ? 2 : 1;
}

/** A Unicode character in the code page, or 0 when it lacks it. */
static uint8_t to_byte(const nls_codepage *codepage, uint32_t character)
{
    uint8_t byte;

    if(!character || character > 0xFFFF) return 0;

    return nls_unicode_to_byte(codepage, character, &byte) ? byte : 0;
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
            uint8_t base = to_byte(codepage, pair[p].base), result = to_byte(codepage, pair[p].result);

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

        for(unsigned c = 0; c < 4; c++)
        {
            uint32_t value = key->chars[c];

            if(value & KBD_FILE_DEAD)
            {
                unsigned d = value & ~KBD_FILE_DEAD;

                // A dead key the code page can do nothing with gives nothing.
                chars[c] = out->dead[d].character || out->dead[d].count ? (uint16_t)(KBD_DEAD_KEY + d) : 0;
            }
            else
                chars[c] = value < 0x20 ? (uint16_t)value : to_byte(codepage, value);
        }

        out->keys[k].normal       = chars[0];
        out->keys[k].shifted      = chars[1];
        out->keys[k].alt_gr       = chars[2];
        out->keys[k].shift_alt_gr = chars[3];
        out->keys[k].scan         = key->scan;
        out->keys[k].flags        = key->flags;
    }
}
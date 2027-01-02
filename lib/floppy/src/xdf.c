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
 * @file xdf.c
 * @brief IBM's eXtended Density Format: where each logical sector of an XDF disk is, and how its tracks are formatted.
 *
 * The tables are those PC-DOS 7's XDF.COM and XDFCOPY 1.7d hold, read from the programs (D226); the 3.68 MB format's
 * are those of OS/2 Warp's XDFCOPY 1.4 and XDFLOPPY.FLT, the two that agree with what they format (D596).
 */

#include <floppy/floppy.h>
#include <floppy/xdf.h>

#define FAT2_STANDARD 8  ///< Logical sectors of the second FAT that an image file fills with the standard sectors.
#define NONE_STANDARD 4  ///< The standard sector an image file holds in the place of the first with no sector.
#define NO_SECTOR     0xFF
#define FAT_COPY      0x40  ///< In a cylinder 0 entry: the second FAT, read from the first.
#define OTHER_HEAD    0x80

/** Cylinder 0 from a logical sector on: the first sector's number in the low 6 bits, the head in bit 7. */
typedef struct
{
    uint8_t first;
    uint8_t code;  ///< NO_SECTOR for none.
} cylinder0_run;

/** A big sector's place on a track past cylinder 0: the 128-byte slot whose ID names it. */
typedef struct
{
    uint8_t slot;
    uint8_t size_code;
} slot_place;

typedef struct
{
    xdf_format public;
    /// A logical track past cylinder 0: entries for logical head 0 and 1 in turn, each a size code with the physical
    /// head in bit 7, then 0.
    uint8_t       track[2 * XDF_BIG_SIZES + 1];
    /// Cylinder 0's logical sectors, ending with a run whose first is the cylinder's end.
    cylinder0_run cylinder0[8];
    /// Cylinder 0's sector numbers on each head, in the order they pass under it.
    uint8_t       ids0[2][38];
    /// The tracks past cylinder 0, which take them in turn by cylinder * 2 + head.
    slot_place    groups[10][XDF_BIG_SIZES];
} layout;

static const layout layouts[] = {
    {
     .public    = {"1.52M 5.25\"", 19, 9, 15, 44, 0x29, 0x3C, 8, 3, FLOPPY_RATE_500K},
     .track     = {0x03, 0x02, 0x06, 0x86, 0x82, 0x83},
     .cylinder0 = {{0x00, 0x01}, {0x08, 0x81}, {0x0A, 0x42}, {0x11, 0xC1}, {0x13, 0x83}, {0x21, NO_SECTOR}, {38, 0}},
     .ids0      = {{0x01, 0x02, 0x81, 0x88, 0x82, 0x03, 0x83, 0x04, 0x84, 0x05, 0x85, 0x06, 0x86, 0x07, 0x87, 0x08},
     {0x8D, 0x85, 0x8E, 0x86, 0x8F, 0x87, 0x90, 0x88, 0x81, 0x89, 0x82, 0x8A, 0x83, 0x8B, 0x84, 0x8C}},
     .groups    = {{{0x02, 3}, {0x07, 2}, {0x0A, 6}},
     {{0x03, 2}, {0x06, 3}, {0x0B, 6}},
     {{0x0B, 3}, {0x10, 2}, {0x13, 6}},
     {{0x0C, 2}, {0x0F, 3}, {0x14, 6}},
     {{0x14, 3}, {0x19, 2}, {0x1C, 6}},
     {{0x15, 2}, {0x18, 3}, {0x1D, 6}},
     {{0x1D, 3}, {0x22, 2}, {0x25, 6}},
     {{0x1E, 2}, {0x21, 3}, {0x26, 6}}},
     },
    {
     .public    = {"1.86M 3.5\"", 23, 11, 18, 39, 0x7A, 0x3C, 2, 4, FLOPPY_RATE_500K},
     .track     = {0x03, 0x82, 0x04, 0x06, 0x86, 0x84, 0x02, 0x83},
     .cylinder0 = {{0x00, 0x01},
     {0x0B, 0x81},
     {0x0C, 0x42},
     {0x16, 0xC1},
     {0x17, 0x82},
     {0x25, NO_SECTOR},
     {0x2A, 0x90},
     {46, 0}},
     .ids0 = {{0x01, 0x8A, 0x81, 0x8B, 0x82, 0x02, 0x83, 0x03, 0x84, 0x04, 0x85, 0x05, 0x86, 0x06, 0x87, 0x07, 0x88,
     0x08, 0x89},
     {0x90, 0x87, 0x91, 0x88, 0x92, 0x89, 0x93, 0x8A, 0x81, 0x8B, 0x82, 0x8C, 0x83, 0x8D, 0x84, 0x8E, 0x85,
     0x8F, 0x86}},
     .groups = {{{0x02, 3}, {0x06, 2}, {0x08, 4}, {0x0F, 6}}, {{0x04, 4}, {0x0B, 2}, {0x0D, 3}, {0x11, 6}}},
     },
    {
     // Each head holds a whole logical track, as sectors of 1, 2, 4 and 16 KB. Cylinder 0 has 37 sectors a head: the
     // root directory ends on head 1's 88h, clusters 2 to 5 have no sector, and the rest goes from 89h to A5h.
     .public    = {"3.68M 3.5\"", 46, 22, 36, 117, 0x13, 0x3C, 10, 4, FLOPPY_RATE_1M_SHORT},
     .track     = {0x03, 0x83, 0x04, 0x84, 0x05, 0x85, 0x07, 0x87},
     .cylinder0 = {{0x00, 0x01}, {0x17, 0x42}, {0x2D, 0x18}, {0x33, 0x81}, {0x3B, NO_SECTOR}, {0x3F, 0x89}, {92, 0}},
     .ids0      = {{0x02, 0x8C, 0x03, 0x8D, 0x04, 0x8E, 0x05, 0x8F, 0x06, 0x90, 0x07, 0x91, 0x08,
     0x92, 0x01, 0x93, 0x81, 0x94, 0x82, 0x95, 0x83, 0x96, 0x84, 0x97, 0x85, 0x98,
     0x86, 0x99, 0x87, 0x9A, 0x88, 0x9B, 0x89, 0x9C, 0x8A, 0x9D, 0x8B},
     {0x93, 0x81, 0x94, 0x82, 0x95, 0x83, 0x96, 0x84, 0x97, 0x85, 0x98, 0x86, 0x99,
     0x87, 0x9A, 0x88, 0x9B, 0x89, 0x9C, 0x8A, 0x9D, 0x8B, 0x9E, 0x8C, 0x9F, 0x8D,
     0xA0, 0x8E, 0xA1, 0x8F, 0xA2, 0x90, 0xA3, 0x91, 0xA4, 0x92, 0xA5}},
     .groups    = {{{0x00, 3}, {0x06, 4}, {0x11, 5}, {0x26, 7}},
     {{0x0B, 3}, {0x11, 4}, {0x1C, 5}, {0x31, 7}},
     {{0x16, 3}, {0x1C, 4}, {0x27, 5}, {0x3C, 7}},
     {{0x21, 3}, {0x27, 4}, {0x32, 5}, {0x47, 7}},
     {{0x2C, 3}, {0x32, 4}, {0x3D, 5}, {0x52, 7}},
     {{0x37, 7}, {0x11, 3}, {0x17, 4}, {0x22, 5}},
     {{0x42, 7}, {0x1C, 3}, {0x22, 4}, {0x2D, 5}},
     {{0x4D, 7}, {0x27, 3}, {0x2D, 4}, {0x38, 5}},
     {{0x58, 7}, {0x32, 3}, {0x38, 4}, {0x43, 5}},
     {{0x63, 7}, {0x3D, 3}, {0x43, 4}, {0x4E, 5}}},
     },
};

#define LAYOUTS (sizeof(layouts) / sizeof(layouts[0]))

static const layout *layout_of(const xdf_format *format) { return (const layout *)format; }

const xdf_format *xdf_format_at(size_t index) { return index < LAYOUTS ? &layouts[index].public : NULL; }

static uint16_t word(const uint8_t *at) { return (uint16_t)(at[0] | at[1] << 8); }

const xdf_format *xdf_format_of(const uint8_t boot[512])
{
    for(size_t i = 0; i < LAYOUTS; i++)
    {
        const xdf_format *f = &layouts[i].public;

        if(word(boot + 11) == 512 && word(boot + 24) == f->sectors && word(boot + 26) == XDF_HEADS &&
           word(boot + 22) == f->fat_sectors && word(boot + 19) == xdf_total(f))
            return f;
    }

    return NULL;
}

uint32_t xdf_total(const xdf_format *format) { return (uint32_t)XDF_CYLINDERS * XDF_HEADS * format->sectors; }

static uint16_t sectors_of(uint8_t size_code) { return (uint16_t)((128u << size_code) / 512); }

/** Where a logical sector of cylinder 0 is. */
static void locate0(const layout *l, uint8_t position, bool image, xdf_place *place)
{
    const cylinder0_run *run = l->cylinder0;

    while(run[1].first <= position) run++;

    place->cylinder  = 0;
    place->size_code = 2;
    place->offset    = 0;

    if(run->code == NO_SECTOR)
    {
        uint8_t k = (uint8_t)(position - run->first);

        // An image file holds the standard sectors from 4 on there: the little volume's root directory and clusters.
        place->kind = image ? XDF_COPY : XDF_NONE;
        place->head = 0;
        place->id   = (uint8_t)(NONE_STANDARD + k);
        return;
    }

    place->kind = run->code & FAT_COPY ? XDF_COPY : XDF_SECTOR;
    place->head = run->code >> 7;
    place->id   = (uint8_t)(0x80 | (position - run->first + (run->code & 0x3F)));

    // An image file holds the standard sectors in the place of the second FAT's first ones.
    uint8_t fat2 = (uint8_t)(1 + l->public.fat_sectors);

    if(image && position >= fat2 && position < fat2 + FAT2_STANDARD)
    {
        place->kind = XDF_SECTOR;
        place->head = 0;
        place->id   = (uint8_t)(position - fat2 + 1);
    }
}

bool xdf_locate(const xdf_format *format, uint32_t lba, bool image, xdf_place *place)
{
    const layout *l     = layout_of(format);
    uint32_t      track = 2u * format->sectors;

    if(lba >= xdf_total(format)) return false;

    uint8_t cylinder = (uint8_t)(lba / track), position = (uint8_t)(lba % track);

    if(cylinder == 0)
    {
        locate0(l, position, image, place);
        return true;
    }

    // Logical head 0's sectors are the list's even entries, head 1's its odd ones.
    uint8_t logical_head = position / format->sectors;
    uint8_t first        = (uint8_t)(logical_head * format->sectors);

    for(size_t i = logical_head; l->track[i]; i += 2)
    {
        uint8_t  size  = l->track[i] & 0x7F;
        uint16_t count = sectors_of(size);

        if(position < first + count)
        {
            *place = (xdf_place){XDF_SECTOR,
                                 cylinder,
                                 (uint8_t)(l->track[i] >> 7),
                                 (uint8_t)(0x80 | size),
                                 size,
                                 (uint16_t)((position - first) * 512)};
            return true;
        }

        first = (uint8_t)(first + count);
    }

    return false;
}

size_t xdf_track_sectors(const xdf_format *format, uint8_t cylinder, uint8_t head, xdf_sector *sectors, size_t max)
{
    const layout *l     = layout_of(format);
    size_t        count = 0;

    if(cylinder == 0)
    {
        // The standard sectors, then those from 81h on.
        uint8_t main = (uint8_t)(format->drive_sectors + 1 - (head ? 0 : FAT2_STANDARD));

        if(!head)
            for(uint8_t id = 1; id <= FAT2_STANDARD && count < max; id++) sectors[count++] = (xdf_sector){id, 2};

        for(uint8_t i = 0; i < main && count < max; i++) sectors[count++] = (xdf_sector){(uint8_t)(0x81 + i), 2};

        return count;
    }

    for(size_t i = 0; l->track[i] && count < max; i++)
        if((l->track[i] >> 7) == head)
            sectors[count++] = (xdf_sector){(uint8_t)(0x80 | (l->track[i] & 0x7F)), (uint8_t)(l->track[i] & 0x7F)};

    return count;
}

size_t xdf_format_track(const xdf_format *format, uint8_t cylinder, uint8_t head, uint8_t *ids,
                        xdf_track_format *command)
{
    const layout *l = layout_of(format);

    if(cylinder == 0)
    {
        uint8_t count = (uint8_t)(format->drive_sectors + 1);

        for(uint8_t i = 0; i < count; i++)
        {
            ids[i * 4]     = 0;
            ids[i * 4 + 1] = head;
            ids[i * 4 + 2] = l->ids0[head][i];
            ids[i * 4 + 3] = 2;
        }

        *command = (xdf_track_format){2, count, format->gap_cylinder0, XDF_FILL};
        return count;
    }

    // Small sectors numbered 0, then the big sectors' IDs over those where they start.
    for(uint8_t i = 0; i < format->slots; i++)
    {
        ids[i * 4]     = cylinder;
        ids[i * 4 + 1] = head;
        ids[i * 4 + 2] = 0;
        ids[i * 4 + 3] = 0;
    }

    const slot_place *group = l->groups[(cylinder * 2 + head) % format->groups];

    for(uint8_t i = 0; i < format->sectors_per_head; i++)
    {
        ids[group[i].slot * 4 + 2] = (uint8_t)(0x80 | group[i].size_code);
        ids[group[i].slot * 4 + 3] = group[i].size_code;
    }

    *command = (xdf_track_format){0, format->slots, format->gap, XDF_FILL};
    return format->slots;
}
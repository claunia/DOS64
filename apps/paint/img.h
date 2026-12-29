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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file img.h
 * @brief The .IMG picture format of GEM Paint 2.01, read and written byte-compatible with it.
 *
 * The format was reverse-engineered from GEM Paint 2.01's own sample pictures, checked against the
 * format documentation at https://www.seasip.info/Gem/ff_img.html, and validated against what the
 * original reads and renders (D465): a header of eight big-endian 16-bit words — the version (1), the
 * header's size in words (8; 9 marks Ventura's variant), the plane count (1 mono, 4 colour), the
 * pattern size (2), the pixel's width and height in tenths of a millimetre (aspect only) and the
 * picture's width and height in pixels — followed by the picture's lines, each line holding one row per
 * plane, interleaved. A row is a sequence of records that must fill exactly ceil(width/8) bytes: a byte
 * 0x01-0x7F is a run of that many 0x00 bytes, 0x81-0xFF a run of (byte & 0x7F) 0xFF bytes, 0x80 a
 * literal (the next byte counts the bytes that follow), 0x00 a pattern (the next byte counts how many
 * times the pattern_size bytes after it repeat) and 0x00 0x00 0xFF a scanline run (the next byte counts
 * how many times the whole line that follows is emitted, that many times in total). In a mono picture a
 * set bit is black ink; in a four-plane picture the planes are red, green, blue and intensity, plane p
 * giving bit p of the GEM VDI colour index.
 *
 * The same file also holds the Windows bitmap (.BMP) codec (D484): uncompressed 1, 4, 8, 24 and 32
 * bits per pixel read, 24-bit written, every colour mapped to the nearest of the picture's sixteen
 * inks, so Paint opens and saves the format Windows uses besides GEM Paint's own.
 *
 * This file is pure logic: no Sapphire calls, so the host's unit tests exercise it directly.
 */

#ifndef PAINT_IMG_H
#define PAINT_IMG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A picture: one byte per pixel, a GEM VDI colour index (0-15). Mono pictures use 0 (white) and
     *  15 (black). */
    typedef struct
    {
        int      width, height;
        int      planes;      /* 1 or 4, as the file has them */
        int      pixel_w, pixel_h; /* the pixel's size in tenths of a millimetre, aspect only, kept on save */
        uint8_t *pixels;      /* width * height bytes, row by row */
    } pt_image;

    /** Decodes a .IMG file's bytes into @p out, which comes with pixels malloc'd (pt_img_free()
     *  releases them). Returns 0 on success, -1 on any format error. */
    int pt_img_decode(const uint8_t *data, size_t size, pt_image *out);

    /** Encodes @p img as a .IMG file's bytes, malloc'd into @p out with its size in @p out_size.
     *  Returns 0 on success, -1 on error. The writer emits runs and literals only, which every
     *  reader of the format understands. */
    int pt_img_encode(const pt_image *img, uint8_t **out, size_t *out_size);

    /** One RGB colour of the sixteen a picture's indices mean, for the Windows bitmap mapping:
     *  red, green and blue of the GEM VDI colour index. */
    typedef uint8_t pt_rgb[3];

    /** Decodes a Windows bitmap (.BMP) file's bytes into @p out, which comes with pixels malloc'd
     *  (pt_img_free() releases them). Uncompressed 1, 4, 8, 24 and 32 bits per pixel are read,
     *  bottom-up and top-down, and every pixel's colour is mapped to the nearest of the sixteen
     *  @p palette colours, so any bitmap opens as the picture's own sixteen inks. Returns 0 on
     *  success, -1 on any format error. */
    int pt_bmp_decode(const uint8_t *data, size_t size, pt_image *out, const pt_rgb palette[16]);

    /** Encodes @p img as a 24-bit uncompressed Windows bitmap, bottom-up, each pixel written as its
     *  @p palette colour, malloc'd into @p out with its size in @p out_size. Returns 0 on success,
     *  -1 on error. */
    int pt_bmp_encode(const pt_image *img, uint8_t **out, size_t *out_size, const pt_rgb palette[16]);

    /** Releases a picture's pixels. */
    void pt_img_free(pt_image *img);

#ifdef __cplusplus
}
#endif

#endif
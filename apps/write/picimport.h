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
 * @file picimport.h
 * @brief WRITE.APP's picture loader: the image files Insert Graphics... accepts, flattened to the
 *  document's 1-bit picture rows (D515).
 *
 * GEM Write's own world is monochrome and Sapphire's bitmap drawing is 1-bit, so every source is
 *  flattened to ink and paper at import: a GEM Paint .IMG (mono or four-plane), a Windows .BMP, or
 *  a GEM Paint .GEM bitmap wrapper, whose pixels live in the sibling .IMG it names. A vector .GEM
 *  (GEM Draw's own) is not a bitmap and is refused. The codecs are PAINT's, compiled into this
 *  program from apps/paint/img.c; this file is pure logic, no Sapphire calls, so the host's unit
 *  tests exercise it directly.
 */

#ifndef WRITE_PICIMPORT_H
#define WRITE_PICIMPORT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A picture loaded from a file, ready for wt_doc_picture_add(): 1-bit rows, ceil(width/8)
     *  bytes a row, a set bit ink. */
    typedef struct
    {
        int      width, height;
        char     name[64]; /* the source file's own name */
        uint8_t *rows;     /* ceil(width/8) * height bytes, malloc'd */
    } wt_pic_image;

    /** Loads a picture file into @p out, which comes with rows malloc'd (wt_pic_free() releases
     *  them). The extension decides the reader, case-insensitively: .IMG, .BMP or .GEM (a GEM
     *  Paint bitmap wrapper; the sibling .IMG it names carries the pixels). Returns 0 on success,
     *  -1 when the file cannot be read or is not a supported picture. */
    int wt_pic_load(const char *path, wt_pic_image *out);

    /** Releases a loaded picture's rows. */
    void wt_pic_free(wt_pic_image *img);

#ifdef __cplusplus
}
#endif

#endif
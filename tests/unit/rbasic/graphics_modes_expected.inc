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
 * @file graphics_modes_expected.inc
 * @brief What QBasic 1.1 drew for qbasic/MODES.BAS: each mode's scene hashes and GET's arrays.
 *
 * Each hash is FNV-1a over the rows a QBasic program in qbasic/ wrote for a scene, run on QBasic 1.1, in the text
 * Dump::Text() writes (graphics_scene.h): "R x1 y1 x2 y2", then a line of runs, colour and count, for each row.
 */

    {1,
     0x8e8ec62c1dc22d66ull, 0xda625f775781a17aull, 0xfa714cb05089b3feull, 0xcb56282f375dc07dull,
     0x4f50e3469aa58ae1ull, 0x615fe741a477fb53ull, 0xffd0b39e6e44e36dull,
     " E 3 B46D D8B6 6CDB 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 12 2 B46D B600 D8 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 2 1 40 0 0 0 0 0 0"},
    {2,
     0x733e799187fd6398ull, 0x335d50a9f657897eull, 0x1cdc0e3a45fd6aa5ull, 0x69a6cbd9b727b8c4ull,
     0x1d4932c96ed4dba3ull, 0xf2e9d55fa139d2c9ull, 0x510e4878c0acdbacull,
     " 7 3 FEFE FE 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 FE FE 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 80 0 0 0 0 0 0"},
    {7,
     0xcc80257134832e63ull, 0x9c9e4612899e7bd0ull, 0xaff2251a7a2c3abfull, 0xa4fb3ad6517a7b9eull,
     0xd6014d05266f759aull, 0x7682fb41272ff6f5ull, 0x0f2630ce544768d1ull,
     " 7 3 66AA 1E 3254 FE0E B2D4 808E 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 AA 66 1E 0 54 32 E FE 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 8000 8000 0 0 0 0 0"},
    {8,
     0xcc80257134832e63ull, 0x9c9e4612899e7bd0ull, 0x867601f827ce41a5ull, 0x4e320f0cb3cc4f48ull,
     0xd306308c83880bb8ull, 0x7682fb41272ff6f5ull, 0x209efd5adbc1d05bull,
     " 7 3 66AA 1E 3254 FE0E B2D4 808E 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 AA 66 1E 0 54 32 E FE 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 8000 8000 0 0 0 0 0"},
    {9,
     0xcc80257134832e63ull, 0x9c9e4612899e7bd0ull, 0xf2aa5cd21cfc16b5ull, 0x40afa09b9147ea98ull,
     0x93cebaf6b9a2c96eull, 0x7682fb41272ff6f5ull, 0x7016701a1b691629ull,
     " 7 3 66AA 1E 3254 FE0E B2D4 808E 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 AA 66 1E 0 54 32 E FE 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 8000 8000 0 0 0 0 0"},
    {10,
     0x8e8ec62c1dc22d66ull, 0xda625f775781a17aull, 0x204e66d81ad46fb2ull, 0xb248126c7a1b0719ull,
     0x0ad255dec0013da9ull, 0x615fe741a477fb53ull, 0xc6b12c5cbeeff9dcull,
     " 7 3 6CB6 DA6C B6DA 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 B6 6C 6C DA 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 80 0 0 0 0 0 0"},
    {11,
     0x733e799187fd6398ull, 0x335d50a9f657897eull, 0x8c0f539960b38c81ull, 0xf5bf700c03c660e1ull,
     0xf89e2f059ae84c00ull, 0xf2e9d55fa139d2c9ull, 0x2e8e5f335879d86aull,
     " 7 3 FEFE FE 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 FE FE 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 80 0 0 0 0 0 0"},
    {12,
     0xcc80257134832e63ull, 0x9c9e4612899e7bd0ull, 0xa5b14a8383f000b6ull, 0xfae1eb78ec7e5d86ull,
     0xe25acc2b63a993c8ull, 0x7682fb41272ff6f5ull, 0x2c47e2635a80ef74ull,
     " 7 3 66AA 1E 3254 FE0E B2D4 808E 0 0 0 0 0 0 0 0 0 0 0 0 0",
     " 9 2 AA 66 1E 0 54 32 E FE 0 0 0 0 0 0 0 0 0 0 0",
     " 1 1 8000 8000 0 0 0 0 0"},
    {13,
     0xcc80257134832e63ull, 0x9c9e4612899e7bd0ull, 0xaff2251a7a2c3abfull, 0xde665f61b71dde1aull,
     0xd6014d05266f759aull, 0xe56521f1ac9f4aa8ull, 0x0f2630ce544768d1ull,
     " 38 3 201 403 605 807 A09 C0B E0D 100F 1211 1413 15 0 0 0 0 0 0 0 0",
     " 48 2 201 403 605 7 800 A09 C0B E0D 0 0 0 0 0 0 0 0 0 0 0",
     " 8 1 A 0 0 0 0 0 0"},
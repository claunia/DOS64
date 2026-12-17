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
 * @file text.cpp
 * @brief A text-mode DOS program shares the console's screen (D086).
 *
 * When the VDM starts, the emulated adapter takes the console's text mode, its cells and its cursor, so nothing is
 * cleared. While the program runs in that mode, the rows of the emulated text memory that changed go to the console's
 * cells, and the cursor and its shape follow the BIOS's: what the program writes, through the BIOS, DOS or straight
 * into B800h, appears where the console's cursor was, as a native program's output does. Graphics modes are drawn
 * by the video backend's other half.
 */

#include "text.h"
#include "video.h"

#include "cpu/callback.h"
#include "cpu/registers.h"
#include "hardware/memory.h"
#include "ints/int10.h"

#include <dos64/dos64.h>

#include <chrono>
#include <vector>

namespace
{

/// How often the console follows the emulated screen while the program runs.
constexpr auto SYNC_INTERVAL = std::chrono::milliseconds(20);

bool                                  sharing;
uint16_t                              columns, rows;
std::vector<uint16_t>                 shown;  ///< The cells the console shows.
uint16_t                              shown_cursor, shown_shape;
std::chrono::steady_clock::time_point last_sync;

/** The emulated adapter's text mode, columns and rows; false in graphics modes. */
bool emulated_text(uint16_t &mode_columns, uint16_t &mode_rows)
{
    if(CurMode->type != M_TEXT) return false;

    mode_columns = real_readw(BIOSMEM_SEG, BIOSMEM_NB_COLS);
    mode_rows    = static_cast<uint16_t>(real_readb(BIOSMEM_SEG, BIOSMEM_NB_ROWS) + 1);
    return true;
}

/** Sets the console to a text mode of that size; false when it has none. */
bool console_text(uint16_t mode_columns, uint16_t mode_rows)
{
    if(mode_columns == 40 && mode_rows == 25)
        return dos64_syscall(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_40X25, 0, 0, 0, 0, 0) >= 0;

    if(mode_columns != 80 || (mode_rows != 25 && mode_rows != 43 && mode_rows != 50)) return false;

    return dos64_syscall(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0, 0, 0, 0, 0) >= 0 &&
           (mode_rows == 25 || dos64_syscall(DOS64_SYS_VIDEO_TEXT_ROWS, mode_rows, 0, 0, 0, 0, 0) >= 0);
}

uint16_t page_start() { return real_readw(BIOSMEM_SEG, BIOSMEM_CURRENT_START); }

uint16_t bios_cursor()
{
    const uint8_t page = real_readb(BIOSMEM_SEG, BIOSMEM_CURRENT_PAGE);

    return static_cast<uint16_t>(CURSOR_POS_ROW(page) << 8 | CURSOR_POS_COL(page));
}

}  // namespace

void VDM_TextStart()
{
    dos64_video_mode mode = {};

    if(dos64_syscall(DOS64_SYS_VIDEO_GET_MODE, reinterpret_cast<uint64_t>(&mode), 0, 0, 0, 0, 0) < 0 || mode.graphics ||
       mode.columns != 80)
        return;

    // 43 and 50 rows are the 80-column mode with the 8x8 font, which the emulated BIOS loads as it would for a
    // DOS program.
    if(mode.rows == 43 || mode.rows == 50)
    {
        reg_ax = 0x1112;
        reg_bl = 0;
        CALLBACK_RunRealInt(0x10);
    }

    uint16_t mode_columns, mode_rows;

    if(!emulated_text(mode_columns, mode_rows) || mode_columns != mode.columns || mode_rows != mode.rows) return;

    columns = mode_columns;
    rows    = mode_rows;
    shown.assign(static_cast<size_t>(columns) * rows, 0);

    if(dos64_syscall(DOS64_SYS_VIDEO_READ_CELLS, 0, 0, reinterpret_cast<uint64_t>(shown.data()), shown.size(), 0, 0) <
       0)
        return;

    const uint16_t start = page_start();

    for(size_t i = 0; i < shown.size(); i++) real_writew(0xB800, static_cast<uint16_t>(start + i * 2), shown[i]);

    const dos64_result cursor = dos64_syscall2(DOS64_SYS_VIDEO_GET_CURSOR, 0, 0, 0, 0, 0, 0);

    if(cursor.value >= 0)
    {
        const uint8_t page = real_readb(BIOSMEM_SEG, BIOSMEM_CURRENT_PAGE);

        INT10_SetCursorPos(static_cast<uint8_t>(cursor.value >> 8), static_cast<uint8_t>(cursor.value), page);
        INT10_SetCursorShape(static_cast<uint8_t>(cursor.second >> 8), static_cast<uint8_t>(cursor.second));
    }

    shown_cursor = bios_cursor();
    shown_shape  = real_readw(BIOSMEM_SEG, BIOSMEM_CURSOR_TYPE);
    last_sync    = std::chrono::steady_clock::now();
    sharing      = true;
}

void VDM_TextSync(bool now)
{
    if(!sharing) return;

    const auto time = std::chrono::steady_clock::now();

    if(!now && time - last_sync < SYNC_INTERVAL) return;

    last_sync = time;

    uint16_t mode_columns, mode_rows;

    // Graphics modes are video.cpp's.
    if(!emulated_text(mode_columns, mode_rows)) return;

    bool full = false;

    // Back from graphics, or another text mode: the console takes it, and is drawn whole.
    if(VDM_VideoShowing() || mode_columns != columns || mode_rows != rows)
    {
        if(!console_text(mode_columns, mode_rows)) return;

        VDM_VideoLeave();
        columns = mode_columns;
        rows    = mode_rows;
        shown.assign(static_cast<size_t>(columns) * rows, 0);
        shown_cursor = shown_shape = 0xFFFF;
        full                       = true;
    }

    const uint16_t        start = page_start();
    std::vector<uint16_t> row_cells(columns);

    for(uint16_t row = 0; row < rows; row++)
    {
        const size_t first   = static_cast<size_t>(row) * columns;
        bool         changed = false;

        for(uint16_t column = 0; column < columns; column++)
        {
            row_cells[column] = real_readw(0xB800, static_cast<uint16_t>(start + (first + column) * 2));
            changed |= row_cells[column] != shown[first + column];
        }

        if(!changed && !full) continue;

        dos64_syscall(DOS64_SYS_VIDEO_WRITE_CELLS, row, 0, reinterpret_cast<uint64_t>(row_cells.data()), columns, 0, 0);
        std::copy(row_cells.begin(), row_cells.end(), shown.begin() + static_cast<ptrdiff_t>(first));
    }

    const uint16_t cursor = bios_cursor();

    if(cursor != shown_cursor)
    {
        dos64_syscall(DOS64_SYS_VIDEO_SET_CURSOR, cursor >> 8, cursor & 0xFF, 0, 0, 0, 0);
        shown_cursor = cursor;
    }

    const uint16_t shape = real_readw(BIOSMEM_SEG, BIOSMEM_CURSOR_TYPE);

    if(shape != shown_shape)
    {
        dos64_syscall(DOS64_SYS_VIDEO_CURSOR_SHAPE, (shape >> 8) & 0x1F, shape & 0x1F, (shape >> 8) & 0x20 ? 1 : 0, 0,
                      0, 0);
        shown_shape = shape;
    }
}

void VDM_TextStop()
{
    if(!sharing || !VDM_VideoShowing()) return;

    // A program that ended in a graphics mode leaves the console the text it showed last.
    sharing = false;

    if(!console_text(columns, rows)) return;

    VDM_VideoLeave();
    dos64_syscall(DOS64_SYS_VIDEO_WRITE_CELLS, 0, 0, reinterpret_cast<uint64_t>(shown.data()), shown.size(), 0, 0);

    if(shown_cursor != 0xFFFF)
        dos64_syscall(DOS64_SYS_VIDEO_SET_CURSOR, shown_cursor >> 8, shown_cursor & 0xFF, 0, 0, 0, 0);
}
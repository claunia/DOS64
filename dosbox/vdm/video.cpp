// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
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
 * @file video.cpp
 * @brief Graphics modes of the emulated adapter drawn on the display.
 *
 * DOSBox's renderer is replaced: the emulated adapter's lines, in whatever pixel format the mode has, are turned into
 * the display's 32-bit pixels as they come, and at the end of each frame the rows that changed are scaled onto
 * DOS64's native mode, as large as the display allows with the mode's aspect ratio, centred on black. The console
 * goes to the native mode with the first graphics frame and back to text when the program sets a text mode again or
 * ends (text.cpp). Text modes are not rendered here: they share the console's cells.
 */

#include "video.h"

#include "gui/render/render.h"
#include "hardware/video/vga.h"
#include "ints/int10.h"
#include "misc/video.h"

#include <dos64.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{

/// The frame DOSBox draws: its size, pixel format and aspect ratio.
int         source_width, source_height;
bool        double_width, double_height;
PixelFormat format       = PixelFormat::Indexed8;
double      pixel_aspect = 1.0;

std::vector<uint32_t> frame;      ///< The frame in display pixels, source_width by source_height.
std::vector<bool>     changed;    ///< Rows of the frame that changed since they were last shown.
int                   line;       ///< The row DrawLine fills next.
bool                  all_dirty;  ///< Every row is to be shown, as after a mode change.

uint8_t               colours_rgb[256][3];  ///< The adapter's colours.
uint32_t              colours[256];         ///< The same in display pixels, once the display is mapped.
std::vector<uint32_t> scratch;              ///< One line in display pixels.

dos64_video_map display = {};
bool            showing, mapped;

/// Which source column and row each display column and row shows; -1 outside the picture.
std::vector<int> column_map, row_map;

uint32_t pixel(uint8_t red, uint8_t green, uint8_t blue)
{
    return static_cast<uint32_t>(red) << display.red_shift | static_cast<uint32_t>(green) << display.green_shift |
           static_cast<uint32_t>(blue) << display.blue_shift;
}

/** Fits the picture onto the display with its aspect ratio and builds the column and row maps. */
void layout()
{
    const double width        = source_width * (double_width ? 2 : 1) * pixel_aspect;
    const double height       = source_height * (double_height ? 2 : 1);
    const double scale        = std::min(display.width / width, display.height / height);
    const int    shown_width  = std::max(1, static_cast<int>(width * scale));
    const int    shown_height = std::max(1, static_cast<int>(height * scale));
    const int    left = (display.width - shown_width) / 2, top = (display.height - shown_height) / 2;

    column_map.assign(display.width, -1);
    row_map.assign(display.height, -1);

    for(int x = 0; x < shown_width; x++) column_map[left + x] = x * source_width / shown_width;
    for(int y = 0; y < shown_height; y++) row_map[top + y] = y * source_height / shown_height;
}

/** Puts the console in the native mode, once the first graphics frame is ready. */
bool show()
{
    if(showing) return true;

    if(dos64_syscall(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_NATIVE, 0, 0, 0, 0, 0) < 0) return false;

    // Leaving the display's mode, as for a text mode, takes the framebuffer's mapping away: it is mapped each time.
    if(dos64_syscall(DOS64_SYS_VIDEO_MAP, reinterpret_cast<uint64_t>(&display), 0, 0, 0, 0, 0) < 0 ||
       display.bits_per_pixel != 32)
        return false;

    if(!mapped)
    {
        mapped = true;

        for(int i = 0; i < 256; i++) colours[i] = pixel(colours_rgb[i][0], colours_rgb[i][1], colours_rgb[i][2]);
    }

    for(unsigned y = 0; y < display.height; y++)
        std::memset(static_cast<uint8_t *>(display.address) + static_cast<size_t>(y) * display.pitch, 0,
                    static_cast<size_t>(display.width) * 4);

    showing   = true;
    all_dirty = true;
    layout();
    return true;
}

void discard_line(const void *source) { (void)source; }

/** Takes one of the adapter's lines, in the frame's pixel format. */
void draw_line(const void *source)
{
    if(line >= source_height) return;

    uint32_t *out = frame.data() + static_cast<size_t>(line) * source_width;
    auto     &row = scratch;

    switch(format)
    {
        case PixelFormat::Indexed8:
        {
            const auto *in = static_cast<const uint8_t *>(source);

            for(int x = 0; x < source_width; x++) row[x] = colours[in[x]];
            break;
        }
        case PixelFormat::RGB555_Packed16:
        {
            const auto *in = static_cast<const uint16_t *>(source);

            for(int x = 0; x < source_width; x++)
            {
                uint16_t p = in[x];

                row[x] =
                    pixel(static_cast<uint8_t>((p >> 10 & 31) * 255 / 31),
                          static_cast<uint8_t>((p >> 5 & 31) * 255 / 31), static_cast<uint8_t>((p & 31) * 255 / 31));
            }
            break;
        }
        case PixelFormat::RGB565_Packed16:
        {
            const auto *in = static_cast<const uint16_t *>(source);

            for(int x = 0; x < source_width; x++)
            {
                uint16_t p = in[x];

                row[x] =
                    pixel(static_cast<uint8_t>((p >> 11 & 31) * 255 / 31),
                          static_cast<uint8_t>((p >> 5 & 63) * 255 / 63), static_cast<uint8_t>((p & 31) * 255 / 31));
            }
            break;
        }
        case PixelFormat::BGR24_ByteArray:
        {
            const auto *in = static_cast<const uint8_t *>(source);

            for(int x = 0; x < source_width; x++) row[x] = pixel(in[x * 3 + 2], in[x * 3 + 1], in[x * 3]);
            break;
        }
        case PixelFormat::BGRX32_ByteArray:
        {
            const auto *in = static_cast<const uint8_t *>(source);

            for(int x = 0; x < source_width; x++) row[x] = pixel(in[x * 4 + 2], in[x * 4 + 1], in[x * 4]);
            break;
        }
    }

    if(all_dirty || !std::equal(row.begin(), row.end(), out))
    {
        std::copy(row.begin(), row.end(), out);
        changed[line] = true;
    }

    line++;
}

/** Scales the rows that changed onto the display. */
void present()
{
    int top = -1, bottom = -1;

    for(unsigned y = 0; y < display.height; y++)
    {
        const int source_row = row_map[y];
        auto     *out        = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(display.address) +
                                                            static_cast<size_t>(y) * display.pitch);

        if(source_row < 0 || !(all_dirty || changed[source_row])) continue;

        const uint32_t *in = frame.data() + static_cast<size_t>(source_row) * source_width;

        for(unsigned x = 0; x < display.width; x++)
            if(column_map[x] >= 0) out[x] = in[column_map[x]];

        if(top < 0) top = static_cast<int>(y);
        bottom = static_cast<int>(y);
    }

    std::fill(changed.begin(), changed.end(), false);
    all_dirty = false;

    if(top >= 0)
    {
        dos64_rect rect = {static_cast<uint16_t>(top), 0, static_cast<uint16_t>(bottom),
                           static_cast<uint16_t>(display.width - 1)};

        dos64_syscall(DOS64_SYS_VIDEO_PRESENT, reinterpret_cast<uint64_t>(&rect), 0, 0, 0, 0, 0);
    }
}

}  // namespace

ScalerLineHandler RENDER_DrawLine = discard_line;

bool VDM_VideoShowing() { return showing; }

void VDM_VideoLeave() { showing = false; }

void RENDER_SetSize(const ImageInfo &image_info, const double frames_per_second)
{
    (void)frames_per_second;

    source_width  = image_info.width;
    source_height = image_info.height;
    double_width  = image_info.double_width;
    double_height = image_info.double_height;
    format        = image_info.pixel_format;
    pixel_aspect  = image_info.pixel_aspect_ratio.ToDouble();

    if(pixel_aspect <= 0) pixel_aspect = 1.0;

    frame.assign(static_cast<size_t>(source_width) * source_height, 0);
    scratch.assign(static_cast<size_t>(source_width), 0);
    changed.assign(static_cast<size_t>(source_height), false);
    all_dirty = true;

    if(showing) layout();
}

// Text modes are the console's cells (text.cpp), so the adapter draws only graphics.
bool RENDER_StartUpdate()
{
    if(CurMode->type == M_TEXT || source_width <= 0 || source_height <= 0 || !show()) return false;

    line            = 0;
    RENDER_DrawLine = draw_line;
    return true;
}

void RENDER_EndUpdate(bool abort)
{
    RENDER_DrawLine = discard_line;

    if(!abort && showing) present();
}

void RENDER_SetPalette(const uint8_t entry, const uint8_t red, const uint8_t green, const uint8_t blue)
{
    colours_rgb[entry][0] = red;
    colours_rgb[entry][1] = green;
    colours_rgb[entry][2] = blue;

    // The rows the change affects differ from what was shown, so they are shown again.
    if(mapped) colours[entry] = pixel(red, green, blue);
}
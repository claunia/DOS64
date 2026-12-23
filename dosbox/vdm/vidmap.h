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
 * @file vidmap.h
 * @brief Which of the emulated adapter's video memory a native DPMI client reaches directly (D375).
 *
 * Where DOSBox's adapter keeps a window's pages as plain memory, as the linear framebuffer and the SVGA modes' banked
 * windows are, the VDM shows that memory at the window's linear addresses, so that a client draws there at the CPU's
 * speed instead of through the emulated CPU (D101). These functions choose the pages one alias shows and keep the
 * aliases made, which all go when the adapter's mode, bank or memory changes. videomem.cpp asks DOSBox and the kernel.
 */

#ifndef DOS64_VDM_VIDMAP_H
#define DOS64_VDM_VIDMAP_H

#include <cstddef>
#include <cstdint>
#include <vector>

/// Bytes in a page, the emulated CPU's and the processor's.
constexpr uint32_t VDM_VIDEO_PAGE = 4096;

/** Pages of video memory shown as one alias: @p pages pages from @p host at linear address @p linear. */
struct VDM_VideoRun
{
    uint32_t  linear = 0;
    uintptr_t host   = 0;
    uint32_t  pages  = 0;
};

/**
 * The run of pages to show for an access to page @p page of a window of @p count pages from page @p first: the pages
 * around it whose memory follows on from one page to the next, as one alias shows them.
 *
 * @param hosts where each page of the window is kept, page-aligned; 0 for a page that is not plain memory, such as
 *              the planes of a planar mode or a bank read from and written to at different places.
 * @return false when page @p page is not plain memory, or not in the window: the emulated CPU carries the access out.
 */
bool VDM_VideoRunAt(const uintptr_t *hosts, uint32_t first, uint32_t count, uint32_t page, VDM_VideoRun &run);

/** The aliases shown, which all go at once when the adapter's memory changes. */
class VDM_VideoAliases
{
public:
    using MapFunction   = bool (*)(const VDM_VideoRun &run);  ///< Shows a run; false when it cannot.
    using UnmapFunction = void (*)(const VDM_VideoRun &run);  ///< Removes a run shown.

    VDM_VideoAliases(MapFunction map, UnmapFunction unmap) : map_(map), unmap_(unmap) {}

    /** Shows @p run, unless a page of it is shown already. False when it is, or the alias cannot be made. */
    bool show(const VDM_VideoRun &run);

    /** Removes every alias, as the adapter's mode, bank or memory changed, or the client ended. */
    void clear();

    /** True when the page of linear address @p address is shown. */
    bool shown(uint32_t address) const;

    /** The aliases shown now. */
    const std::vector<VDM_VideoRun> &runs() const { return runs_; }

private:
    MapFunction               map_;
    UnmapFunction             unmap_;
    std::vector<VDM_VideoRun> runs_{};
};

#endif  // DOS64_VDM_VIDMAP_H
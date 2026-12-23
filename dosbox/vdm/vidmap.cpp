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
 * @file vidmap.cpp
 * @brief Which of the emulated adapter's video memory a native DPMI client reaches directly (D375).
 */

#include "vidmap.h"

bool VDM_VideoRunAt(const uintptr_t *hosts, uint32_t first, uint32_t count, uint32_t page, VDM_VideoRun &run)
{
    if(page < first || page - first >= count) return false;

    const uint32_t at = page - first;

    if(!hosts[at] || hosts[at] % VDM_VIDEO_PAGE) return false;

    // Back and on while each page's memory follows the one before.
    uint32_t start = at, end = at + 1;

    while(start > 0 && hosts[start - 1] && hosts[start - 1] + VDM_VIDEO_PAGE == hosts[start]) start--;

    while(end < count && hosts[end] && hosts[end] == hosts[end - 1] + VDM_VIDEO_PAGE) end++;

    run = VDM_VideoRun{(first + start) * VDM_VIDEO_PAGE, hosts[start], end - start};
    return true;
}

bool VDM_VideoAliases::show(const VDM_VideoRun &run)
{
    if(!run.pages) return false;

    const uint64_t start = run.linear, end = start + uint64_t{run.pages} * VDM_VIDEO_PAGE;

    for(const VDM_VideoRun &shown : runs_)
        if(start < shown.linear + uint64_t{shown.pages} * VDM_VIDEO_PAGE && end > shown.linear) return false;

    if(!map_(run)) return false;

    runs_.push_back(run);
    return true;
}

void VDM_VideoAliases::clear()
{
    for(const VDM_VideoRun &run : runs_) unmap_(run);

    runs_.clear();
}

bool VDM_VideoAliases::shown(uint32_t address) const
{
    for(const VDM_VideoRun &run : runs_)
        if(address >= run.linear && address - run.linear < uint64_t{run.pages} * VDM_VIDEO_PAGE) return true;

    return false;
}
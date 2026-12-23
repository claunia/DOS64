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
 * @file videomem.cpp
 * @brief The emulated adapter's video memory, shown where a native DPMI client draws (D375).
 *
 * DOSBox keeps the adapter's memory in one block of DOS64 memory from here (DOSBox patch 0037). When a client's
 * access to the VGA window or the linear framebuffer faults, the pages DOSBox keeps there as plain memory, which its
 * own page handlers give the emulated CPU directly, are shown at the window's linear addresses with
 * DOS64_SYS_MAP_LOW_PAGES, and the client goes on at the CPU's speed. The aliases go whenever DOSBox changes how the
 * memory is reached (a mode, a bank, the framebuffer's address), and when the client ends; the next access shows
 * what is there then. What is not plain memory, the planes of planar modes and mode 13h's chain-4, is still carried
 * out by the emulated CPU (D101).
 */

#include "videomem.h"

#include "vidmap.h"

#include "cpu/paging.h"
#include "hardware/memory.h"
#include "hardware/video/vga.h"

#include <dos64.h>

#include <cstdint>
#include <vector>

namespace
{
constexpr uint32_t vga_first = 0xA0;  ///< The VGA window's first page, A0000h.
constexpr uint32_t vga_pages = 0x20;  ///< Up to BFFFFh.

uint8_t *memory_block = nullptr;
size_t   memory_bytes = 0;

bool map(const VDM_VideoRun &run)
{ return dos64_map_low_pages(reinterpret_cast<void *>(run.host), run.linear, run.pages) >= 0; }

void unmap(const VDM_VideoRun &run) { dos64_unmap_low(run.linear); }

VDM_VideoAliases aliases(map, unmap);

/** Where DOSBox keeps physical page @p page as plain memory of the adapter's, read and written alike; else 0. */
uintptr_t host_of(uint32_t page)
{
    constexpr uint8_t both    = PFLAG_READABLE | PFLAG_WRITEABLE;
    PageHandler      *handler = MEM_GetPageHandler(page);

    if(!handler || (handler->flags & both) != both || !memory_block) return 0;

    const HostPt read = handler->GetHostReadPt(page), write = handler->GetHostWritePt(page);

    if(read != write || read < memory_block || read + VDM_VIDEO_PAGE > memory_block + memory_bytes) return 0;

    return reinterpret_cast<uintptr_t>(read);
}

/// The video memory accesses the emulated CPU made through the counting handler (D382).
uint64_t accesses = 0;

/**
 * Stands for the page handlers of the VGA window's pages that are not plain memory while the emulated CPU runs a
 * client's code (D382): it counts each access, then passes it to the page's own handler, which carries it out as
 * always, the planes, latches and write modes included.
 */
class CountingHandler final : public PageHandler
{
public:
    CountingHandler() { flags = PFLAG_NOCODE; }

    PageHandler *inner[vga_pages] = {};

    uint8_t readb(PhysPt addr) override { return of(addr)->readb(addr); }

    uint16_t readw(PhysPt addr) override { return of(addr)->readw(addr); }

    uint32_t readd(PhysPt addr) override { return of(addr)->readd(addr); }

    uint64_t readq(PhysPt addr) override { return of(addr)->readq(addr); }

    void writeb(PhysPt addr, uint8_t val) override { of(addr)->writeb(addr, val); }

    void writew(PhysPt addr, uint16_t val) override { of(addr)->writew(addr, val); }

    void writed(PhysPt addr, uint32_t val) override { of(addr)->writed(addr, val); }

    void writeq(PhysPt addr, uint64_t val) override { of(addr)->writeq(addr, val); }

    bool readb_checked(PhysPt addr, uint8_t *val) override { return of(addr)->readb_checked(addr, val); }

    bool readw_checked(PhysPt addr, uint16_t *val) override { return of(addr)->readw_checked(addr, val); }

    bool readd_checked(PhysPt addr, uint32_t *val) override { return of(addr)->readd_checked(addr, val); }

    bool readq_checked(PhysPt addr, uint64_t *val) override { return of(addr)->readq_checked(addr, val); }

    bool writeb_checked(PhysPt addr, uint8_t val) override { return of(addr)->writeb_checked(addr, val); }

    bool writew_checked(PhysPt addr, uint16_t val) override { return of(addr)->writew_checked(addr, val); }

    bool writed_checked(PhysPt addr, uint32_t val) override { return of(addr)->writed_checked(addr, val); }

    bool writeq_checked(PhysPt addr, uint64_t val) override { return of(addr)->writeq_checked(addr, val); }

private:
    /** The handler of the page of @p addr, counting the access. */
    PageHandler *of(PhysPt addr)
    {
        accesses++;
        return inner[((addr / VDM_VIDEO_PAGE) - vga_first) % vga_pages];
    }
};

CountingHandler counting;
bool            counting_on    = false;  ///< The counting handler stands for some of the window's pages.
unsigned        counting_depth = 0;      ///< VDM_VideoCountStart() calls not yet stopped, as runs nest.

/** Puts the counting handler in place of the window's pages that are not plain memory. */
void count_pages()
{
    bool any = false;

    for(uint32_t i = 0; i < vga_pages; i++)
    {
        PageHandler *const handler = MEM_GetPageHandler(vga_first + i);

        if(handler == &counting) continue;

        counting.inner[i] = handler;

        // Plain memory stays as it is: the emulated CPU reaches it directly, as the client does natively.
        if(host_of(vga_first + i)) continue;

        MEM_SetPageHandler(vga_first + i, 1, &counting);
        any = true;
    }

    if(!any && !counting_on) return;

    counting_on = true;
    PAGING_UnlinkPages(vga_first, vga_pages);
}
}  // namespace

void *VDM_VideoMemoryAllocate(size_t bytes)
{
    aliases.clear();

    if(memory_block) dos64_free(memory_block);

    memory_bytes = (bytes + VDM_VIDEO_PAGE - 1) & ~size_t{VDM_VIDEO_PAGE - 1};
    void *block  = dos64_allocate(memory_bytes, DOS64_MEMORY_ZERO);

    memory_block = DOS64_FAILED(block) ? nullptr : static_cast<uint8_t *>(block);
    return memory_block;
}

void VDM_VideoMemoryChanged()
{
    aliases.clear();

    // DOSBox has just put its own handlers in place: they are counted in turn.
    if(counting_depth) count_pages();
}

bool VDM_VideoShow(uint32_t address)
{
    uint32_t first = 0, count = 0;

    if(address >= vga_first * VDM_VIDEO_PAGE && address < (vga_first + vga_pages) * VDM_VIDEO_PAGE)
    {
        first = vga_first;
        count = vga_pages;
    }
    else if(vga.lfb.addr && address >= vga.lfb.addr && address - vga.lfb.addr < vga.vmemsize)
    {
        first = vga.lfb.page;
        count = vga.vmemsize / VDM_VIDEO_PAGE;
    }
    else
        return false;

    // Shown, and still faulting: the access is the emulated CPU's to carry out.
    if(aliases.shown(address)) return false;

    std::vector<uintptr_t> hosts(count);

    for(uint32_t i = 0; i < count; i++) hosts[i] = host_of(first + i);

    VDM_VideoRun run;

    return VDM_VideoRunAt(hosts.data(), first, count, address / VDM_VIDEO_PAGE, run) && aliases.show(run);
}

void VDM_VideoHide() { aliases.clear(); }

void VDM_VideoCountStart()
{
    if(counting_depth++) return;

    count_pages();
}

void VDM_VideoCountStop()
{
    if(!counting_depth || --counting_depth) return;

    if(!counting_on) return;

    for(uint32_t i = 0; i < vga_pages; i++)
        if(MEM_GetPageHandler(vga_first + i) == &counting) MEM_SetPageHandler(vga_first + i, 1, counting.inner[i]);

    counting_on = false;
    PAGING_UnlinkPages(vga_first, vga_pages);
}

uint64_t VDM_VideoAccesses() { return accesses; }
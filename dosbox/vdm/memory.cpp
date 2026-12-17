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
 * @file memory.cpp
 * @brief What DOS programs get in the VDM, measured for DOS64's MEM (D110).
 *
 * MEM starts the VDM with Z:\VDMMEM.COM as its program. The VDM puts that program on Z: for this run only (DOSBox
 * patch 0022), and DOSBox's shell runs it as it would any program, so what it finds is what a program the shell starts
 * gets: its own memory counts as free. It measures with DOSBox's MEM's own functions, which walk the memory control
 * block chains and ask the XMS driver and the EMM, and gives the figures and the blocks to DOS64, which keeps them for
 * MEM (DOS64_SYS_SET_VDM_MEMORY).
 */

#include "memory.h"

#include "config/config.h"
#include "config/setup.h"
#include "dos/dos.h"
#include "dos/programs.h"
#include "dos/programs/mem.h"
#include "hardware/memory.h"

#include <dos64/dos64.h>

#include <strings.h>
#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

/** The owner DOSBox gives the block its DOS keeps for LOADFIX to free: DOS's own memory, as far as programs see. */
constexpr uint16_t dosbox_reserved = 0x40;

/** Z:\VDMMEM.COM: measures and tells DOS64. */
class VdmMemory final : public Program
{
public:
    void Run() override;

private:
    /** The block of one memory control block, named and classified as DOSBox's MEM does. */
    static dos64_vdm_block block_of(const MEM::MemoryInfo &info, const MEM::McbChainInfoEntry &entry, bool upper);
};

dos64_vdm_block VdmMemory::block_of(const MEM::MemoryInfo &info, const MEM::McbChainInfoEntry &entry, bool upper)
{
    dos64_vdm_block block{};
    std::string     name;

    block.segment = entry.mcb_segment;
    block.owner   = entry.psp_segment;
    block.bytes   = static_cast<uint32_t>(entry.size_bytes);
    block.upper   = upper ? 1 : 0;

    if(entry.is_free())
        block.kind = DOS64_VDM_BLOCK_FREE;
    else if(entry.is_reserved())
        block.kind = DOS64_VDM_BLOCK_RESERVED;
    else if(entry.is_dos() || entry.psp_segment == dosbox_reserved)
        block.kind = DOS64_VDM_BLOCK_SYSTEM;
    else if(info.env_info.contains(entry.mcb_segment))
    {
        block.kind = DOS64_VDM_BLOCK_ENVIRONMENT;
        name       = info.env_info.at(entry.mcb_segment);
    }
    else if(entry.file_name.empty() && info.psp_info.contains(entry.psp_segment))
    {
        block.kind = DOS64_VDM_BLOCK_DATA;
        name       = info.psp_info.at(entry.psp_segment);
    }
    else
    {
        block.kind = entry.file_name.empty() ? DOS64_VDM_BLOCK_DATA : DOS64_VDM_BLOCK_PROGRAM;
        name       = entry.file_name;
    }

    std::strncpy(block.name, name.c_str(), sizeof(block.name) - 1);
    return block;
}

void VdmMemory::Run()
{
    // MEM's functions count the memory of the program running them as free: this one's.
    MEM                          mem;
    const auto                   info = mem.GetMemoryInfo();
    const auto                   xms  = mem.GetXmsInfo();
    const auto                   ems  = mem.GetEmsInfo();
    dos64_vdm_memory             memory{};
    std::vector<dos64_vdm_block> blocks;

    memory.size                 = sizeof(memory);
    memory.conventional_total   = static_cast<uint32_t>(info.total_bytes);
    memory.conventional_free    = static_cast<uint32_t>(info.free_bytes);
    memory.conventional_largest = static_cast<uint32_t>(info.largest_free_block);

    const auto total_bytes = static_cast<uint64_t>(MEM_TotalPages()) * 4096;

    memory.extended = total_bytes > 1024 * 1024 ? static_cast<uint32_t>(total_bytes - 1024 * 1024) : 0;

    if(info.umb.is_available)
    {
        memory.flags |= DOS64_VDM_UMB;
        memory.upper_total   = static_cast<uint32_t>(info.umb.total_bytes);
        memory.upper_free    = static_cast<uint32_t>(info.umb.free_bytes);
        memory.upper_largest = static_cast<uint32_t>(info.umb.largest_free_block);
    }

    if(xms.is_available)
    {
        memory.flags |= DOS64_VDM_XMS;
        memory.xms_total   = static_cast<uint32_t>(xms.total_bytes.value_or(0));
        memory.xms_free    = static_cast<uint32_t>(xms.free_bytes);
        memory.xms_largest = static_cast<uint32_t>(xms.largest_free_block);

        if(xms.hma.is_available)
        {
            memory.flags |= DOS64_VDM_HMA;
            memory.hma_free = static_cast<uint32_t>(xms.hma.free_bytes);
        }
    }

    if(ems.is_available)
    {
        memory.flags |= DOS64_VDM_EMS;
        memory.ems_total = static_cast<uint32_t>(ems.total_bytes.value_or(0));
        memory.ems_free  = static_cast<uint32_t>(ems.free_bytes);
    }

    // VCPI and the DPMI host, as the settings have them: DOSBox gives VCPI only with ems = emm386.
    const auto dos  = static_cast<SectionProp *>(control->GetSection("dos"));
    const auto dpmi = static_cast<SectionProp *>(control->GetSection("dpmi"));

    if(ems.is_available && dos && strcasecmp(dos->GetString("ems").c_str(), "emm386") == 0)
        memory.flags |= DOS64_VDM_VCPI;

    if(!dpmi || strcasecmp(dpmi->GetString("host").c_str(), "off") != 0) memory.flags |= DOS64_VDM_DPMI_HOST;

    for(const auto &entry : info.mcb_chain_info) blocks.push_back(block_of(info, entry, false));

    for(const auto &entry : info.umb.mcb_chain_info) blocks.push_back(block_of(info, entry, true));

    // This program's own blocks are free for the next one, merged with the free ones beside them, memory control
    // blocks included, as DOS merges them when it frees them.
    std::vector<dos64_vdm_block> merged;

    for(auto block : blocks)
    {
        if(block.owner == psp->GetSegment())
        {
            block.kind    = DOS64_VDM_BLOCK_FREE;
            block.owner   = 0;
            block.name[0] = '\0';
        }

        auto *last = merged.empty() ? nullptr : &merged.back();

        if(last && last->kind == DOS64_VDM_BLOCK_FREE && block.kind == DOS64_VDM_BLOCK_FREE &&
           last->upper == block.upper && last->segment + 1 + last->bytes / 16 == block.segment)
            last->bytes += 16 + block.bytes;
        else
            merged.push_back(block);
    }

    blocks = std::move(merged);

    if(blocks.size() > DOS64_VDM_BLOCKS_MAX) blocks.resize(DOS64_VDM_BLOCKS_MAX);

    dos64_set_vdm_memory(&memory, blocks.data(), blocks.size());
}

bool VDM_MemoryProgram(const std::string &program)
{
    if(strcasecmp(program.c_str(), VdmMemoryProgram) != 0) return false;

    PROGRAMS_MakeFile("VDMMEM.COM", ProgramCreate<VdmMemory>);
    return true;
}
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
 * @file redirect.cpp
 * @brief DOS's network redirector functions for DOS programs, through DOS64's NET calls (D266).
 *
 * DOS passed INT 21h's network functions to its redirector; the VDM passes them to DOS64's, which SMB.SYS is:
 *
 *   AX=5D07h, 5D08h, 5D09h  the printers' job mode, combined or separate, and printing what was printed now
 *   AX=5E02h to 5E05h       a network printer's setup string, and its text or binary mode
 *   AX=5F02h                an entry of the redirection list: DOS64's network drives, then its printers
 *   AX=5F03h, 5F04h         connects a printer or a drive to a share, and disconnects it, as NET USE does
 *
 * The list's index is that of DOS64's list, which NET USE shows; the user data AX=5F03h gives each entry is the VDM's
 * to keep. A drive connected is mounted in the VDM at once, and one disconnected taken away, as the VDM mounts DOS64's
 * drives when it starts. The logon is NET LOGON's: AX=5F03h's password goes with it.
 */

#include "redirect.h"

#include "drive.h"

#include "cpu/callback.h"
#include "cpu/registers.h"
#include "dos/dos.h"
#include "hardware/memory.h"
#include "misc/unicode.h"

#include <dos64.h>

#include <array>
#include <cctype>
#include <cstring>
#include <string>

namespace
{

constexpr unsigned DRIVES = 26, PRINTERS = 3;
constexpr uint8_t  TYPE_PRINTER = 3, TYPE_DISK = 4;

/// AX=5F03h's user data, by drive and then by printer.
std::array<uint16_t, DRIVES + PRINTERS> user_data = {};

void succeed() { CALLBACK_SCF(false); }

void fail_with(uint16_t code)
{
    reg_ax = code;
    CALLBACK_SCF(true);
}

/** DOS64's error, which has DOS's numbers for the network's errors. */
void fail_native(int64_t result) { fail_with(static_cast<uint16_t>(-result < 0x100 ? -result : 0x1F)); }

std::string read_string(PhysPt address, size_t max)
{
    std::string text;

    for(size_t i = 0; i < max; i++)
    {
        const char c = static_cast<char>(mem_readb(address + i));

        if(!c) break;

        text += c;
    }

    return text;
}

/** A share's name, which DOS64 keeps in UTF-8, in the code page DOS programs give and take it in. */
std::string to_dos(const std::string &utf8)
{ return utf8_to_dos(utf8, DosStringConvertMode::NoSpecialCharacters, UnicodeFallback::Simple); }

std::string to_utf8(const std::string &dos) { return dos_to_utf8(dos, DosStringConvertMode::NoSpecialCharacters); }

void write_string(PhysPt address, const std::string &text, size_t size)
{
    const size_t length = std::min(text.size(), size - 1);

    MEM_BlockWrite(address, text.data(), length);
    mem_writeb(address + length, 0);
}

/** The redirection list's entry @p index; false past the last. */
bool entry(unsigned index, dos64_net_use_info &info)
{
    info      = {};
    info.size = sizeof(info);
    return dos64_net_mapping(index, &info) >= 0;
}

/** The network printer of list entry BX, 1 for LPT1; 0, with the error set, when it is not one. */
unsigned printer_of_entry()
{
    dos64_net_use_info info;

    if(!entry(reg_bx, info) || !info.printer)
    {
        fail_with(DOSERR_FUNCTION_NUMBER_INVALID);
        return 0;
    }

    return info.printer;
}

/** A local name: 1 to 3 for LPT1 to LPT3 (PRN is LPT1), with an optional colon; 0 for another. */
unsigned printer_named(std::string name)
{
    for(auto &c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    if(!name.empty() && name.back() == ':') name.pop_back();

    if(name == "PRN") return 1;

    return name.size() == 4 && name.compare(0, 3, "LPT") == 0 && name[3] >= '1' && name[3] <= '3'
               ? static_cast<unsigned>(name[3] - '0')
               : 0;
}

/** A drive's local name, "X:": its index, 0 for A:, or -1 for another. */
int drive_named(const std::string &name)
{
    if(name.size() != 2 || name[1] != ':' || !std::isalpha(static_cast<unsigned char>(name[0]))) return -1;

    return std::toupper(static_cast<unsigned char>(name[0])) - 'A';
}

/** AX=5F02h: the redirection list's entry BX. */
void get_entry()
{
    dos64_net_use_info info;

    if(!entry(reg_bx, info))
    {
        fail_with(DOSERR_NO_MORE_FILES);
        return;
    }

    std::string local =
        info.printer ? "LPT" + std::to_string(info.printer) : std::string(1, 'A' + info.drive - 1) + ":";

    write_string(SegPhys(ds) + reg_si, local, 16);
    write_string(SegPhys(es) + reg_di, to_dos(info.unc), 128);
    reg_bh = info.connected ? 0 : 1;
    reg_bl = info.printer ? TYPE_PRINTER : TYPE_DISK;
    reg_cx = user_data[info.printer ? DRIVES + info.printer - 1 : info.drive - 1u];
    succeed();
}

/** AX=5F03h: connects the device DS:SI names to the share ES:DI names, its password after it. */
void redirect()
{
    const std::string local = read_string(SegPhys(ds) + reg_si, 16);
    const PhysPt      names = SegPhys(es) + reg_di;
    const std::string unc   = read_string(names, 128);
    const std::string word  = read_string(names + unc.size() + 1, 128 - std::min<size_t>(127, unc.size() + 1));
    dos64_net_use     use   = {};

    use.size = sizeof(use);

    const unsigned printer = reg_bl == TYPE_PRINTER ? printer_named(local) : 0;
    const int      drive   = reg_bl == TYPE_DISK ? drive_named(local) : -1;

    // A disk with no letter, which DOS let a program reach by its name alone, is not given: DOS64's drives have one.
    if(!printer && drive < 0)
    {
        fail_with(reg_bl == TYPE_PRINTER || reg_bl == TYPE_DISK ? DOSERR_PATH_NOT_FOUND
                                                                : DOSERR_FUNCTION_NUMBER_INVALID);
        return;
    }

    use.printer = static_cast<uint8_t>(printer);
    use.drive   = static_cast<uint8_t>(drive < 0 ? 0 : drive + 1);
    std::strncpy(use.unc, to_utf8(unc).c_str(), sizeof(use.unc) - 1);
    std::strncpy(use.password, word.c_str(), sizeof(use.password) - 1);

    const int64_t result = dos64_net_map(&use);

    std::memset(use.password, 0, sizeof(use.password));

    if(result < 0)
    {
        fail_native(result);
        return;
    }

    if(drive >= 0) VDM_MountDrive(static_cast<uint8_t>(drive));

    user_data[printer ? DRIVES + printer - 1 : static_cast<unsigned>(drive)] = reg_cx;
    succeed();
}

/** AX=5F04h: disconnects the device DS:SI names, a drive or printer, or a share by its name. */
void cancel()
{
    std::string name    = read_string(SegPhys(ds) + reg_si, 128);
    unsigned    printer = printer_named(name);
    int         drive   = drive_named(name);

    // A share named: the entry connected to it.
    dos64_net_use_info info;

    for(unsigned i = 0; !printer && drive < 0 && entry(i, info); i++)
        if(!dos64_stricmp(info.unc, to_utf8(name).c_str()))
        {
            printer = info.printer;
            drive   = info.printer ? -1 : info.drive - 1;
        }

    if(!printer && drive < 0)
    {
        fail_with(DOSERR_PATH_NOT_FOUND);
        return;
    }

    const int64_t result =
        printer ? dos64_net_unmap_printer(printer) : dos64_net_unmap(static_cast<unsigned>(drive + 1), 0);

    if(result < 0)
    {
        fail_native(result);
        return;
    }

    if(drive >= 0) VDM_UnmountDrive(static_cast<uint8_t>(drive));

    succeed();
}

}  // namespace

bool VDM_NetworkFunction()
{
    switch(reg_ax)
    {
        case 0x5D07:
            reg_dl = static_cast<uint8_t>(dos64_net_printer(0, DOS64_PRINTER_GET_JOBS, 0, 0));
            return true;
        case 0x5D08:
            dos64_net_printer(0, DOS64_PRINTER_SET_JOBS, reg_dl ? DOS64_PRINTER_SEPARATE : DOS64_PRINTER_COMBINED, 0);
            return true;
        case 0x5D09:
            dos64_net_printer(0, DOS64_PRINTER_FLUSH, 0, 0);
            return true;
        case 0x5E02:
        case 0x5E03:
        case 0x5E04:
        case 0x5E05:
        {
            const unsigned printer = printer_of_entry();
            char           setup[DOS64_PRINTER_SETUP_MAX];
            int64_t        result = 0;

            if(!printer) return true;

            if(reg_ax == 0x5E02)
            {
                const size_t length = std::min<size_t>(reg_cx, sizeof(setup));

                MEM_BlockRead(SegPhys(ds) + reg_si, setup, length);
                result = dos64_net_printer(printer, DOS64_PRINTER_SET_SETUP, reinterpret_cast<uint64_t>(setup), length);
            }
            else if(reg_ax == 0x5E03)
            {
                result = dos64_net_printer(printer, DOS64_PRINTER_GET_SETUP, reinterpret_cast<uint64_t>(setup),
                                           sizeof(setup));

                if(result >= 0)
                {
                    MEM_BlockWrite(SegPhys(es) + reg_di, setup, static_cast<size_t>(result));
                    reg_cx = static_cast<uint16_t>(result);
                }
            }
            else if(reg_ax == 0x5E04)
                result = dos64_net_printer(printer, DOS64_PRINTER_SET_MODE,
                                           (reg_dx & 1) ? DOS64_PRINTER_BINARY : DOS64_PRINTER_TEXT, 0);
            else if((result = dos64_net_printer(printer, DOS64_PRINTER_GET_MODE, 0, 0)) >= 0)
                reg_dx = static_cast<uint16_t>(result);

            if(result < 0)
                fail_native(result);
            else
                succeed();

            return true;
        }
        case 0x5F02:
            get_entry();
            return true;
        case 0x5F03:
            redirect();
            return true;
        case 0x5F04:
            cancel();
            return true;
        default:
            return false;
    }
}
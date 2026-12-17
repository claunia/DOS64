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
 * @file nls.cpp
 * @brief DOS64's country, code page and keyboard layout for DOS programs.
 *
 * DOSBox's DOS answers INT 21h AH=38h, AH=65h and AX=66xxh, and KEYB's INT 2Fh AD80h functions, from its own country,
 * code page and keyboard layout settings. The VDM sets them to DOS64's before the program's own settings are read
 * (DOSBox patch 0012), so a DOS program sees the country, code page and layout the user chose with COUNTRY=, CHCP and
 * KEYB, unless its own settings say otherwise. DOSBox has no KEYB of its own to answer INT 2Fh AH=ADh, so the VDM
 * does, as MS-DOS's KEYB: AL=80h checks that it is there, 81h sets the code page, 82h chooses between the US layout
 * and the installed one, as Ctrl+Alt+F1 and F2 did, and 83h tells which is in use.
 */

#include "nls.h"

#include "config/setup.h"
#include "cpu/callback.h"
#include "cpu/registers.h"
#include "dos/dos_keyboard_layout.h"
#include "dos/dos_system.h"

#include <dos64/dos64.h>

#include <cctype>
#include <string>

namespace
{

std::string installed;  ///< The layout KEYB installed in DOS64; empty when there is none.
std::string layout_in_use;
uint16_t    codepage_in_use;

bool load(const std::string &layout, uint16_t codepage)
{
    if(DOS_LoadKeyboardLayout(layout, codepage) != KeyboardLayoutResult::OK) return false;

    layout_in_use   = layout;
    codepage_in_use = codepage;
    return true;
}

bool keyb_multiplex()
{
    if(reg_ah != 0xAD || installed.empty()) return false;

    switch(reg_al)
    {
        case 0x80:  // Installed: version 6.00, without internal data to show.
            reg_al = 0xFF;
            reg_bx = 0x0600;
            SegSet16(es, 0);
            reg_di = 0;
            return true;
        case 0x81:
            if(load(layout_in_use, reg_bx))
                CALLBACK_SCF(false);
            else
            {
                reg_ax = 1;
                CALLBACK_SCF(true);
            }
            return true;
        case 0x82:
            if((reg_bl == 0x00 || reg_bl == 0xFF) && load(reg_bl ? installed : "us", codepage_in_use))
                CALLBACK_SCF(false);
            else
                CALLBACK_SCF(true);
            return true;
        case 0x83:
            reg_bl = layout_in_use == installed ? 0xFF : 0x00;
            return true;
        default:
            return false;
    }
}

}  // namespace

void VDM_NationalSettings()
{
    dos64_country_info country = {};

    if(dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, reinterpret_cast<uint64_t>(&country), 0, 0, 0) >= 0 &&
       country.country)
        set_section_property_value("dos", "country", std::to_string(country.country));

    const int64_t   codepage = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    dos64_keyb_info keyb     = {};

    // The layout KEYB installed, and the one in use: that one, or the US one after Ctrl+Alt+F1.
    if(dos64_syscall(DOS64_SYS_KEYB_INFO, reinterpret_cast<uint64_t>(&keyb), 0, 0, 0, 0, 0) >= 0 && keyb.installed &&
       keyb.name[0])
        for(const char *c = keyb.name; *c; c++)
            installed += static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));

    const std::string layout = !installed.empty() && keyb.active ? installed : "us";

    layout_in_use   = layout;
    codepage_in_use = codepage > 0 ? static_cast<uint16_t>(codepage) : 437;
    set_section_property_value("dos", "keyboard_layout", layout + " " + std::to_string(codepage_in_use));
}

void VDM_KeybStart() { DOS_AddMultiplexHandler(keyb_multiplex); }
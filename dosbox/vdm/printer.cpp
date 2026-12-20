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
 * @file printer.cpp
 * @brief The VDM's printers: LPT1 to LPT3 through DOS64's, network printers included (D266).
 *
 * DOSBox has no printer: its LPT1 took what was printed and lost it, INT 17h reported a timeout, and INT 21h AH=05h
 * stopped it. The VDM's LPT1 to LPT3, PRN being LPT1, write to DOS64's, through a DOS64 handle each opened when first
 * printed on: a parallel port, a serial port MODE rerouted it to, or a printer share NET USE connected. Closing a DOS
 * file of the device closes the handle, which ends a network printer's job, and the end of a DOS program flushes what
 * it printed while jobs are separate, as DOS's redirector did: the VDM is one DOS64 process for all its programs.
 * Through files, a printer's errors are critical errors the DOS program's INT 24h answers; through INT 17h, its status.
 */

#include "printer.h"

#include "critical.h"

#include "cpu/registers.h"
#include "dos/dos.h"
#include "dos/dos_system.h"

#include <dos64/dos64.h>

#include <array>
#include <cstdio>

namespace
{

constexpr int PRINTERS = 3;

std::array<int64_t, PRINTERS> handles = {-1, -1, -1};
std::array<bool, PRINTERS>    printed = {};  ///< Since the DOS program began.

int64_t handle_of(int index)
{
    if(handles[index] < 0)
    {
        char name[8];

        std::snprintf(name, sizeof(name), "LPT%d", index + 1);
        handles[index] = dos64_open(name, DOS64_OPEN_WRITE, 0);
    }

    return handles[index];
}

/** Prints on LPTn: the bytes taken, or a negated DOS64 error. A file's output meets the program's INT 24h. */
int64_t print(int index, const void *data, size_t length, bool critical)
{
    int64_t handle = handle_of(index);

    if(handle < 0) return handle;

    printed[index] = true;

    const auto at = reinterpret_cast<uint64_t>(data);

    return critical ? VDM_CriticalCall(DOS64_SYS_WRITE, static_cast<uint64_t>(handle), at, length, 0, 0, 0,
                                       static_cast<int64_t>(length))
                    : dos64_write(handle, data, length);
}

void close_printer(int index)
{
    if(handles[index] >= 0) dos64_close(handles[index]);

    handles[index] = -1;
}

class Dos64Printer final : public DOS_Device
{
public:
    explicit Dos64Printer(int index_) : index(index_)
    {
        char name[8];

        std::snprintf(name, sizeof(name), "LPT%d", index + 1);
        SetName(name);
    }

    bool Read(uint8_t *, uint16_t *) override
    {
        DOS_SetError(DOSERR_ACCESS_DENIED);
        return false;
    }

    bool Write(uint8_t *data, uint16_t *size) override
    {
        int64_t result = *size ? print(index, data, *size, true) : 0;

        if(result < 0)
        {
            DOS_SetError(static_cast<uint16_t>(-result < 0x100 ? -result : DOSERR_ACCESS_DENIED));
            return false;
        }

        *size = static_cast<uint16_t>(result);
        return true;
    }

    bool Seek(uint32_t *, uint32_t) override { return true; }

    // The last reference of a DOS file of the device is gone: a network printer's job prints.
    void Close() override { close_printer(index); }

    uint16_t GetInformation() override { return 0x80A0; }

    bool ReadFromControlChannel(PhysPt, uint16_t, uint16_t *) override { return false; }

    bool WriteToControlChannel(PhysPt, uint16_t, uint16_t *) override { return false; }

private:
    int index;
};

constexpr uint8_t READY  = DOS64_PRINTER_NOT_BUSY | DOS64_PRINTER_SELECTED;
constexpr uint8_t FAILED = DOS64_PRINTER_PAPER_OUT | DOS64_PRINTER_IO_ERROR | DOS64_PRINTER_TIME_OUT;

/** INT 17h's status of LPTn: not busy and selected when it takes output, a time out when it does not. */
uint8_t status_of(int index)
{
    dos64_net_use_info  info = {};
    dos64_port_settings port = {};

    for(unsigned i = 0; (info.size = sizeof(info), dos64_net_mapping(i, &info)) >= 0; i++)
        if(info.printer == index + 1) return info.connected ? READY : FAILED;

    if(dos64_port_get(DOS64_PORT_LPT1 + static_cast<unsigned>(index), &port) < 0) return FAILED;

    // A serial port MODE rerouted it to takes it; a parallel port says what its status register says, as INT 17h's.
    if(port.redirect) return READY;

    return port.present ? port.status : FAILED;
}

}  // namespace

DOS_Device *VDM_PrinterDevice(int index) { return new Dos64Printer(index); }

void VDM_PrinterInt17()
{
    const int index = reg_dx;

    if(index >= PRINTERS)
    {
        reg_ah = FAILED;  // No such printer.
        return;
    }

    switch(reg_ah)
    {
        case 0x00:
        {
            const uint8_t c = reg_al;

            reg_ah = print(index, &c, 1, false) == 1 ? status_of(index) : FAILED;
            break;
        }
        case 0x01:
        case 0x02:
            reg_ah = status_of(index);
            break;
        default:
            break;
    }
}

void VDM_PrinterProgramEnded()
{
    if(dos64_net_printer(0, DOS64_PRINTER_GET_JOBS, 0, 0) != DOS64_PRINTER_SEPARATE) return;

    for(int index = 0; index < PRINTERS; index++)
        if(printed[index])
        {
            printed[index] = false;
            dos64_net_printer(static_cast<unsigned>(index + 1), DOS64_PRINTER_FLUSH, 0, 0);
        }
}
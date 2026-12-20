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
 * @file critical.cpp
 * @brief DOS64's critical errors through the DOS program's INT 24h (D264).
 *
 * The VDM is one DOS64 process, so DOS64 would ask its own prompt over the VDM's screen, and its Abort would end the
 * whole VDM. The VDM takes the critical errors instead: its handler only notes the error and answers Fail, and once the
 * call is back in the VDM, the DOS program's INT 24h is called with DOS's registers, below the INT 21h caller's
 * registers as DOS left them. The shell's INT 24h, which a program that sets none has, chains to DOS's prompt, written
 * with the BIOS on the VDM's screen. A program in protected mode gets the prompt without its INT 24h.
 */

#include "critical.h"

#include "cpu/callback.h"
#include "cpu/cpu.h"
#include "cpu/registers.h"
#include "dos/dos.h"
#include "hardware/memory.h"
#include "ints/int10.h"

#include <dos64/dos64.h>

#include <cstdio>
#include <cstring>

namespace
{

dos64_critical_error last;           ///< The error DOS64 met in the call, as the handler was given it.
bool                 noted;          ///< Whether the call met one.
bool                 abort_pending;  ///< The program's handler answered Abort.
RealPt               device_header;  ///< A block device's header, for BP:SI.

/** DOS64's handler: the error is the VDM's to ask about, after the call. */
int note(const dos64_critical_error *e)
{
    last  = *e;
    noted = true;
    return DOS64_CRITICAL_FAIL;
}

/// INT 24h's AH bits: writing, the file's data, and the answers allowed.
constexpr uint8_t AH_WRITING = 0x01, AH_DATA = 0x06, AH_FAIL = 0x08, AH_RETRY = 0x10, AH_IGNORE = 0x20;

/** INT 24h's error code, in DI, from DOS's extended error: 0 for write protect to 0Fh for an invalid disk change. */
uint8_t code_of(uint16_t error)
{ return error >= DOS64_E_WRITE_PROTECT && error <= 34 ? static_cast<uint8_t>(error - DOS64_E_WRITE_PROTECT) : 0x0C; }

const char *text_of(uint8_t code)
{
    switch(code)
    {
        case 0x00:
            return "Write protect error";
        case 0x02:
            return "Not ready";
        case 0x06:
            return "Seek error";
        case 0x0A:
            return "Write fault error";
        case 0x0B:
            return "Read fault error";
        case 0x0D:
            return "Sharing violation";
        case 0x0E:
            return "Lock violation";
        default:
            return "General failure";
    }
}

void print(const char *text)
{
    for(; *text; text++) INT10_TeletypeOutput(static_cast<uint8_t>(*text), 7);
}

/** DOS's prompt for INT 24h's registers: the answer, in AL's values. The keyboard is read through the BIOS. */
uint8_t prompt(uint8_t ah, uint8_t drive, uint8_t code)
{
    char line[96];

    std::snprintf(line, sizeof(line), "\r\n%s %s drive %c\r\n", text_of(code),
                  (ah & AH_WRITING) ? "writing" : "reading", 'A' + drive);
    print(line);

    struct Choice
    {
        uint8_t     answer;
        bool        allowed;
        const char *word;
    };

    const Choice choices[] = {
        { DOS64_CRITICAL_ABORT,                  true,  "Abort"},
        { DOS64_CRITICAL_RETRY,  (ah & AH_RETRY) != 0,  "Retry"},
        {DOS64_CRITICAL_IGNORE, (ah & AH_IGNORE) != 0, "Ignore"},
        {  DOS64_CRITICAL_FAIL,   (ah & AH_FAIL) != 0,   "Fail"},
    };

    char question[40] = "";

    for(const auto &choice : choices)
        if(choice.allowed)
        {
            if(question[0])
                std::snprintf(question + std::strlen(question), sizeof(question) - std::strlen(question), ", ");

            std::snprintf(question + std::strlen(question), sizeof(question) - std::strlen(question), "%s",
                          choice.word);
        }

    std::snprintf(question + std::strlen(question), sizeof(question) - std::strlen(question), "?");

    for(;;)
    {
        print(question);
        reg_ah = 0;
        CALLBACK_RunRealInt(0x16);

        uint8_t key     = reg_al;
        char    echo[2] = {static_cast<char>(key >= ' ' && key < 0x7F ? key : ' '), 0};

        print(echo);
        print("\r\n");

        for(const auto &choice : choices)
            if(choice.allowed && (key | 0x20) == (choice.word[0] | 0x20)) return choice.answer;
    }
}

/** The shell's INT 24h chains to this one: DOS's prompt, every register but AL kept. */
Bitu prompt_handler()
{
    CPU_Regs saved    = cpu_regs;
    uint16_t saved_ds = SegValue(ds), saved_es = SegValue(es);
    uint8_t  answer = prompt(reg_ah, reg_al, static_cast<uint8_t>(reg_di));

    cpu_regs = saved;
    SegSet16(ds, saved_ds);
    SegSet16(es, saved_es);
    reg_al = answer;
    return CBRET_NONE;
}

/** Asks the DOS program's INT 24h about DOS64's error: its answer, made one the error allows as DOS made it. */
int ask(const dos64_critical_error &e)
{
    // Character devices in the VDM are DOSBox's own; DOS64's are not the program's.
    if(e.drive == 0xFF) return DOS64_CRITICAL_FAIL;

    uint8_t ah = static_cast<uint8_t>((e.writing ? AH_WRITING : 0) | AH_DATA);

    if(e.allowed & 1 << DOS64_CRITICAL_FAIL) ah |= AH_FAIL;

    if(e.allowed & 1 << DOS64_CRITICAL_RETRY) ah |= AH_RETRY;

    if(e.allowed & 1 << DOS64_CRITICAL_IGNORE) ah |= AH_IGNORE;

    uint8_t answer;

    if(cpu.pmode && !GETFLAG(VM))
        answer = prompt(ah, e.drive, code_of(e.error));
    else
    {
        CPU_Regs saved    = cpu_regs;
        uint16_t saved_ds = SegValue(ds), saved_es = SegValue(es);

        reg_ah = ah;
        reg_al = e.drive;
        reg_di = code_of(e.error);
        reg_bp = RealSegment(device_header);
        reg_si = RealOffset(device_header);

        // Below the registers DOSBox's INT 21h saved, where DOS left them for the handler to see.
        reg_sp = static_cast<uint16_t>(reg_sp - 18);
        CALLBACK_RunRealInt(0x24);
        answer = reg_al;

        cpu_regs = saved;
        SegSet16(ds, saved_ds);
        SegSet16(es, saved_es);
    }

    if(answer > DOS64_CRITICAL_FAIL) return DOS64_CRITICAL_ABORT;

    // An answer the error does not allow becomes Fail, and a Fail it does not allow Abort, as in DOS.
    if(answer != DOS64_CRITICAL_ABORT && !(e.allowed & 1 << answer)) answer = DOS64_CRITICAL_FAIL;

    return answer == DOS64_CRITICAL_FAIL && !(e.allowed & 1 << answer) ? DOS64_CRITICAL_ABORT : answer;
}

}  // namespace

void VDM_CriticalInit()
{
    if(device_header) return;

    // A block device's header for BP:SI: no next device, block attributes, one unit.
    uint16_t segment = DOS_GetMemory(2);

    real_writed(segment, 0, 0xFFFFFFFF);
    real_writew(segment, 4, 0);
    real_writew(segment, 6, 0);
    real_writew(segment, 8, 0);
    real_writeb(segment, 10, 1);
    device_header = RealMake(segment, 0);

    callback_number_t callback = CALLBACK_Allocate();

    CALLBACK_Setup(callback, prompt_handler, CB_IRET, "DOS64 critical error prompt");
    RealSetVec(0x24, CALLBACK_RealPointer(callback));
    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, reinterpret_cast<void *>(note));
}

void VDM_CriticalAbortClear() { abort_pending = false; }

bool VDM_CriticalAbortPending() { return abort_pending; }

int64_t VDM_CriticalCall(uint64_t number, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f,
                         int64_t ignored)
{
    for(;;)
    {
        noted          = false;
        int64_t result = dos64_syscall(number, a, b, c, d, e, f);

        if(result != -DOS64_E_FAIL_ON_CRITICAL || !noted) return result;

        switch(ask(last))
        {
            case DOS64_CRITICAL_RETRY:
                continue;
            case DOS64_CRITICAL_IGNORE:
                return ignored;
            case DOS64_CRITICAL_ABORT:
                abort_pending = true;
                return result;
            default:
                return result;
        }
    }
}
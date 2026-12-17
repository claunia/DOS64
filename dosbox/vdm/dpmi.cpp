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
 * @file dpmi.cpp
 * @brief The VDM's DPMI host: protected-mode DOS programs run natively, their services in the VDM (D099).
 *
 * A DOS extender starts in real mode, in the emulated CPU, finds the host through INT 2Fh AX=1687h and calls its entry
 * point to switch to protected mode. From there the client runs natively: the kernel runs it in compatibility mode with
 * the LDT kept here (DOS64_SYS_DPMI_RUN), and everything it raises comes back to the loop in enter(). Software
 * interrupts go to the client's own handlers, to INT 31h's services, or to real mode, which is DOSBox's emulated CPU:
 * the guest RAM is at linear address 0 (D098), so both see the same memory at the same addresses. The client runs in
 * time slices, between which the emulated machine runs its timers and interrupts. The interrupt flag is virtual, as
 * CLI and STI are trapped.
 *
 * One client at a time: DOS programs run one at a time in the VDM, and so do DPMI clients.
 */

#include "dpmi.h"

#include "cpu/callback.h"
#include "cpu/lazyflags.h"
#include "cpu/registers.h"
#include "dos/dos.h"
#include "dos/dos_system.h"
#include "hardware/memory.h"
#include "hardware/port.h"

#include <dos64/dos64.h>
#include <dpmi/descriptor.h>

#include <array>
#include <bitset>
#include <cstdint>
#include <cstring>

namespace
{
constexpr uint16_t version          = 0x005A;  // DPMI 0.90.
constexpr uint16_t private_paras    = 0x100;   // 4 KiB in real mode: the exit stub, then the reflection stack.
constexpr uint16_t reflection_stack = 0x1000;  // Its top, in the private area.
constexpr uint32_t slice_ms         = 20;
constexpr uint32_t arithmetic_flags = FLAG_CF | FLAG_PF | FLAG_AF | FLAG_ZF | FLAG_SF | FLAG_OF | FLAG_DF;

constexpr unsigned vector_gp         = 13;
constexpr uint16_t error_unsupported = 0x8001;
constexpr uint16_t error_descriptor  = 0x8022;  // Invalid selector.
constexpr uint16_t error_unavailable = 0x8011;  // Descriptor unavailable.

struct FarPointer
{
    uint16_t selector = 0;
    uint32_t offset   = 0;
};

struct Client
{
    bool                                   active = false, big = false, ending = false, vif = true;
    uint8_t                                exit_code = 0;
    dos64_dpmi_context                     context{};
    uint16_t                               private_segment = 0, real_ss = 0, real_sp = 0;
    std::array<uint64_t, DPMI_LDT_ENTRIES> ldt{};
    std::bitset<DPMI_LDT_ENTRIES>          used{};
    std::array<FarPointer, 256>            vectors{};  ///< INT 31h AX=0205h's handlers; selector 0 for none.
};

Client            client;
callback_number_t entry_callback = 0;

// ----- Memory and descriptors

uint8_t *linear(uint32_t address) { return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(address)); }

uint64_t descriptor_of(uint16_t selector) { return client.ldt[selector >> 3]; }

uint32_t base_of(uint16_t selector) { return dpmi_descriptor_base(descriptor_of(selector)); }

bool set_descriptor(unsigned index, uint64_t descriptor)
{
    if(dos64_dpmi_set_descriptor(index, descriptor) < 0) return false;

    client.ldt[index] = descriptor;
    return true;
}

/** Allocates @p count consecutive LDT entries, set to 16-bit data of base 0 and limit 0. Returns the first selector. */
uint16_t allocate_selectors(unsigned count)
{
    for(unsigned first = 1; count && first + count <= DPMI_LDT_ENTRIES; first++)
    {
        unsigned n = 0;

        while(n < count && !client.used[first + n]) n++;

        if(n < count)
        {
            first += n;
            continue;
        }

        for(unsigned i = 0; i < count; i++)
        {
            client.used[first + i] = true;
            set_descriptor(first + i, dpmi_descriptor_make(0, 0, false, false));
        }

        return static_cast<uint16_t>(first << 3 | 7);
    }

    return 0;
}

bool selector_valid(uint16_t selector)
{ return (selector & 7) == 7 && (selector >> 3) < DPMI_LDT_ENTRIES && client.used[selector >> 3]; }

void free_selector(uint16_t selector)
{
    client.used[selector >> 3] = false;
    set_descriptor(selector >> 3, 0);
}

/** A 64 KiB selector for real-mode segment @p segment, code or data, 16-bit. */
uint16_t segment_selector(uint16_t segment, bool code)
{
    const uint16_t selector = allocate_selectors(1);

    if(selector) set_descriptor(selector >> 3, dpmi_descriptor_make(segment * 16u, 0xFFFF, code, false));

    return selector;
}

/** The real-mode segment of a selector whose base a real-mode segment can have, else 0. */
uint16_t real_segment_of(uint16_t selector)
{
    if(!selector_valid(selector)) return 0;

    const uint32_t base = base_of(selector);

    return base < 0x100000 && !(base & 0xF) ? static_cast<uint16_t>(base >> 4) : 0;
}

// ----- The client's stack and registers

uint32_t stack_pointer()
{ return dpmi_descriptor_32bit(descriptor_of(client.context.ss)) ? client.context.esp : client.context.esp & 0xFFFF; }

void set_carry(bool carry)
{
    if(carry)
        client.context.eflags |= FLAG_CF;
    else
        client.context.eflags &= ~FLAG_CF;
}

/** Fails an INT 31h function with @p error in AX. */
void fail(uint16_t error)
{
    client.context.eax = (client.context.eax & 0xFFFF0000) | error;
    set_carry(true);
}

// ----- Real mode

/** Runs real-mode interrupt @p vector in the emulated CPU with the client's registers, as DPMI reflects one. */
void reflect(uint8_t vector)
{
    const CPU_Regs      saved_regs = cpu_regs;
    const Segments      saved_segs = Segs;
    dos64_dpmi_context &c          = client.context;

    reg_eax = c.eax;
    reg_ebx = c.ebx;
    reg_ecx = c.ecx;
    reg_edx = c.edx;
    reg_esi = c.esi;
    reg_edi = c.edi;
    reg_ebp = c.ebp;

    // DPMI passes no segments; selectors that stand for real-mode segments go as those, which 16-bit clients count on.
    SegSet16(ds, real_segment_of(c.ds));
    SegSet16(es, real_segment_of(c.es));
    SegSet16(ss, client.private_segment);
    reg_esp   = reflection_stack;
    reg_flags = (reg_flags & ~arithmetic_flags) | (c.eflags & arithmetic_flags) | FLAG_IF;

    CALLBACK_RunRealInt(vector);

    FillFlags();
    c.eax    = reg_eax;
    c.ebx    = reg_ebx;
    c.ecx    = reg_ecx;
    c.edx    = reg_edx;
    c.esi    = reg_esi;
    c.edi    = reg_edi;
    c.ebp    = reg_ebp;
    c.eflags = (c.eflags & ~arithmetic_flags) | (reg_flags & arithmetic_flags);

    cpu_regs = saved_regs;
    Segs     = saved_segs;
}

/** Lets the emulated machine run its timers and interrupts, between the client's time slices. */
void idle()
{
    const CPU_Regs saved_regs = cpu_regs;
    const Segments saved_segs = Segs;

    SegSet16(ss, client.private_segment);
    reg_esp = reflection_stack;

    // The shutdown request, if any, is seen once the client is gone.
    (void)CALLBACK_Idle();

    cpu_regs = saved_regs;
    Segs     = saved_segs;
}

// ----- INT 31h

void int31()
{
    dos64_dpmi_context &c = client.context;

    set_carry(false);

    switch(c.eax & 0xFFFF)
    {
        case 0x0400:  // Get version.
            c.eax = (c.eax & 0xFFFF0000) | version;
            c.ebx = (c.ebx & 0xFFFF0000) | 0x0005;  // A 32-bit host; virtual memory and V86 reflection are not.
            c.ecx = (c.ecx & 0xFFFFFF00) | 0x04;    // A 486 at least.
            c.edx = (c.edx & 0xFFFF0000) | 0x0870;  // The PICs' bases: 08h and 70h.
            break;

        default:
            fail(error_unsupported);
            break;
    }
}

// ----- Events

void terminate(uint8_t code)
{
    client.ending    = true;
    client.exit_code = code;
}

/** A software interrupt: INT n at CS:EIP raised a general protection fault for its gate. */
void software_interrupt(uint8_t vector)
{
    dos64_dpmi_context &c = client.context;

    c.eip += 2;

    if(vector == 0x31)
    {
        int31();
        return;
    }

    if((vector == 0x21 && ((c.eax >> 8) & 0xFF) == 0x4C) || (vector == 0x21 && ((c.eax >> 8) & 0xFF) == 0x00) ||
       vector == 0x20)
    {
        terminate(vector == 0x21 && ((c.eax >> 8) & 0xFF) == 0x4C ? static_cast<uint8_t>(c.eax) : 0);
        return;
    }

    reflect(vector);
}

/** A general protection fault without an interrupt: what the instruction at CS:EIP is decides. */
bool privileged_instruction()
{
    dos64_dpmi_context &c         = client.context;
    const uint8_t      *code      = linear(base_of(c.cs) + c.eip);
    const bool          big       = dpmi_descriptor_32bit(descriptor_of(c.cs));
    unsigned            size      = 1;
    bool                operand32 = big;

    if(code[0] == 0x66)
    {
        operand32 = !big;
        code++;
        size++;
    }

    const uint16_t dx = static_cast<uint16_t>(c.edx);

    switch(code[0])
    {
        case 0xFA:  // CLI
            client.vif = false;
            break;
        case 0xFB:  // STI
            client.vif = true;
            break;
        case 0xF4:  // HLT: wait for an interrupt.
            idle();
            break;
        case 0xE4:  // IN AL,imm8
            c.eax = (c.eax & ~0xFFu) | IO_ReadB(code[1]);
            size++;
            break;
        case 0xEC:  // IN AL,DX
            c.eax = (c.eax & ~0xFFu) | IO_ReadB(dx);
            break;
        case 0xE5:  // IN (E)AX,imm8
        case 0xED:  // IN (E)AX,DX
        {
            const uint16_t port = code[0] == 0xE5 ? code[1] : dx;

            if(operand32)
                c.eax = IO_ReadD(port);
            else
                c.eax = (c.eax & ~0xFFFFu) | IO_ReadW(port);

            size += code[0] == 0xE5;
            break;
        }
        case 0xE6:  // OUT imm8,AL
            IO_WriteB(code[1], static_cast<uint8_t>(c.eax));
            size++;
            break;
        case 0xEE:  // OUT DX,AL
            IO_WriteB(dx, static_cast<uint8_t>(c.eax));
            break;
        case 0xE7:  // OUT imm8,(E)AX
        case 0xEF:  // OUT DX,(E)AX
        {
            const uint16_t port = code[0] == 0xE7 ? code[1] : dx;

            if(operand32)
                IO_WriteD(port, c.eax);
            else
                IO_WriteW(port, static_cast<uint16_t>(c.eax));

            size += code[0] == 0xE7;
            break;
        }
        default:
            return false;
    }

    c.eip += size;
    return true;
}

void exception(const char *what)
{
    const dos64_dpmi_context &c = client.context;
    char                      text[160];

    snprintf(text, sizeof(text), "DPMI client ended by %s %u at %04X:%08X (error %X, address %08X)", what, c.vector,
             c.cs, c.eip, c.error_code, c.fault_address);
    dos64_log("vdm", text);
    terminate(0xFF);
}

void handle_event()
{
    const dos64_dpmi_context &c = client.context;

    if(c.vector == DOS64_DPMI_SLICE)
    {
        idle();
        return;
    }

    if(c.vector == vector_gp && (c.error_code & 3) == 2)
    {
        const uint8_t  vector = static_cast<uint8_t>(c.error_code >> 3);
        const uint8_t *code   = linear(base_of(c.cs) + c.eip);

        if(code[0] == 0xCD && code[1] == vector)
        {
            software_interrupt(vector);
            return;
        }
    }

    if(c.vector == vector_gp && c.error_code == 0 && privileged_instruction()) return;

    exception("exception");
}

// ----- The mode switch

/** Ends the client: the real-mode code goes on at a stub that ends the program with its code, as DOS's INT 21h AH=4Ch.
 */
void finish()
{
    const uint32_t stub = client.private_segment * 16u;

    // MOV AX,4Cxxh; INT 21h.
    mem_writeb(stub + 0, 0xB8);
    mem_writeb(stub + 1, client.exit_code);
    mem_writeb(stub + 2, 0x4C);
    mem_writeb(stub + 3, 0xCD);
    mem_writeb(stub + 4, 0x21);

    // The entry's RETF goes there, on the stack the program had.
    SegSet16(ss, client.real_ss);
    reg_esp = client.real_sp;
    real_writew(client.real_ss, client.real_sp, 0);
    real_writew(client.real_ss, client.real_sp + 2, client.private_segment);

    for(unsigned i = 1; i < DPMI_LDT_ENTRIES; i++)
        if(client.used[i]) free_selector(static_cast<uint16_t>(i << 3 | 7));

    client.active = false;
}

/** The loop that runs the client natively and handles what it raises, until it ends. */
void run()
{
    while(!client.ending)
    {
        client.context.slice = slice_ms;

        if(dos64_dpmi_run(&client.context) < 0)
        {
            dos64_log("vdm", "a DPMI client could not be run");
            terminate(0xFF);
            break;
        }

        handle_event();
    }

    finish();
}

/** INT 2Fh AX=1687h's entry point, called far from real mode: switches the caller to protected mode. */
Bitu entry()
{
    if(client.active)
    {
        reg_ax = error_unsupported;
        SETFLAGBIT(CF, true);
        return CBRET_NONE;
    }

    client                 = Client{};
    client.active          = true;
    client.big             = reg_ax & 1;
    client.private_segment = SegValue(es);

    // Where the far call came from, which protected mode goes on at.
    const uint16_t return_ip = real_readw(SegValue(ss), reg_sp);
    const uint16_t return_cs = real_readw(SegValue(ss), reg_sp + 2);

    client.real_ss = SegValue(ss);
    client.real_sp = reg_sp;

    const uint16_t psp     = dos.psp();
    const uint16_t code    = segment_selector(return_cs, true);
    const uint16_t data    = segment_selector(SegValue(ds), false);
    const uint16_t stack   = SegValue(ss) == SegValue(ds) ? data : segment_selector(SegValue(ss), false);
    const uint16_t psp_sel = allocate_selectors(1);
    const uint16_t env_seg = real_readw(psp, 0x2C);
    const uint16_t env_sel = env_seg ? segment_selector(env_seg, false) : 0;

    if(!code || !data || !stack || !psp_sel)
    {
        client.active = false;
        reg_ax        = error_unavailable;
        SETFLAGBIT(CF, true);
        return CBRET_NONE;
    }

    set_descriptor(psp_sel >> 3, dpmi_descriptor_make(psp * 16u, 0xFF, false, false));

    // As DPMI asks, the PSP's environment segment becomes a selector while the client runs.
    if(env_sel) real_writew(psp, 0x2C, env_sel);

    FillFlags();

    dos64_dpmi_context &c = client.context;

    c.eax    = reg_eax;
    c.ebx    = reg_ebx;
    c.ecx    = reg_ecx;
    c.edx    = reg_edx;
    c.esi    = reg_esi;
    c.edi    = reg_edi;
    c.ebp    = reg_ebp;
    c.eip    = return_ip;
    c.esp    = static_cast<uint16_t>(reg_sp + 4);
    c.eflags = (reg_flags & arithmetic_flags & ~FLAG_CF) | FLAG_IF;
    c.cs     = code;
    c.ss     = stack;
    c.ds     = data;
    c.es     = psp_sel;

    run();

    // Back in real mode for good: the stub ends the program, with the environment segment as it was.
    if(env_sel) real_writew(psp, 0x2C, env_seg);

    return CBRET_NONE;
}

bool multiplex()
{
    if(reg_ax != 0x1687) return false;

    reg_ax = 0;
    reg_bx = 1;  // 32-bit clients are supported.
    reg_cl = 4;  // A 486.
    reg_dx = version;
    reg_si = private_paras;
    SegSet16(es, RealSegment(CALLBACK_RealPointer(entry_callback)));
    reg_di = RealOffset(CALLBACK_RealPointer(entry_callback));
    return true;
}
}  // namespace

void VDM_DpmiStart()
{
    entry_callback = CALLBACK_Allocate();
    CALLBACK_Setup(entry_callback, &entry, CB_RETF, "DPMI entry");
    DOS_AddMultiplexHandler(multiplex);
}
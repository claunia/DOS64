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
 * the LDT kept here (DOS64_SYS_DPMI_RUN), and everything it raises comes back to the loop in run(). Software interrupts
 * go to the client's own handlers natively, through a frame on its stack, or to the host's defaults: INT 31h's
 * services, or real mode, which is DOSBox's emulated CPU. The guest RAM is at linear address 0 (D098), so both see the
 * same memory at the same addresses; the extended memory a client allocates is DOS64 memory shown from 1 GiB up.
 *
 * The host's code is a page of HLT instructions at the top of the first 4 GiB: a client that calls or jumps to one,
 * the default handler of an interrupt or a return address the host gave it, raises a general protection fault there
 * that tells the host which. The client runs in time slices, between which the emulated machine runs its timers and
 * interrupts. The interrupt flag is virtual, as CLI and STI are trapped.
 *
 * One client at a time: DOS programs run one at a time in the VDM, and so do DPMI clients.
 */

#include "dpmi.h"

#include "config/config.h"
#include "config/setup.h"
#include "cpu/callback.h"
#include "cpu/cpu.h"
#include "cpu/lazyflags.h"
#include "cpu/registers.h"
#include "dos/dos.h"
#include "dos/dos_system.h"
#include "dosbox.h"
#include "hardware/memory.h"
#include "hardware/pci_bus.h"
#include "hardware/pic.h"
#include "hardware/port.h"
#include "hardware/timer.h"
#include "msr.h"
#include "videomem.h"
#include "vidrun.h"

#include <dos64.h>
#include <dpmi/descriptor.h>

#include <array>
#include <bitset>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr uint16_t version          = 0x0100;  // DPMI 1.00 (D107).
constexpr uint16_t private_paras    = 0x500;   // 20 KiB in real mode: the exit stub, the reflection stack, the
                                               // transfer buffer.
constexpr uint16_t reflection_stack = 0x1000;  // Its top, in the private area.
constexpr uint16_t transfer_start   = 0x100;   // The transfer buffer's paragraph in the private area.
constexpr uint32_t transfer_size    = 0x4000;  // Its bytes: DOS calls' data, then the DTA.
constexpr uint32_t transfer_second  = 0x2000;  // Where a call's second buffer goes.
constexpr uint32_t transfer_dta     = 0x3F00;  // Where the real-mode DTA goes for find calls.
constexpr uint32_t slice_ms         = 20;
constexpr uint32_t arithmetic_flags = FLAG_CF | FLAG_PF | FLAG_AF | FLAG_ZF | FLAG_SF | FLAG_OF | FLAG_DF;

// The host's area: a page of HLTs and the stack exception handlers run on, then the hardware interrupts' stack.
constexpr uint32_t host_linear         = 0xFFFFE000;
constexpr uint32_t host_size           = 0x2000;
constexpr uint32_t stub_exception_done = 0x100;  ///< Where an exception handler returns.
constexpr uint32_t stub_exception      = 0x101;  ///< The default exception handler.
constexpr uint32_t stub_state          = 0x102;  ///< INT 31h AX=0305h's save and restore routine: a far return.
constexpr uint32_t stub_raw_switch     = 0x103;  ///< INT 31h AX=0306h's switch to real mode.
constexpr uint32_t stub_callback_done  = 0x104;  ///< Where a real-mode callback's procedure returns.
constexpr uint32_t stub_interrupt_done = 0x105;  ///< Where a hardware interrupt's handler returns.
constexpr uint32_t stub_expanded_done  = 0x106;  ///< Where an exception handler returns from DPMI 1.0's frame.
constexpr uint32_t stub_vendor         = 0x107;  ///< The "MS-DOS" vendor API's entry point.
constexpr uint32_t frame_size          = 0x58;   ///< DPMI 0.9's exception frame, then 1.0's expanded one at 20h.
constexpr uint32_t interrupt_stack     = 0x2000;
constexpr unsigned real_callbacks      = 16;  ///< INT 31h AX=0303h's callbacks, DPMI's minimum.
constexpr uint32_t exception_stack     = 0x1000;

constexpr uint32_t memory_linear = 0x40000000;  ///< Where the extended memory clients allocate is shown, upwards.
constexpr uint32_t shared_linear = 0xE0000000;  ///< Where shared memory blocks are shown, upwards, below the host.

// The emulated CPU's tables, for carrying out a client's instructions: a GDT with the LDT's descriptor, then a copy
// of the client's LDT.
constexpr uint32_t tables_linear = 0xFFFC0000;
constexpr uint32_t tables_size   = 0x11000;
constexpr uint32_t ldt_copy      = 0x1000;

// The emulated devices' memory, which clients reach through the emulated CPU (D101): the VGA's, and DOSBox's PCI
// devices' (the graphics card's linear framebuffer and registers, the Voodoo's), which the extended memory clients
// allocate stays below.
constexpr uint32_t vga_start = 0xA0000, vga_end = 0xC0000;
constexpr uint32_t lfb_start = PciMemoryBase, lfb_end = shared_linear;
constexpr size_t   shared_name = 128;  ///< The longest shared memory block name, its NUL included.

/// CR0 as a client reads it: paging and protection on, a coprocessor that reports its errors natively (MP, ET, NE),
/// not emulated (EM clear), and no task switched (TS clear), as INT 31h AX=0E00h says.
constexpr uint32_t client_cr0 = 0x80010033;

constexpr unsigned vector_breakpoint = 3;
constexpr unsigned vector_gp         = 13;

// INT 31h's errors.
constexpr uint16_t error_unsupported = 0x8001;
constexpr uint16_t error_memory      = 0x8013;  // Physical memory unavailable.
constexpr uint16_t error_value       = 0x8021;  // Invalid value.
constexpr uint16_t error_selector    = 0x8022;  // Invalid selector.
constexpr uint16_t error_handle      = 0x8023;  // Invalid handle.
constexpr uint16_t error_unavailable = 0x8011;  // Descriptor unavailable.
constexpr uint16_t error_breakpoints = 0x8016;  // Too many breakpoints.
constexpr uint16_t error_callbacks   = 0x8015;  // Callback unavailable.
constexpr uint16_t error_callback    = 0x8024;  // Invalid callback address.
constexpr uint16_t error_linear      = 0x8012;  // Linear memory unavailable.
constexpr uint16_t error_address     = 0x8025;  // Invalid linear address.

struct FarPointer
{
    uint16_t selector = 0;
    uint32_t offset   = 0;
};

/** A block of extended memory: DOS64 memory, shown at its linear address. */
struct Block
{
    void    *memory = nullptr;
    uint32_t linear = 0, size = 0;
};

/** A real-mode callback: the client's procedure it calls, and the real-mode call structure it fills. */
struct RealCallback
{
    bool       used = false;
    FarPointer procedure{}, structure{};
};

/** A block of DOS memory: its segment, and the selectors that cover it. */
struct DosBlock
{ uint16_t segment = 0, selectors = 0; };

struct Client
{
    bool                    active = false, big = false, ending = false, vif = true;
    bool                    nested    = false;  ///< Run by another client, whose host area and selectors it shares.
    uint8_t                 exit_code = 0;
    bool                    resident  = false;  ///< INT 31h AX=0C01h: ends as INT 21h AH=31h.
    uint16_t                resident_paragraphs = 0;
    std::vector<uint32_t>   shared_handles{};  ///< Indexes of shared blocks, + 1; 0 when freed.
    std::array<uint8_t, 40> service{};         ///< INT 31h AX=0C00h's resident service provider.
    std::array<unsigned, 2> serializations{};  ///< Held exclusive and shared, all blocks together.
    dos64_dpmi_context      context{};
    uint16_t                private_segment = 0, real_ss = 0, real_sp = 0;
    uint16_t                host_cs = 0, host_ss = 0;
    uint16_t                real_stack      = 0;  ///< A selector for the real-mode stack in callbacks.
    uint16_t                psp_selector    = 0;  ///< The PSP's, given at the switch and by INT 21h AH=51h and 62h.
    uint16_t                current_psp     = 0;  ///< The PSP INT 21h AH=50h set last, as a segment.
    uint16_t                current_psp_sel = 0;  ///< And as the client's selector.
    FarPointer              dta{};                ///< INT 21h AH=1Ah's, for the find calls DOS translation copies.
    bool                    callback_done = false;
    std::array<RealCallback, real_callbacks> callbacks{};
    std::array<uint32_t, 256>                original_vectors{};  ///< Real-mode vectors the host hooked, else 0.
    std::array<uint32_t, 256>     inherited_vectors{};  ///< Real-mode vectors the clients it runs below hooked.
    std::bitset<DPMI_LDT_ENTRIES> inherited{};          ///< Selectors of the clients it runs below.
    unsigned                      interrupt_depth = 0;
    void                         *host_page       = nullptr;
    void                         *tables          = nullptr;
    std::array<uint64_t, DPMI_LDT_ENTRIES> ldt{};
    std::bitset<DPMI_LDT_ENTRIES>          used{};
    std::array<FarPointer, 256>            vectors{};            ///< Protected-mode interrupt handlers.
    std::array<FarPointer, 32>             exceptions{};         ///< Exception handlers.
    std::array<FarPointer, 32>             real_exceptions{};    ///< DPMI 1.0's real-mode ones, never raised.
    std::map<uint16_t, uint16_t>           segment_selectors{};  ///< INT 31h AX=0002h's, which stay.
    std::map<uint16_t, DosBlock>           dos_blocks{};         ///< By first selector.
    std::vector<Block>                     blocks{};             ///< Handles are indexes + 1.
    uint32_t                               next_linear = memory_linear;
};

/**
 * A shared memory block: DOS64 memory shown at the same linear address for every client that allocates it by name,
 * until the last one frees it.
 */
struct SharedBlock
{
    std::string name{};
    void       *memory = nullptr;
    uint32_t    linear = 0, size = 0;
    unsigned    uses = 0;
};

Client                   client;
std::vector<Client>      parents{};  ///< The clients that run the current one, each waiting in its EXEC.
std::vector<SharedBlock> shared_blocks{};
uint32_t                 next_shared    = shared_linear;
callback_number_t        entry_callback = 0, retf_callback = 0, raw_callback = 0;
std::array<callback_number_t, real_callbacks> callback_numbers{};
std::array<callback_number_t, 256>            interrupt_callbacks{};  ///< For the vectors reflected up.

/** The vectors whose real-mode interrupts go to the client's handler, as DPMI reflects them: the IRQs, 1Ch, 23h, 24h.
 */
bool reflected_up(unsigned vector)
{
    return (vector >= 0x08 && vector <= 0x0F) || (vector >= 0x70 && vector <= 0x77) || vector == 0x1C ||
           vector == 0x23 || vector == 0x24;
}

bool raw_arrived = false;

// ----- Memory and descriptors

uint8_t *linear(uint32_t address) { return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(address)); }

uint16_t read16(uint32_t address)
{
    uint16_t value;

    std::memcpy(&value, linear(address), sizeof(value));
    return value;
}

uint32_t read32(uint32_t address)
{
    uint32_t value;

    std::memcpy(&value, linear(address), sizeof(value));
    return value;
}

void write16(uint32_t address, uint16_t value) { std::memcpy(linear(address), &value, sizeof(value)); }

void write32(uint32_t address, uint32_t value) { std::memcpy(linear(address), &value, sizeof(value)); }

constexpr uint16_t bios_selector = 0x40;  ///< The kernel's GDT selector for the BIOS data area (D106).

/** True for selector 0040h, the BIOS data area, with any RPL. */
bool is_bios_selector(uint16_t selector) { return (selector & ~3) == bios_selector; }

uint64_t descriptor_of(uint16_t selector)
{
    if(is_bios_selector(selector)) return dpmi_descriptor_make(0x400, 0xFFFF, false, false);

    return client.ldt[selector >> 3];
}

uint32_t base_of(uint16_t selector) { return dpmi_descriptor_base(descriptor_of(selector)); }

bool set_descriptor(unsigned index, uint64_t descriptor)
{
    if(dos64_dpmi_set_descriptor(index, descriptor) < 0) return false;

    client.ldt[index] = descriptor;

    // The emulated CPU's copy, for carrying out the client's instructions.
    if(client.tables) std::memcpy(linear(tables_linear + ldt_copy + index * 8), &descriptor, sizeof(descriptor));

    return true;
}

bool selector_valid(uint16_t selector)
{ return (selector & 7) == 7 && (selector >> 3) < DPMI_LDT_ENTRIES && client.used[selector >> 3]; }

/** Allocates @p count consecutive LDT entries from @p first on, as data of base 0 and limit 0. Returns the first. */
uint16_t allocate_selectors(unsigned count, unsigned first = 16)
{
    for(; count && first + count <= DPMI_LDT_ENTRIES; first++)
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
            set_descriptor(first + i, dpmi_descriptor_make(0, 0, false, client.big));
        }

        return static_cast<uint16_t>(first << 3 | 7);
    }

    return 0;
}

void free_selector(uint16_t selector)
{
    client.used[selector >> 3] = false;
    set_descriptor(selector >> 3, 0);
}

/** A 64 KiB 16-bit selector for real-mode segment @p segment, code or data. */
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

/**
 * The selector INT 21h AH=51h and 62h give for the PSP at real-mode segment @p segment: the client's own, the one it
 * set with AH=50h, or one made as INT 31h AX=0002h makes it, as Windows does for the PSPs DOS extenders make.
 */
uint16_t psp_selector_of(uint16_t segment)
{
    if(segment == client.current_psp && selector_valid(client.current_psp_sel)) return client.current_psp_sel;

    if(segment == base_of(client.psp_selector) >> 4) return client.psp_selector;

    auto found = client.segment_selectors.find(segment);

    if(found == client.segment_selectors.end())
    {
        const uint16_t made = segment_selector(segment, false);

        if(!made) return client.psp_selector;

        found = client.segment_selectors.emplace(segment, made).first;
    }

    return found->second;
}

// ----- The client's registers and stack

/** An offset register as the client's size of addresses uses it. */
uint32_t offset_register(uint32_t value) { return client.big ? value : value & 0xFFFF; }

uint16_t ax() { return static_cast<uint16_t>(client.context.eax); }

uint16_t bx() { return static_cast<uint16_t>(client.context.ebx); }

uint16_t cx() { return static_cast<uint16_t>(client.context.ecx); }

uint16_t dx() { return static_cast<uint16_t>(client.context.edx); }

uint16_t si() { return static_cast<uint16_t>(client.context.esi); }

uint16_t di() { return static_cast<uint16_t>(client.context.edi); }

uint8_t bl() { return static_cast<uint8_t>(client.context.ebx); }

void set16(uint32_t &reg, uint32_t value) { reg = (reg & 0xFFFF0000) | (value & 0xFFFF); }

/** Puts a 32-bit value in a register pair, as INT 31h gives them: @p high gets the high word, @p low the low one. */
void set_pair(uint32_t &high, uint32_t &low, uint32_t value)
{
    set16(high, value >> 16);
    set16(low, value);
}

uint32_t pair(uint32_t high, uint32_t low) { return (high & 0xFFFF) << 16 | (low & 0xFFFF); }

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
    set16(client.context.eax, error);
    set_carry(true);
}

bool stack_big() { return dpmi_descriptor_32bit(descriptor_of(client.context.ss)); }

uint32_t stack_top()
{ return base_of(client.context.ss) + (stack_big() ? client.context.esp : client.context.esp & 0xFFFF); }

/** Pushes a frame word or doubleword, as the client's size has them. */
void push(uint32_t value)
{
    dos64_dpmi_context &c    = client.context;
    const unsigned      size = client.big ? 4 : 2;

    if(stack_big())
        c.esp -= size;
    else
        c.esp = (c.esp & 0xFFFF0000) | ((c.esp - size) & 0xFFFF);

    if(client.big)
        write32(stack_top(), value);
    else
        write16(stack_top(), static_cast<uint16_t>(value));
}

uint32_t pop()
{
    dos64_dpmi_context &c     = client.context;
    const unsigned      size  = client.big ? 4 : 2;
    const uint32_t      value = client.big ? read32(stack_top()) : read16(stack_top());

    if(stack_big())
        c.esp += size;
    else
        c.esp = (c.esp & 0xFFFF0000) | ((c.esp + size) & 0xFFFF);

    return value;
}

/** Sends the client to @p handler as an interrupt would: its flags, CS and EIP on its stack. */
void interrupt_to(const FarPointer &handler)
{
    dos64_dpmi_context &c = client.context;

    push(c.eflags);
    push(c.cs);
    push(c.eip);
    c.cs  = handler.selector;
    c.eip = handler.offset;
    c.eflags &= ~FLAG_TF;
}

/** Returns as IRET does, keeping the arithmetic flags a default handler set. */
void interrupt_return()
{
    dos64_dpmi_context &c = client.context;

    c.eip                = pop();
    c.cs                 = static_cast<uint16_t>(pop());
    const uint32_t flags = pop();

    c.eflags = (flags & ~arithmetic_flags) | (c.eflags & arithmetic_flags);
}

bool is_default(const FarPointer &handler) { return handler.selector == client.host_cs; }

// ----- Real mode

/// The real time the emulated machine's time stands for: the client's time after it is the machine's to catch up.
int64_t synced_us = 0;

/// The hardware interrupts the client's handlers have taken, counted so that the time catches up one at a time.
uint64_t interrupts_taken = 0;

/// The most time the emulated machine catches up at once, in microseconds, after the VDM itself was held up.
constexpr int64_t catch_up_us = 100000;

/** The time the client ran natively since the emulated machine's time last moved on, in microseconds. */
int64_t client_time()
{
    const int64_t now = GetTicksUs();

    if(!synced_us || now <= synced_us) return 0;

    return now - synced_us < catch_up_us ? now - synced_us : catch_up_us;
}

/**
 * The emulated CPU's state, kept while the host borrows it. The time the emulated CPU then takes is the emulated
 * machine's own, which it keeps by itself: only the client's time before it is still owed to the machine after it.
 * Meanwhile the client's time starts again: a handler of the client's that runs nested, for a hardware interrupt or
 * a real-mode callback, and reaches a port, catches up only its own time, not the time owed from before, which
 * would otherwise be spent twice, and the machine's time would run ahead of the clock.
 */
struct SavedCpu
{
    CPU_Regs regs = cpu_regs;
    Segments segs = Segs;
    int64_t  owed = client_time();

    SavedCpu() { synced_us = GetTicksUs(); }

    SavedCpu(const SavedCpu &)            = delete;
    SavedCpu &operator=(const SavedCpu &) = delete;

    ~SavedCpu()
    {
        cpu_regs  = regs;
        Segs      = segs;
        synced_us = GetTicksUs() - owed;
    }
};

/**
 * Runs real-mode interrupt @p vector in the emulated CPU with the client's registers and DS and ES set to
 * @p ds_value and @p es_value.
 */
void reflect_with(uint8_t vector, uint16_t ds_value, uint16_t es_value)
{
    SavedCpu            saved;
    dos64_dpmi_context &c = client.context;

    reg_eax = c.eax;
    reg_ebx = c.ebx;
    reg_ecx = c.ecx;
    reg_edx = c.edx;
    reg_esi = c.esi;
    reg_edi = c.edi;
    reg_ebp = c.ebp;

    SegSet16(ds, ds_value);
    SegSet16(es, es_value);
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
}

/** Runs real-mode interrupt @p vector with the client's registers, as DPMI reflects one. */
void reflect(uint8_t vector)
{
    const dos64_dpmi_context &c = client.context;

    // DPMI passes no segments; selectors that stand for real-mode segments go as those, which 16-bit clients count on.
    reflect_with(vector, real_segment_of(c.ds), real_segment_of(c.es));
}

/** Spends @p cycles of the emulated machine's current millisecond, as if its CPU had run them. */
void spend_cycles(int32_t cycles)
{
    CPU_CycleLeft += CPU_Cycles - cycles;
    CPU_Cycles = 0;
}

/**
 * Moves the emulated machine's time on by @p us microseconds, the time the client ran natively: its cycles are spent
 * as if the emulated CPU had run them, and each millisecond they finish starts the next, with its timers. With
 * @p interrupts, the machine runs at each millisecond's start, and the time stops at the first interrupt the client
 * takes, as the client runs between two on the hardware: a program that waits for its tick count to reach a value
 * exactly, as DOOM does, would otherwise see it pass by. Without, they wait in the emulated PIC for the machine's next
 * run.
 *
 * @return the microseconds still to catch up, after an interrupt.
 */
int64_t advance_time(int64_t us, bool interrupts = true)
{
    const double   target = PIC_FullIndex() + static_cast<double>(us) / 1000.0;
    const uint64_t taken  = interrupts_taken;

    // Each pass ends a millisecond at most; the limit only guards against a clock that does not move.
    for(int64_t pass = 0; pass <= us / 1000 + 2; pass++)
    {
        const double now = PIC_FullIndex();

        if(now >= target) return 0;

        if(interrupts_taken != taken) return static_cast<int64_t>((target - now) * 1000.0);

        if(target < static_cast<double>(PIC_Ticks) + 1.0)
        {
            // It ends in this millisecond: spend its cycles, so that the events before it are due.
            spend_cycles(static_cast<int32_t>((target - now) * CPU_CycleMax));
            return 0;
        }

        // The millisecond is over: the next one starts, with its timers and the interrupts they raise.
        CPU_CycleLeft = 0;
        CPU_Cycles    = 0;

        if(interrupts)
            (void)CALLBACK_Idle();
        else
            TIMER_AddTick();
    }

    return 0;
}

/** Lets the emulated machine run its timers and interrupts, between the client's time slices. */
void idle()
{
    SavedCpu saved;

    SegSet16(ss, client.private_segment);
    reg_esp = reflection_stack;

    // The emulated machine's time goes on as the real time did while the client ran (D365): its timers, the PIT's
    // interrupts and the VGA's retrace, which the client may be waiting for, follow the clock and not only the
    // instructions the emulated CPU ran.
    // Inside a hardware interrupt's handler, the time goes on without another: the client would see two at once.
    saved.owed = advance_time(saved.owed, client.interrupt_depth == 0);
}

/**
 * Brings the emulated machine's time up to now before the client reaches its ports, as a client that polls one, such
 * as the VGA's status for the retrace or the PIT's counter, waits for that time to move on. Past the millisecond, the
 * machine runs, as between slices, while the client takes interrupts; while it has them off, as when it times
 * something with the PIT, or is in a hardware interrupt's handler, the time still goes on, and the interrupts wait for
 * the next run.
 */
void sync_time()
{
    const int64_t us = client_time();

    if(client.vif && !client.interrupt_depth && PIC_FullIndex() + static_cast<double>(us) / 1000.0 >= PIC_Ticks + 1.0)
    {
        idle();
        return;
    }

    (void)advance_time(us, false);
    synced_us = GetTicksUs();
}

/** INT 31h AX=0300h, 0301h and 0302h: real-mode code run with the registers of the structure at ES:(E)DI. */
void translate(uint16_t function)
{
    dos64_dpmi_context &c      = client.context;
    const uint32_t      call   = base_of(c.es) + offset_register(c.edi);
    const uint16_t      copies = cx();
    SavedCpu            saved;

    reg_edi = read32(call + 0);
    reg_esi = read32(call + 4);
    reg_ebp = read32(call + 8);
    reg_ebx = read32(call + 16);
    reg_edx = read32(call + 20);
    reg_ecx = read32(call + 24);
    reg_eax = read32(call + 28);
    SegSet16(es, read16(call + 34));
    SegSet16(ds, read16(call + 36));
    SegSet16(fs, read16(call + 38));
    SegSet16(gs, read16(call + 40));

    const uint16_t ss_value = read16(call + 48), sp_value = read16(call + 46);

    if(ss_value || sp_value)
    {
        SegSet16(ss, ss_value);
        reg_esp = sp_value;
    }
    else
    {
        SegSet16(ss, client.private_segment);
        reg_esp = reflection_stack;
    }

    // The words the client asks for, from its stack to the real-mode one.
    reg_sp = static_cast<uint16_t>(reg_sp - copies * 2);

    for(unsigned i = 0; i < copies; i++)
        real_writew(SegValue(ss), static_cast<uint16_t>(reg_sp + i * 2), read16(stack_top() + i * 2));

    reg_flags = (reg_flags & ~arithmetic_flags) | (read16(call + 32) & arithmetic_flags) | FLAG_IF;

    if(function == 0x0300)
        CALLBACK_RunRealInt(bl());
    else
    {
        if(function == 0x0302)
        {
            reg_sp = static_cast<uint16_t>(reg_sp - 2);
            real_writew(SegValue(ss), reg_sp, static_cast<uint16_t>(reg_flags));
        }

        CALLBACK_RunRealFar(read16(call + 44), read16(call + 42));
    }

    FillFlags();
    write32(call + 0, reg_edi);
    write32(call + 4, reg_esi);
    write32(call + 8, reg_ebp);
    write32(call + 16, reg_ebx);
    write32(call + 20, reg_edx);
    write32(call + 24, reg_ecx);
    write32(call + 28, reg_eax);
    write16(call + 32, static_cast<uint16_t>(reg_flags));
    write16(call + 34, SegValue(es));
    write16(call + 36, SegValue(ds));
    write16(call + 38, SegValue(fs));
    write16(call + 40, SegValue(gs));
}

// ----- INT 31h: descriptors

void descriptor_functions(uint16_t function)
{
    dos64_dpmi_context &c        = client.context;
    const uint16_t      selector = bx();

    // The functions that take a selector need one of the client's.
    if(function != 0x0000 && function != 0x0002 && function != 0x0003 && function < 0x000D && !selector_valid(selector))
    {
        fail(error_selector);
        return;
    }

    uint64_t descriptor = selector_valid(selector) ? descriptor_of(selector) : 0;

    switch(function)
    {
        case 0x0000:  // Allocate CX descriptors.
        {
            const uint16_t first = cx() ? allocate_selectors(cx()) : 0;

            if(!first)
                fail(error_unavailable);
            else
                set16(c.eax, first);
            break;
        }
        case 0x0001:  // Free descriptor BX.
            free_selector(selector);
            break;
        case 0x0002:  // Segment to descriptor.
        {
            auto found = client.segment_selectors.find(selector);

            if(found == client.segment_selectors.end())
            {
                const uint16_t made = segment_selector(selector, false);

                if(!made)
                {
                    fail(error_unavailable);
                    break;
                }

                found = client.segment_selectors.emplace(selector, made).first;
            }

            set16(c.eax, found->second);
            break;
        }
        case 0x0003:  // Selector increment.
            set16(c.eax, 8);
            break;
        case 0x0006:  // Get base.
            set_pair(c.ecx, c.edx, dpmi_descriptor_base(descriptor));
            break;
        case 0x0007:  // Set base.
        case 0x0008:  // Set limit.
        {
            uint32_t base  = dpmi_descriptor_base(descriptor);
            uint32_t limit = dpmi_descriptor_limit(descriptor);
            uint8_t  flags = static_cast<uint8_t>(descriptor >> 52) & 0xF;

            if(function == 0x0007)
                base = pair(c.ecx, c.edx);
            else
            {
                limit = pair(c.ecx, c.edx);

                // Above 1 MiB a limit counts pages, which must be whole.
                if(limit > 0xFFFFF && (limit & 0xFFF) != 0xFFF)
                {
                    fail(error_value);
                    break;
                }

                flags = static_cast<uint8_t>(limit > 0xFFFFF ? flags | 0x8 : flags & ~0x8);
            }

            const uint32_t stored = flags & 0x8 ? limit >> 12 : limit;
            const uint64_t made   = (descriptor & 0x0000FF0000000000ULL) | (stored & 0xFFFF) |
                                    static_cast<uint64_t>(base & 0xFFFFFF) << 16 |
                                    static_cast<uint64_t>((stored >> 16) & 0xF) << 48 |
                                    static_cast<uint64_t>(flags) << 52 | static_cast<uint64_t>(base >> 24) << 56;

            if(!set_descriptor(selector >> 3, made)) fail(error_value);
            break;
        }
        case 0x0009:  // Set access rights: CL the access byte, CH's high nibble G, D/B and AVL.
        {
            const uint64_t made = (descriptor & ~0x00F0FF0000000000ULL) | static_cast<uint64_t>(c.ecx & 0xFF) << 40 |
                                  static_cast<uint64_t>((c.ecx >> 12) & 0xF) << 52;

            if(!set_descriptor(selector >> 3, made)) fail(error_value);
            break;
        }
        case 0x000A:  // Create a data alias of a code descriptor.
        {
            const uint16_t alias = allocate_selectors(1);

            if(!alias)
            {
                fail(error_unavailable);
                break;
            }

            // Writable data, accessed: type 3.
            set_descriptor(alias >> 3, (descriptor & ~0x00000F0000000000ULL) | 0x0000030000000000ULL);
            set16(c.eax, alias);
            break;
        }
        case 0x000B:  // Get descriptor into ES:(E)DI.
        {
            const uint32_t to = base_of(c.es) + offset_register(c.edi);

            std::memcpy(linear(to), &descriptor, sizeof(descriptor));
            break;
        }
        case 0x000C:  // Set descriptor from ES:(E)DI.
        {
            uint64_t from;

            std::memcpy(&from, linear(base_of(c.es) + offset_register(c.edi)), sizeof(from));

            if(!set_descriptor(selector >> 3, from)) fail(error_value);
            break;
        }
        case 0x000E:  // Get multiple descriptors: CX entries at ES:(E)DI, each a selector then its descriptor.
        case 0x000F:  // Set them.
        {
            const uint32_t list  = base_of(c.es) + offset_register(c.edi);
            const uint16_t count = cx();

            for(uint16_t i = 0; i < count; i++)
            {
                const uint32_t entry = list + i * 10u;
                const uint16_t one   = read16(entry);
                uint64_t       value = 0;

                if(!selector_valid(one))
                {
                    fail(error_selector);
                    set16(c.ecx, i);
                    return;
                }

                if(function == 0x000E)
                {
                    value = descriptor_of(one);
                    std::memcpy(linear(entry + 2), &value, sizeof(value));
                    continue;
                }

                std::memcpy(&value, linear(entry + 2), sizeof(value));

                if(!set_descriptor(one >> 3, value))
                {
                    fail(error_value);
                    set16(c.ecx, i);
                    return;
                }
            }
            break;
        }
        case 0x000D:  // Allocate a specific descriptor of the first 16.
        {
            const unsigned index = selector >> 3;

            if(index >= 16 || client.used[index] || !allocate_selectors(1, index)) fail(error_unavailable);
            break;
        }
        default:
            fail(error_unsupported);
            break;
    }
}

// ----- INT 31h: DOS memory

/** Sets the limits of the selectors that cover @p paragraphs paragraphs of a DOS block from @p first on. */
void cover(uint16_t first, uint16_t segment, uint32_t paragraphs, uint16_t count)
{
    const uint32_t bytes = paragraphs * 16;

    for(uint16_t i = 0; i < count; i++)
    {
        const uint32_t offset = i * 0x10000u;
        const uint32_t left   = bytes > offset ? bytes - offset : 1;
        const uint32_t limit  = (left > 0x10000 ? 0x10000 : left) - 1;

        set_descriptor((first >> 3) + i, dpmi_descriptor_make(segment * 16u + offset, limit, false, false));
    }
}

void dos_memory_functions(uint16_t function)
{
    dos64_dpmi_context &c = client.context;

    switch(function)
    {
        case 0x0100:  // Allocate BX paragraphs: AX the segment, DX the selector.
        {
            uint16_t       segment = 0, blocks = bx();
            const uint16_t count = static_cast<uint16_t>((bx() + 0xFFFu) / 0x1000);

            if(!DOS_AllocateMemory(&segment, &blocks))
            {
                set16(c.ebx, blocks);
                fail(8);  // Insufficient memory, with the largest block in BX.
                break;
            }

            const uint16_t first = allocate_selectors(count ? count : 1);

            if(!first)
            {
                DOS_FreeMemory(segment);
                fail(error_unavailable);
                break;
            }

            cover(first, segment, bx(), count ? count : 1);
            client.dos_blocks[first] = DosBlock{segment, static_cast<uint16_t>(count ? count : 1)};
            set16(c.eax, segment);
            set16(c.edx, first);
            break;
        }
        case 0x0101:  // Free the block of selector DX.
        case 0x0102:  // Resize it to BX paragraphs.
        {
            const auto found = client.dos_blocks.find(dx());

            if(found == client.dos_blocks.end())
            {
                fail(error_selector);
                break;
            }

            DosBlock &block = found->second;

            if(function == 0x0101)
            {
                DOS_FreeMemory(block.segment);

                for(uint16_t i = 0; i < block.selectors; i++) free_selector(static_cast<uint16_t>(dx() + i * 8));

                client.dos_blocks.erase(found);
                break;
            }

            uint16_t blocks = bx();

            // More paragraphs than its selectors cover cannot be given.
            if((bx() + 0xFFFu) / 0x1000 > block.selectors || !DOS_ResizeMemory(block.segment, &blocks))
            {
                set16(c.ebx, blocks);
                fail(8);
                break;
            }

            cover(dx(), block.segment, bx(), block.selectors);
            break;
        }
        default:
            fail(error_unsupported);
            break;
    }
}

// ----- INT 31h: extended memory

uint32_t page_round(uint32_t bytes) { return (bytes + 0xFFF) & ~0xFFFu; }

/** Allocates @p size bytes shown at a new linear address. Returns the block's handle, or 0. */
/**
 * Allocates @p size bytes shown at linear address @p at, page-aligned, or wherever there is room when 0. Returns the
 * block's handle, or 0.
 */
uint32_t allocate_block(uint32_t size, uint32_t at = 0)
{
    const uint32_t bytes = page_round(size ? size : 1);

    if(!at) at = client.next_linear;

    // Above the guest RAM's place and below the host's, and clear of the other blocks.
    if(at < memory_linear || bytes > lfb_start - at) return 0;

    for(const Block &block : client.blocks)
        if(block.memory && at < block.linear + block.size && at + bytes > block.linear) return 0;

    void *memory = dos64_allocate(bytes, DOS64_MEMORY_ZERO);

    if(DOS64_FAILED(memory)) return 0;

    if(dos64_map_low(memory, at) < 0)
    {
        dos64_free(memory);
        return 0;
    }

    client.blocks.push_back(Block{memory, at, bytes});

    if(at + bytes > client.next_linear) client.next_linear = at + bytes;

    return static_cast<uint32_t>(client.blocks.size());
}

/**
 * Moves block @p handle into a new one of @p size bytes, its contents kept as far as they fit: DPMI lets a resized
 * block move. Returns the new handle, or 0 with the old block as it was.
 */
uint32_t resize_block(uint32_t handle, uint32_t size)
{
    const Block    old   = client.blocks[handle - 1];
    const uint32_t moved = allocate_block(size);

    if(!moved) return 0;

    const Block &block = client.blocks[moved - 1];

    std::memcpy(linear(block.linear), linear(old.linear), old.size < block.size ? old.size : block.size);
    dos64_free(old.memory);
    client.blocks[handle - 1] = Block{};
    return moved;
}

Block *block_of(uint32_t handle)
{
    if(!handle || handle > client.blocks.size() || !client.blocks[handle - 1].memory) return nullptr;

    return &client.blocks[handle - 1];
}

void free_block(Block &block)
{
    dos64_free(block.memory);
    block = Block{};
}

/**
 * The most a client may allocate now: what DOS64 has free, less what DOS64 and the VDM keep for themselves and the
 * page tables that showing the block at its linear address takes, and no more than the linear addresses left. A client
 * told of all that DOS64 had free asked for it, could not be given it, and asked again a page less each time, each
 * try clearing hundreds of megabytes: CACHECHK hung for minutes before its first line.
 */
uint32_t largest_free()
{
    constexpr int64_t page = 4096, table_span = 512 * page, least_kept = 16 << 20;
    const int64_t     free = dos64_query(nullptr);

    if(free <= 0) return 0;

    const int64_t kept      = free / 16 > least_kept ? free / 16 : least_kept;
    const int64_t available = free - kept;

    // The block's own pages and its alias below 4 GiB each take a page table for every 2 MiB, and a few more above.
    const int64_t tables = 2 * ((available + table_span - 1) / table_span) * page + 4 * page;
    int64_t       bytes  = available > tables ? available - tables : 0;
    const int64_t room   = client.next_linear < lfb_start ? lfb_start - client.next_linear : 0;

    if(bytes > room) bytes = room;

    if(bytes > 0x7FFFF000) bytes = 0x7FFFF000;

    return static_cast<uint32_t>(bytes & ~(page - 1));
}

void memory_functions(uint16_t function)
{
    dos64_dpmi_context &c = client.context;

    switch(function)
    {
        case 0x0500:  // Free memory information at ES:(E)DI.
        {
            const uint32_t to    = base_of(c.es) + offset_register(c.edi);
            const uint32_t bytes = largest_free();
            const uint32_t pages = bytes / 4096;

            std::memset(linear(to), 0xFF, 48);
            write32(to + 0x00, bytes);
            write32(to + 0x04, pages);
            write32(to + 0x08, pages);
            write32(to + 0x0C, (host_linear - client.next_linear) / 4096);
            write32(to + 0x10, pages);
            write32(to + 0x14, pages);
            write32(to + 0x18, pages);
            write32(to + 0x1C, (host_linear - client.next_linear) / 4096);
            write32(to + 0x20, 0);
            break;
        }
        case 0x0501:  // Allocate BX:CX bytes: BX:CX the linear address, SI:DI the handle.
        {
            const uint32_t handle = allocate_block(pair(c.ebx, c.ecx));

            if(!handle)
            {
                fail(error_memory);
                break;
            }

            set_pair(c.ebx, c.ecx, client.blocks[handle - 1].linear);
            set_pair(c.esi, c.edi, handle);
            break;
        }
        case 0x0502:  // Free the block of handle SI:DI.
        {
            Block *block = block_of(pair(c.esi, c.edi));

            if(!block)
                fail(error_handle);
            else
                free_block(*block);
            break;
        }
        case 0x0503:  // Resize it to BX:CX bytes: it may move; BX:CX and SI:DI as for 0501h.
        {
            Block *block = block_of(pair(c.esi, c.edi));

            if(!block)
            {
                fail(error_handle);
                break;
            }

            const uint32_t handle = resize_block(pair(c.esi, c.edi), pair(c.ebx, c.ecx));

            if(!handle)
            {
                fail(error_memory);
                break;
            }

            set_pair(c.ebx, c.ecx, client.blocks[handle - 1].linear);
            set_pair(c.esi, c.edi, handle);
            break;
        }
        case 0x0504:  // DPMI 1.0: allocate ECX bytes at EBX, page-aligned, or anywhere with 0: EBX and ESI back.
        {
            if(!c.ecx)
            {
                fail(error_value);
                break;
            }

            if(c.ebx & 0xFFF)
            {
                fail(error_address);
                break;
            }

            // Pages are always committed, and zeroed.
            const uint32_t handle = allocate_block(c.ecx, c.ebx);

            if(!handle)
            {
                fail(c.ebx ? error_linear : error_memory);
                break;
            }

            c.ebx = client.blocks[handle - 1].linear;
            c.esi = handle;
            break;
        }
        case 0x0505:  // DPMI 1.0: resize block ESI to ECX bytes, updating the EDI selectors at ES:EBX with EDX bit 1.
        {
            Block *block = block_of(c.esi);

            if(!block)
            {
                fail(error_handle);
                break;
            }

            if(!c.ecx)
            {
                fail(error_value);
                break;
            }

            const uint32_t old_base = block->linear, old_size = block->size;
            const uint32_t list = base_of(c.es) + c.ebx, count = c.edi;
            const uint32_t handle = resize_block(c.esi, c.ecx);

            if(!handle)
            {
                fail(error_memory);
                break;
            }

            const uint32_t new_base = client.blocks[handle - 1].linear;

            // The segments the client lists that lie in the block follow it.
            if(c.edx & 2)
                for(uint32_t i = 0; i < count; i++)
                {
                    const uint16_t one = read16(list + i * 2);

                    if(!selector_valid(one)) continue;

                    const uint64_t d    = descriptor_of(one);
                    const uint32_t base = dpmi_descriptor_base(d);

                    if(base < old_base || base >= old_base + old_size) continue;

                    const uint32_t moved = base - old_base + new_base;

                    set_descriptor(one >> 3, (d & 0x00FFFF000000FFFFULL) |
                                                 static_cast<uint64_t>(moved & 0xFFFFFF) << 16 |
                                                 static_cast<uint64_t>(moved >> 24) << 56);
                }

            c.ebx = new_base;
            c.esi = handle;
            break;
        }
        case 0x0506:  // DPMI 1.0: page attributes of ECX pages from offset EBX of block ESI, words at ES:EDX.
        case 0x0507:  // Set them: every page stays committed and writable.
        {
            Block         *block = block_of(c.esi);
            const uint32_t first = c.ebx & ~0xFFFu, pages = c.ecx;

            if(!block)
            {
                fail(error_handle);
                break;
            }

            if(first >= block->size || pages > (block->size - first) / 4096)
            {
                fail(error_address);
                break;
            }

            if(function == 0x0506)
                for(uint32_t i = 0; i < pages; i++)
                    write16(base_of(c.es) + c.edx + i * 2, 0x0009);  // Committed, read/write.
            break;
        }
        case 0x050A:  // DPMI 1.0: the size (SI:DI) and base (BX:CX) of block SI:DI.
        {
            Block *block = block_of(pair(c.esi, c.edi));

            if(!block)
            {
                fail(error_handle);
                break;
            }

            set_pair(c.esi, c.edi, block->size);
            set_pair(c.ebx, c.ecx, block->linear);
            break;
        }
        case 0x050B:  // DPMI 1.0: memory information, 128 bytes at ES:(E)DI.
        {
            const uint32_t to    = base_of(c.es) + offset_register(c.edi);
            const uint32_t bytes = largest_free();
            uint32_t       used  = 0;

            for(const Block &block : client.blocks)
                if(block.memory) used += block.size;

            // Every page is committed and locked, so physical and virtual memory are the same, and the host's,
            // the VDM's and this client's are counted alike: the client's own blocks, and what DOS64 has left.
            std::memset(linear(to), 0, 128);
            write32(to + 0x00, used);
            write32(to + 0x04, used);
            write32(to + 0x08, bytes);
            write32(to + 0x0C, used);
            write32(to + 0x10, bytes);
            write32(to + 0x14, used);
            write32(to + 0x18, bytes);
            write32(to + 0x1C, used);
            write32(to + 0x20, used + bytes);
            write32(to + 0x24, lfb_start - 1);
            write32(to + 0x28, bytes);
            write32(to + 0x2C, 4096);
            write32(to + 0x30, 4096);
            break;
        }
        default:
            fail(error_unsupported);
            break;
    }
}

// ----- Hardware interrupts

/** Points real-mode vector @p vector to the host's callback, which takes the interrupt up, or puts it back. */
void hook_real_mode(uint8_t vector, bool hook)
{
    uint32_t &original = client.original_vectors[vector];

    // A vector a client this one runs below hooked stays as it is.
    if(!hook && client.inherited_vectors[vector]) return;

    if(hook && !original)
    {
        original = static_cast<uint32_t>(mem_readw(vector * 4u + 2)) << 16 | mem_readw(vector * 4u);
        mem_writew(vector * 4u, RealOffset(CALLBACK_RealPointer(interrupt_callbacks[vector])));
        mem_writew(vector * 4u + 2, RealSegment(CALLBACK_RealPointer(interrupt_callbacks[vector])));
    }
    else if(!hook && original)
    {
        mem_writew(vector * 4u, static_cast<uint16_t>(original));
        mem_writew(vector * 4u + 2, static_cast<uint16_t>(original >> 16));
        original = 0;
    }
}

void run_client();

/**
 * Real mode took interrupt @p vector, which the client handles: its handler runs, nested, on the host's interrupt
 * stack, and returns with IRET to the host, which then lets real mode go on from the interrupt.
 */
Bitu interrupt_up(uint8_t vector)
{
    if(!client.active || !client.original_vectors[vector]) return CBRET_NONE;

    SavedCpu                 cpu;
    const dos64_dpmi_context saved     = client.context;
    const bool               saved_vif = client.vif;
    dos64_dpmi_context      &c         = client.context;
    const FarPointer         handler   = client.vectors[vector];

    interrupts_taken++;

    if(!client.interrupt_depth++)
    {
        c.ss  = client.host_ss;
        c.esp = interrupt_stack;
    }

    push(c.eflags);
    push(client.host_cs);
    push(stub_interrupt_done);
    c.cs  = handler.selector;
    c.eip = handler.offset;
    c.eflags &= ~FLAG_TF;
    client.vif = false;

    run_client();

    client.interrupt_depth--;
    client.context       = saved;
    client.vif           = saved_vif;
    client.callback_done = false;
    return CBRET_NONE;
}

template <unsigned N>
Bitu interrupt_entry()
{ return interrupt_up(static_cast<uint8_t>(N)); }

template <unsigned... N>
constexpr std::array<Bitu (*)(), sizeof...(N)> interrupt_entries(std::integer_sequence<unsigned, N...>)
{ return {&interrupt_entry<N>...}; }

// ----- INT 31h: shared memory

/** Lets shared block @p index go, when its last user frees it. */
void unshare(uint32_t index)
{
    SharedBlock &block = shared_blocks[index];

    if(--block.uses) return;

    if(block.memory) dos64_free(block.memory);

    block = SharedBlock{};
}

/** INT 31h AX=0D00h: the block named in the request structure, made by the first client that asks for it. */
void share(dos64_dpmi_context &c)
{
    const uint32_t request       = base_of(c.es) + offset_register(c.edi);
    const uint16_t name_selector = read16(request + 0x14);
    const uint32_t name_offset   = read32(request + 0x10);

    if(!selector_valid(name_selector))
    {
        fail(error_selector);
        return;
    }

    const char  *text   = reinterpret_cast<const char *>(linear(base_of(name_selector) + name_offset));
    const char  *end    = static_cast<const char *>(std::memchr(text, '\0', shared_name));
    const size_t length = end ? static_cast<size_t>(end - text) : shared_name;

    if(length == shared_name)
    {
        fail(error_value);
        return;
    }

    const std::string name(text, length);
    uint32_t          index = 0;

    while(index < shared_blocks.size() && !(shared_blocks[index].uses && shared_blocks[index].name == name)) index++;

    if(index == shared_blocks.size())
    {
        // The first allocation sets the size; its pages are zeroed, the first paragraph with them.
        const uint32_t size  = read32(request);
        const uint32_t bytes = page_round(size);
        SharedBlock    block{name, nullptr, next_shared, size, 0};

        if(bytes)
        {
            if(bytes > host_linear - next_shared)
            {
                fail(error_linear);
                return;
            }

            void *memory = dos64_allocate(bytes, DOS64_MEMORY_ZERO);

            if(DOS64_FAILED(memory) || dos64_map_low(memory, next_shared) < 0)
            {
                if(!DOS64_FAILED(memory)) dos64_free(memory);

                fail(error_memory);
                return;
            }

            block.memory = memory;
            next_shared += bytes;
        }

        index = 0;

        while(index < shared_blocks.size() && shared_blocks[index].uses) index++;

        if(index == shared_blocks.size())
            shared_blocks.push_back(block);
        else
            shared_blocks[index] = block;
    }

    SharedBlock &block = shared_blocks[index];

    block.uses++;
    client.shared_handles.push_back(index + 1);
    write32(request + 0x04, block.size);
    write32(request + 0x08, static_cast<uint32_t>(client.shared_handles.size()));
    write32(request + 0x0C, block.linear);
}

// ----- INT 31h

void raw_to_real();
void terminate(uint8_t code);

void int31()
{
    dos64_dpmi_context &c        = client.context;
    const uint16_t      function = ax();

    set_carry(false);

    if(function <= 0x000F)
    {
        descriptor_functions(function);
        return;
    }

    if(function >= 0x0100 && function <= 0x0102)
    {
        dos_memory_functions(function);
        return;
    }

    if(function >= 0x0500 && function <= 0x050B)
    {
        memory_functions(function);
        return;
    }

    switch(function)
    {
        case 0x0200:  // Get the real-mode vector BL: CX:DX.
            set16(c.ecx, mem_readw(bl() * 4u + 2));
            set16(c.edx, mem_readw(bl() * 4u));
            break;
        case 0x0201:  // Set it.
            mem_writew(bl() * 4u, dx());
            mem_writew(bl() * 4u + 2, cx());
            break;
        case 0x0202:  // Get the exception handler BL: CX:(E)DX.
        case 0x0204:  // Get the protected-mode interrupt handler BL.
        case 0x0210:  // DPMI 1.0: get the extended exception handler for protected mode, which is the same one.
        case 0x0211:  // DPMI 1.0: get the one for exceptions in real mode.
        {
            if(function != 0x0204 && bl() >= 32)
            {
                fail(error_value);
                break;
            }

            const FarPointer &handler = function == 0x0204   ? client.vectors[bl()]
                                        : function == 0x0211 ? client.real_exceptions[bl()]
                                                             : client.exceptions[bl()];

            set16(c.ecx, handler.selector);
            c.edx = client.big ? handler.offset : (c.edx & 0xFFFF0000) | (handler.offset & 0xFFFF);
            break;
        }
        case 0x0203:  // Set the exception handler BL to CX:(E)DX.
        case 0x0205:  // Set the protected-mode interrupt handler BL.
        case 0x0212:  // DPMI 1.0: set the extended exception handler for protected mode: every frame is expanded.
        case 0x0213:  // DPMI 1.0: set the one for real mode, whose exceptions the emulated CPU never gives up.
        {
            if((function != 0x0205 && bl() >= 32) || (!selector_valid(cx()) && cx() != client.host_cs))
            {
                fail(function != 0x0205 && bl() >= 32 ? error_value : error_selector);
                break;
            }

            FarPointer &handler = function == 0x0205   ? client.vectors[bl()]
                                  : function == 0x0213 ? client.real_exceptions[bl()]
                                                       : client.exceptions[bl()];

            handler = FarPointer{cx(), offset_register(c.edx)};

            if(function == 0x0205 && reflected_up(bl())) hook_real_mode(bl(), !is_default(handler));
            break;
        }
        case 0x0300:  // Simulate a real-mode interrupt.
        case 0x0301:  // Call a real-mode procedure that returns with RETF.
        case 0x0302:  // Or with IRET.
            translate(function);
            break;
        case 0x0303:  // Allocate a real-mode callback to DS:(E)SI with the structure at ES:(E)DI: CX:DX its address.
        {
            unsigned i = 0;

            while(i < real_callbacks && client.callbacks[i].used) i++;

            if(i == real_callbacks)
            {
                fail(error_callbacks);
                break;
            }

            client.callbacks[i] = RealCallback{
                true, FarPointer{c.ds, offset_register(c.esi)},
                 FarPointer{c.es, offset_register(c.edi)}
            };
            set16(c.ecx, RealSegment(CALLBACK_RealPointer(callback_numbers[i])));
            set16(c.edx, RealOffset(CALLBACK_RealPointer(callback_numbers[i])));
            break;
        }
        case 0x0304:  // Free the real-mode callback at CX:DX.
        {
            unsigned i = 0;

            while(i < real_callbacks &&
                  !(client.callbacks[i].used && CALLBACK_RealPointer(callback_numbers[i]) == RealMake(cx(), dx())))
                i++;

            if(i == real_callbacks)
                fail(error_callback);
            else
                client.callbacks[i] = RealCallback{};
            break;
        }
        case 0x0305:  // State save and restore: nothing to keep.
            set16(c.eax, 0);
            set16(c.ebx, RealSegment(CALLBACK_RealPointer(retf_callback)));
            set16(c.ecx, RealOffset(CALLBACK_RealPointer(retf_callback)));
            set16(c.esi, client.host_cs);
            c.edi = client.big ? stub_state : (c.edi & 0xFFFF0000) | stub_state;
            break;
        case 0x0306:  // Raw mode switch addresses.
            set16(c.ebx, RealSegment(CALLBACK_RealPointer(raw_callback)));
            set16(c.ecx, RealOffset(CALLBACK_RealPointer(raw_callback)));
            set16(c.esi, client.host_cs);
            c.edi = client.big ? stub_raw_switch : (c.edi & 0xFFFF0000) | stub_raw_switch;
            break;
        case 0x0400:  // Get version.
            set16(c.eax, version);
            set16(c.ebx, 0x0001);                 // 32-bit; reflection in V86 mode, as it looks (D105); no paging.
            c.ecx = (c.ecx & 0xFFFFFF00) | 0x04;  // A 486 at least.
            set16(c.edx, 0x0870);                 // The PICs' bases: 08h and 70h.
            break;
        case 0x0401:  // DPMI 1.0: capabilities, and the host's version and name at ES:(E)DI.
        {
            const uint32_t to = base_of(c.es) + offset_register(c.edi);

            set16(c.eax, 0x0010);  // Committed pages are zeroed: demand zero-fill.
            set16(c.ecx, 0);
            set16(c.edx, 0);
            linear(to)[0] = 1;
            linear(to)[1] = 0;
            std::memcpy(linear(to + 2), "DOS64", 6);
            break;
        }
        case 0x0600:  // Lock and unlock: all memory stays in.
        case 0x0601:
        case 0x0602:
        case 0x0603:
        case 0x0702:  // Paging candidates and discards: nothing is paged.
        case 0x0703:
            break;
        case 0x0604:  // Page size.
            set_pair(c.ebx, c.ecx, 4096);
            break;
        case 0x0800:  // Physical address mapping: BX:CX for SI:DI bytes at physical BX:CX.
        {
            const uint64_t physical = pair(c.ebx, c.ecx), size = pair(c.esi, c.edi);

            // The guest RAM, conventional and extended memory as XMS gives it out, is where it is (D098), and so is
            // the linear framebuffer, whose accesses the emulated CPU carries out (D101): the linear address is the
            // physical one.
            const bool low = physical + size <= static_cast<uint64_t>(MEM_TotalPages()) * 4096;
            const bool lfb = physical >= lfb_start && physical + size <= lfb_end;

            if(!low && !lfb) fail(error_value);
            break;
        }
        case 0x0C00:  // DPMI 1.0: a resident service provider's descriptors and callbacks, 40 bytes at ES:(E)DI.
        {
            const uint32_t from  = base_of(c.es) + offset_register(c.edi);
            bool           valid = true;

            for(uint32_t offset : {0x00u, 0x08u, 0x14u, 0x1Cu})
            {
                uint64_t d;

                std::memcpy(&d, linear(from + offset), sizeof(d));
                valid = valid && (d == 0 || dpmi_descriptor_allowed(d));
            }

            if(!valid)
            {
                fail(error_value);
                break;
            }

            // Kept, but never called: the VDM ends with the program, so no later client runs in it.
            std::memcpy(client.service.data(), linear(from), client.service.size());
            break;
        }
        case 0x0C01:  // DPMI 1.0: terminate and stay resident with code BL, keeping DX paragraphs of DOS memory.
            client.resident            = true;
            client.resident_paragraphs = dx();
            terminate(bl());
            break;
        case 0x0D00:  // DPMI 1.0: allocate shared memory, as the request structure at ES:(E)DI asks.
            share(c);
            break;
        case 0x0D01:  // DPMI 1.0: free shared memory handle SI:DI.
        {
            const uint32_t handle = pair(c.esi, c.edi);

            if(!handle || handle > client.shared_handles.size() || !client.shared_handles[handle - 1])
            {
                fail(error_handle);
                break;
            }

            unshare(client.shared_handles[handle - 1] - 1);
            client.shared_handles[handle - 1] = 0;
            break;
        }
        case 0x0D02:  // DPMI 1.0: serialize on shared memory SI:DI: no other client can hold it.
        case 0x0D03:  // DPMI 1.0: free the serialization.
        {
            const uint32_t handle = pair(c.esi, c.edi);
            const unsigned kind   = (dx() & (function == 0x0D02 ? 2 : 1)) ? 1 : 0;  // 1 for shared.

            if(!handle || handle > client.shared_handles.size() || !client.shared_handles[handle - 1])
            {
                fail(error_handle);
                break;
            }

            if(function == 0x0D02)
                client.serializations[kind]++;
            else if(!client.serializations[kind])
                fail(0x8002);  // Invalid state: not held.
            else
                client.serializations[kind]--;
            break;
        }
        case 0x0801:  // Free a physical address mapping: nothing was mapped.
            break;
        case 0x0E00:  // Coprocessor status: a 486's, enabled, not emulated.
            set16(c.eax, 0x0045);
            break;
        case 0x0E01:  // Set emulation: the processor has a coprocessor; the client's own emulation is not taken up.
            break;
        case 0x0900:  // Disable virtual interrupts: AL the old state.
        case 0x0901:  // Enable them.
        case 0x0902:  // Get their state.
        {
            const bool old = client.vif;

            if(function != 0x0902) client.vif = function == 0x0901;

            c.eax = (c.eax & 0xFFFFFF00) | (old ? 1 : 0);
            break;
        }
        case 0x0B00:  // Debug watchpoints: none can be set.
            fail(error_breakpoints);
            break;
        case 0x0B01:  // Clear watchpoint BX, get its state, reset it: no handle is valid.
        case 0x0B02:
        case 0x0B03:
            fail(error_handle);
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

/** Runs the real-mode handler a hooked vector had, with the client's registers, as an interrupt. */
void call_original(uint8_t vector)
{
    SavedCpu            saved;
    dos64_dpmi_context &c        = client.context;
    const uint32_t      original = client.original_vectors[vector];

    reg_eax = c.eax;
    reg_ebx = c.ebx;
    reg_ecx = c.ecx;
    reg_edx = c.edx;
    reg_esi = c.esi;
    reg_edi = c.edi;
    reg_ebp = c.ebp;
    SegSet16(ds, real_segment_of(c.ds));
    SegSet16(es, real_segment_of(c.es));
    SegSet16(ss, client.private_segment);
    reg_esp   = reflection_stack - 2;
    reg_flags = (reg_flags & ~arithmetic_flags) | (c.eflags & arithmetic_flags) | FLAG_IF;
    real_writew(client.private_segment, reg_sp, static_cast<uint16_t>(reg_flags));

    CALLBACK_RunRealFar(static_cast<uint16_t>(original >> 16), static_cast<uint16_t>(original));

    FillFlags();
    c.eax    = reg_eax;
    c.ebx    = reg_ebx;
    c.ecx    = reg_ecx;
    c.edx    = reg_edx;
    c.esi    = reg_esi;
    c.edi    = reg_edi;
    c.ebp    = reg_ebp;
    c.eflags = (c.eflags & ~arithmetic_flags) | (reg_flags & arithmetic_flags);
}

// ----- DOS translation: INT 21h for 32-bit clients, as Windows and HDPMI give it

/** The transfer buffer's real-mode segment, in the client's private area. */
uint16_t transfer_segment() { return static_cast<uint16_t>(client.private_segment + transfer_start); }

uint8_t *transfer(uint32_t offset) { return linear(transfer_segment() * 16u + offset); }

/** A client's address: @p selector's base plus a 32-bit offset. */
uint32_t client_address(uint16_t selector, uint32_t offset) { return base_of(selector) + offset; }

/** Copies the string at @p from, its NUL included, to the transfer buffer at @p to, cut to @p size bytes. */
void string_in(uint32_t from, uint32_t to, uint32_t size)
{
    uint32_t n = 0;

    while(n + 1 < size && *linear(from + n))
    {
        *transfer(to + n) = *linear(from + n);
        n++;
    }

    *transfer(to + n) = 0;
}

void bytes_in(uint32_t from, uint32_t to, uint32_t size) { std::memcpy(transfer(to), linear(from), size); }

void bytes_out(uint32_t from, uint32_t to, uint32_t size) { std::memcpy(linear(to), transfer(from), size); }

bool carry() { return (client.context.eflags & FLAG_CF) != 0; }

/** Runs INT 21h in real mode with DS and ES at the transfer buffer. */
void dos_call() { reflect_with(0x21, transfer_segment(), transfer_segment()); }

/** INT 21h AH=09h: the string at DS:EDX up to '$', a buffer's worth at a time. */
void dos_print(uint32_t from)
{
    for(;;)
    {
        uint32_t n   = 0;
        bool     end = false;

        while(n + 1 < transfer_size && !end)
        {
            *transfer(n) = *linear(from + n);
            end          = *transfer(n++) == '$';
        }

        if(!end) *transfer(n) = '$';

        set16(client.context.edx, 0);
        dos_call();

        if(end) return;

        from += n;
    }
}

/** INT 21h AH=3Fh and 40h: ECX bytes read to or written from DS:EDX, a buffer's worth at a time; EAX the bytes. */
void dos_read_write(bool write, uint32_t at)
{
    dos64_dpmi_context &c     = client.context;
    const uint32_t      eax   = c.eax;
    uint32_t            left  = c.ecx;
    uint32_t            total = 0;

    // Writing no bytes truncates the file.
    do
    {
        const uint32_t chunk = left < transfer_dta ? left : transfer_dta;

        if(write) bytes_in(at + total, 0, chunk);

        c.eax = eax;
        c.ecx = chunk;
        c.edx = 0;
        dos_call();

        if(carry())
        {
            // An error after some bytes ends the call with them, as a short count.
            if(total) set_carry(false);
            break;
        }

        const uint32_t done = static_cast<uint16_t>(c.eax);

        if(!write) bytes_out(0, at + total, done);

        total += done;
        left -= done;

        if(done < chunk) break;
    } while(left);

    if(!carry()) c.eax = total;
}

/** INT 21h AH=4Eh and 4Fh, and AX=714Eh's start: a find with the client's DTA copied to and from the real one. */
void dos_find(bool first, uint32_t filespec)
{
    const RealPt   old = dos.dta();
    const uint32_t dta = client_address(client.dta.selector, client.dta.offset);

    if(first)
    {
        string_in(filespec, 0, transfer_dta);
        set16(client.context.edx, 0);
    }
    else
        bytes_in(dta, transfer_dta, 43);

    dos.dta(RealMake(transfer_segment(), static_cast<uint16_t>(transfer_dta)));
    dos_call();
    dos.dta(old);

    if(!carry()) bytes_out(transfer_dta, dta, 43);
}

/**
 * INT 21h AX=4B00h: runs the program named at DS:EDX with the 32-bit parameter block at ES:EBX: the environment's
 * selector, then the command tail's and the two FCBs' 48-bit pointers. The block DOS gets is built in the buffer.
 */
void dos_exec(uint32_t name, uint32_t block)
{
    dos64_dpmi_context &c        = client.context;
    constexpr uint32_t  real     = 0x1000;  // DOS's parameter block, then the tail and the FCBs it points to.
    const uint16_t      segment  = transfer_segment();
    const uint16_t      env      = read16(block);
    const uint32_t      tail     = client_address(read16(block + 6), read32(block + 2));
    const uint32_t      fcb1     = client_address(read16(block + 12), read32(block + 8));
    const uint32_t      fcb2     = client_address(read16(block + 18), read32(block + 14));
    const uint16_t      env_real = env ? real_segment_of(env) : 0;

    string_in(name, 0, real);
    bytes_in(tail, real + 0x20, 128);
    bytes_in(fcb1, real + 0xA0, 37);
    bytes_in(fcb2, real + 0xD0, 37);
    write16(segment * 16u + real, env_real);
    write16(segment * 16u + real + 2, real + 0x20);
    write16(segment * 16u + real + 4, segment);
    write16(segment * 16u + real + 6, real + 0xA0);
    write16(segment * 16u + real + 8, segment);
    write16(segment * 16u + real + 10, real + 0xD0);
    write16(segment * 16u + real + 12, segment);
    set16(c.edx, 0);
    set16(c.ebx, real);
    dos_call();
}

/** INT 21h AH=25h: the protected-mode handler of vector AL, as INT 31h AX=0205h sets it. */
void dos_set_vector(uint8_t vector, uint16_t selector, uint32_t offset)
{
    FarPointer &handler = client.vectors[vector];

    handler = FarPointer{selector, offset};

    if(reflected_up(vector)) hook_real_mode(vector, !is_default(handler));
}

/**
 * INT 21h for a 32-bit client that did not handle it: the functions that take or give data at a pointer have it
 * copied through the transfer buffer, in the first megabyte, as Windows and HDPMI do for their 32-bit clients. A
 * selector's base can be anywhere, and an offset has 32 bits. Returns false for the functions that have no pointer,
 * or one DOS64 does not translate, which are reflected as they are.
 */
bool dos_translate()
{
    dos64_dpmi_context &c   = client.context;
    const uint8_t       ah  = static_cast<uint8_t>(c.eax >> 8);
    const uint8_t       al  = static_cast<uint8_t>(c.eax);
    const uint32_t      edx = c.edx, esi = c.esi, edi = c.edi, ebx = c.ebx, ecx = c.ecx;
    const uint32_t      ds_dx = client_address(c.ds, edx);
    const uint32_t      ds_si = client_address(c.ds, esi);
    const uint32_t      es_di = client_address(c.es, edi);

    // The pointer registers a call changed come back as the client gave them; the others as DOS left them.
    const auto restore = [&](bool dx, bool si, bool di)
    {
        if(dx) c.edx = edx;
        if(si) c.esi = esi;
        if(di) c.edi = edi;
    };

    switch(ah)
    {
        case 0x09:  // Print the string at DS:EDX.
            dos_print(ds_dx);
            restore(true, false, false);
            return true;
        case 0x0A:  // Buffered keyboard input to DS:EDX: its size, then what was typed.
        {
            const uint32_t size = *linear(ds_dx) + 2u;

            bytes_in(ds_dx, 0, size);
            set16(c.edx, 0);
            dos_call();
            bytes_out(0, ds_dx, size);
            restore(true, false, false);
            return true;
        }
        case 0x1A:  // Set the DTA to DS:EDX.
            client.dta = FarPointer{c.ds, edx};
            return true;
        case 0x2F:  // Get the DTA: ES:EBX.
            c.es  = client.dta.selector;
            c.ebx = client.dta.offset;
            return true;
        case 0x25:  // Set the protected-mode handler of vector AL to DS:EDX.
            dos_set_vector(al, c.ds, edx);
            return true;
        case 0x35:  // Get it: ES:EBX.
            c.es  = client.vectors[al].selector;
            c.ebx = client.vectors[al].offset;
            return true;
        case 0x50:  // Set the PSP: BX is a selector, for DOS its segment; a value that is none goes to DOS as it is.
        {
            const uint16_t segment = real_segment_of(static_cast<uint16_t>(ebx));

            if(!segment) return false;

            set16(c.ebx, segment);
            reflect(0x21);
            c.ebx                  = ebx;
            client.current_psp     = segment;
            client.current_psp_sel = static_cast<uint16_t>(ebx);
            return true;
        }
        case 0x51:  // The PSP: a selector, the one the client set with AH=50h, or one made for it.
        case 0x62:
            set16(c.ebx, psp_selector_of(dos.psp()));
            return true;
        case 0x38:  // Country information to DS:EDX, 34 bytes, unless DX is FFFFh, which sets the country.
            if(static_cast<uint16_t>(edx) == 0xFFFF) return false;

            set16(c.edx, 0);
            dos_call();

            if(!carry()) bytes_out(0, ds_dx, 34);

            restore(true, false, false);
            return true;
        case 0x39:  // Make, remove and change to the directory, create and open the file named at DS:EDX.
        case 0x3A:
        case 0x3B:
        case 0x3C:
        case 0x3D:
        case 0x41:  // Delete it, get or set its attributes, create a new one.
        case 0x43:
        case 0x5B:
            string_in(ds_dx, 0, transfer_size);
            set16(c.edx, 0);
            dos_call();
            restore(true, false, false);
            return true;
        case 0x3F:  // Read and write ECX bytes at DS:EDX.
        case 0x40:
            dos_read_write(ah == 0x40, ds_dx);
            restore(true, false, false);
            c.ecx = ecx;
            return true;
        case 0x44:  // IOCTL: read and write control data, CX bytes at DS:EDX; the other functions have no pointer.
            if(al < 2 || al > 5) return false;

            if(al == 3 || al == 5) bytes_in(ds_dx, 0, static_cast<uint16_t>(ecx));

            set16(c.edx, 0);
            dos_call();

            if((al == 2 || al == 4) && !carry()) bytes_out(0, ds_dx, static_cast<uint16_t>(c.eax));

            restore(true, false, false);
            return true;
        case 0x47:  // The current directory to DS:ESI, 64 bytes.
            set16(c.esi, 0);
            dos_call();

            if(!carry()) bytes_out(0, ds_si, 64);

            restore(false, true, false);
            return true;
        case 0x4B:  // Run a program; loading an overlay, with its segments, is left as it is.
            if(al != 0x00) return false;

            dos_exec(ds_dx, client_address(c.es, ebx));
            restore(true, false, false);
            c.ebx = ebx;
            return true;
        case 0x4E:  // Find the first file matching DS:EDX, and the next, in the client's DTA.
        case 0x4F:
            dos_find(ah == 0x4E, ds_dx);
            restore(true, false, false);
            return true;
        case 0x56:  // Rename DS:EDX to ES:EDI.
            string_in(ds_dx, 0, transfer_second);
            string_in(es_di, transfer_second, transfer_second);
            set16(c.edx, 0);
            set16(c.edi, transfer_second);
            dos_call();
            restore(true, false, true);
            return true;
        case 0x5A:  // Create a temporary file in the directory at DS:EDX, whose name DOS adds to it.
            string_in(ds_dx, 0, transfer_size - 16);
            set16(c.edx, 0);
            dos_call();

            if(!carry())
                bytes_out(0, ds_dx, static_cast<uint32_t>(std::strlen(reinterpret_cast<char *>(transfer(0)))) + 1);

            restore(true, false, false);
            return true;
        case 0x60:  // The full name of DS:ESI to ES:EDI, 128 bytes.
            string_in(ds_si, 0, 128);
            set16(c.esi, 0);
            set16(c.edi, transfer_second);
            dos_call();

            if(!carry()) bytes_out(transfer_second, es_di, 128);

            restore(false, true, true);
            return true;
        case 0x6C:  // Extended open or create of DS:ESI.
            string_in(ds_si, 0, transfer_size);
            set16(c.esi, 0);
            dos_call();
            restore(false, true, false);
            return true;
        case 0x71:  // Long file names.
            switch(al)
            {
                case 0x39:  // Make, remove and change to the directory, delete and get or set the attributes of
                case 0x3A:  // the file named at DS:EDX.
                case 0x3B:
                case 0x41:
                case 0x43:
                    string_in(ds_dx, 0, transfer_size);
                    set16(c.edx, 0);
                    dos_call();
                    restore(true, false, false);
                    return true;
                case 0x47:  // The current directory to DS:ESI, 260 bytes.
                    set16(c.esi, 0);
                    dos_call();

                    if(!carry()) bytes_out(0, ds_si, 260);

                    restore(false, true, false);
                    return true;
                case 0x4E:  // Find the first file matching DS:EDX, and the next, its data to ES:EDI, 318 bytes.
                case 0x4F:
                    if(al == 0x4E) string_in(ds_dx, 0, transfer_second);

                    set16(c.edx, 0);
                    set16(c.edi, transfer_second);
                    dos_call();

                    if(!carry()) bytes_out(transfer_second, es_di, 318);

                    restore(true, false, true);
                    return true;
                case 0x56:  // Rename DS:EDX to ES:EDI.
                    string_in(ds_dx, 0, transfer_second);
                    string_in(es_di, transfer_second, transfer_second);
                    set16(c.edx, 0);
                    set16(c.edi, transfer_second);
                    dos_call();
                    restore(true, false, true);
                    return true;
                case 0x60:  // The full, short or long name of DS:ESI to ES:EDI, 261 bytes.
                    string_in(ds_si, 0, transfer_second);
                    set16(c.esi, 0);
                    set16(c.edi, transfer_second);
                    dos_call();

                    if(!carry()) bytes_out(transfer_second, es_di, 261);

                    restore(false, true, true);
                    return true;
                case 0x6C:  // Extended open or create of DS:ESI.
                    string_in(ds_si, 0, transfer_size);
                    set16(c.esi, 0);
                    dos_call();
                    restore(false, true, false);
                    return true;
                case 0xA0:  // The volume information of the root at DS:EDX: its file system's name to ES:EDI.
                    string_in(ds_dx, 0, transfer_second);
                    set16(c.edx, 0);
                    set16(c.edi, transfer_second);
                    dos_call();

                    if(!carry()) bytes_out(transfer_second, es_di, std::min<uint32_t>(static_cast<uint16_t>(ecx), 256));

                    restore(true, false, true);
                    return true;
                case 0xA6:  // The information of the file BX to DS:EDX, 52 bytes.
                    set16(c.edx, 0);
                    dos_call();

                    if(!carry()) bytes_out(0, ds_dx, 52);

                    restore(true, false, false);
                    return true;
                case 0xA7:  // Time conversion: BL 0, the file time at DS:ESI; BL 1, a file time to ES:EDI.
                    if(static_cast<uint8_t>(ebx) == 0) bytes_in(ds_si, 0, 8);

                    set16(c.esi, 0);
                    set16(c.edi, 0);
                    dos_call();

                    if(static_cast<uint8_t>(ebx) == 1 && !carry()) bytes_out(0, es_di, 8);

                    restore(false, true, true);
                    return true;
                case 0xA8:  // The short name of DS:ESI to ES:EDI.
                    string_in(ds_si, 0, transfer_second);
                    set16(c.esi, 0);
                    set16(c.edi, transfer_second);
                    dos_call();

                    if(!carry()) bytes_out(transfer_second, es_di, 14);

                    restore(false, true, true);
                    return true;
                default:
                    return false;
            }
        case 0x73:  // FAT32: the free space of the root at DS:EDX to ES:EDI, CX bytes.
            if(al != 0x03) return false;

            string_in(ds_dx, 0, transfer_second);
            bytes_in(es_di, transfer_second, std::min<uint32_t>(static_cast<uint16_t>(ecx), transfer_second));
            set16(c.edx, 0);
            set16(c.edi, transfer_second);
            dos_call();

            if(!carry())
                bytes_out(transfer_second, es_di, std::min<uint32_t>(static_cast<uint16_t>(ecx), transfer_second));

            restore(true, false, true);
            return true;
        default:
            return false;
    }
}

/**
 * INT 2Fh AX=168Ah, the vendor API of the name at DS:(E)SI: the host has the "MS-DOS" one, which says that it
 * translates DOS calls, as HX's programs check, but none of its functions. AL stays 8Ah for any other vendor.
 */
void vendor_api()
{
    dos64_dpmi_context &c    = client.context;
    const char         *name = reinterpret_cast<const char *>(linear(base_of(c.ds) + offset_register(c.esi)));

    if(std::strcmp(name, "MS-DOS") != 0) return;

    c.eax &= 0xFFFFFF00;
    c.es  = client.host_cs;
    c.edi = client.big ? stub_vendor : (c.edi & 0xFFFF0000) | stub_vendor;
}

/** What the host does for a software interrupt the client did not handle itself. */
void default_interrupt(uint8_t vector)
{
    const uint8_t function = static_cast<uint8_t>(client.context.eax >> 8);

    if(vector == 0x31)
        int31();
    else if(vector == 0x2F && static_cast<uint16_t>(client.context.eax) == 0x1686)
        client.context.eax &= 0xFFFF0000;  // Protected mode.
    else if(vector == 0x2F && static_cast<uint16_t>(client.context.eax) == 0x168A)
        vendor_api();
    else if(client.original_vectors[vector])
        call_original(vector);
    else if((vector == 0x21 && (function == 0x4C || function == 0x00)) || vector == 0x20)
        terminate(vector == 0x21 && function == 0x4C ? static_cast<uint8_t>(client.context.eax) : 0);
    else if(vector == 0x21 && client.big && dos_translate())
        return;
    else
        reflect(vector);
}

/** A software interrupt: INT n at CS:EIP raised a general protection fault for its gate. */
void software_interrupt(uint8_t vector)
{
    client.context.eip += 2;

    // A client may hook INT 31h too, as CauseWay does to add its own functions; its handler chains to the host's.
    if(is_default(client.vectors[vector]))
        default_interrupt(vector);
    else
        interrupt_to(client.vectors[vector]);
}

bool emulate_instruction(bool tables = false);

/** True for SGDT, SIDT or SMSW (0F 01 /0, /1, /4), or SLDT or STR (0F 00 /0, /1), after any prefixes at @p code. */
bool table_instruction(const uint8_t *code)
{
    for(unsigned i = 0; i < 14; i++, code++) switch(code[0])
        {
            case 0x26:
            case 0x2E:
            case 0x36:
            case 0x3E:
            case 0x64:
            case 0x65:
            case 0x66:
            case 0x67:
            case 0xF0:
            case 0xF2:
            case 0xF3:
                continue;
            case 0x0F:
            {
                const unsigned which = (code[2] >> 3) & 7;

                return (code[1] == 0x01 && (which <= 1 || which == 4)) || (code[1] == 0x00 && which <= 1);
            }
            default:
                return false;
        }

    return false;
}

/** A general protection fault without an interrupt: what the instruction at CS:EIP is decides. */
bool privileged_instruction()
{
    dos64_dpmi_context &c    = client.context;
    const uint8_t      *code = linear(base_of(c.cs) + c.eip);

    if(table_instruction(code)) return emulate_instruction(true);
    const bool big       = dpmi_descriptor_32bit(descriptor_of(c.cs));
    unsigned   size      = 1;
    bool       operand32 = big;

    if(code[0] == 0x66)
    {
        operand32 = !big;
        code++;
        size++;
    }

    const uint16_t port_dx = static_cast<uint16_t>(c.edx);

    // IN and OUT: the devices see the time the client reaches them at.
    if((code[0] >= 0xE4 && code[0] <= 0xE7) || (code[0] >= 0xEC && code[0] <= 0xEF)) sync_time();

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
        // MOV r32,CR0 and MOV CR0,r32, as Windows lets clients use them: Borland's 32RTM reads CR0 to find the
        // coprocessor, then writes its MP, EM and ET bits back. The write changes nothing, as the coprocessor stays
        // native, as with INT 31h AX=0E01h. RDMSR and WRMSR reach the VDM's copy of the MTRRs, which programs such as
        // FASTVID set for the video memory, and no other MSR (D365).
        case 0x0F:
        {
            if(code[1] == 0x32 || code[1] == 0x30)
            {
                uint64_t value = static_cast<uint64_t>(c.edx) << 32 | c.eax;

                if(code[1] == 0x32 ? !VDM_ReadMsr(c.ecx, &value) : !VDM_WriteMsr(c.ecx, value)) return false;

                c.eax = static_cast<uint32_t>(value);
                c.edx = static_cast<uint32_t>(value >> 32);
                size++;
                break;
            }

            if((code[1] != 0x20 && code[1] != 0x22) || (code[2] & 0xF8) != 0xC0) return false;

            uint32_t *const registers[] = {&c.eax, &c.ecx, &c.edx, &c.ebx, &c.esp, &c.ebp, &c.esi, &c.edi};

            if(code[1] == 0x20) *registers[code[2] & 7] = client_cr0;

            size += 2;
            break;
        }
        case 0xE4:  // IN AL,imm8
            c.eax = (c.eax & ~0xFFu) | IO_ReadB(code[1]);
            size++;
            break;
        case 0xEC:  // IN AL,DX
            c.eax = (c.eax & ~0xFFu) | IO_ReadB(port_dx);
            break;
        case 0xE5:  // IN (E)AX,imm8
        case 0xED:  // IN (E)AX,DX
        {
            const uint16_t port = code[0] == 0xE5 ? code[1] : port_dx;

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
            IO_WriteB(port_dx, static_cast<uint8_t>(c.eax));
            break;
        case 0xE7:  // OUT imm8,(E)AX
        case 0xEF:  // OUT DX,(E)AX
        {
            const uint16_t port = code[0] == 0xE7 ? code[1] : port_dx;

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

void unhandled(const char *what)
{
    const dos64_dpmi_context &c = client.context;
    char                      text[160];

    snprintf(text, sizeof(text), "DPMI client ended by %s %u at %04X:%08X (error %X, address %08X)", what, c.vector,
             c.cs, c.eip, c.error_code, c.fault_address);
    dos64_log("vdm", text);
    terminate(0xFF);
}

/** An exception the client raised: to its handler, on the host's stack with DPMI 0.9's frame, or the end of it. */
void exception(unsigned vector, uint32_t error)
{
    const FarPointer handler = client.exceptions[vector];

    if(is_default(handler))
    {
        unhandled("exception");
        return;
    }

    // DPMI 0.9's frame at the bottom, as the client's size has it, and DPMI 1.0's expanded one 20h above, always of
    // doublewords: a handler may return from either, to the host stub that reads that one.
    dos64_dpmi_context &c     = client.context;
    const uint32_t      frame = exception_stack - frame_size;
    const uint32_t      old   = host_linear + frame;
    const uint32_t      ext   = old + 0x20;

    if(client.big)
    {
        write32(old + 0x00, stub_exception_done);
        write32(old + 0x04, client.host_cs);
        write32(old + 0x08, error);
        write32(old + 0x0C, c.eip);
        write32(old + 0x10, c.cs);
        write32(old + 0x14, c.eflags);
        write32(old + 0x18, c.esp);
        write32(old + 0x1C, c.ss);
        write32(ext + 0x00, stub_expanded_done);
        write32(ext + 0x04, client.host_cs);
    }
    else
    {
        write16(old + 0x00, stub_exception_done);
        write16(old + 0x02, client.host_cs);
        write16(old + 0x04, static_cast<uint16_t>(error));
        write16(old + 0x06, static_cast<uint16_t>(c.eip));
        write16(old + 0x08, c.cs);
        write16(old + 0x0A, static_cast<uint16_t>(c.eflags));
        write16(old + 0x0C, static_cast<uint16_t>(c.esp));
        write16(old + 0x0E, c.ss);
        write32(ext + 0x00, static_cast<uint32_t>(client.host_cs) << 16 | stub_expanded_done);
        write32(ext + 0x04, 0);
    }

    write32(ext + 0x08, error);
    write32(ext + 0x0C, c.eip);
    write32(ext + 0x10, c.cs);  // The exception information bits, above CS, are 0: in the client, restartable.
    write32(ext + 0x14, c.eflags);
    write32(ext + 0x18, c.esp);
    write32(ext + 0x1C, c.ss);
    write32(ext + 0x20, c.es);
    write32(ext + 0x24, c.ds);
    write32(ext + 0x28, c.fs);
    write32(ext + 0x2C, c.gs);
    write32(ext + 0x30, vector == 14 ? c.fault_address : 0);
    write32(ext + 0x34, 0);

    c.ss  = client.host_ss;
    c.esp = frame;
    c.cs  = handler.selector;
    c.eip = handler.offset;
    c.eflags &= ~FLAG_TF;
}

/** The client called or jumped to the host's page: which HLT says what it wants. */
void host_stub(uint32_t offset)
{
    dos64_dpmi_context &c = client.context;

    if(offset < 0x100)
    {
        // A handler chained to the host's default for an interrupt, with the interrupt's frame on the stack.
        default_interrupt(static_cast<uint8_t>(offset));

        if(!client.ending) interrupt_return();
        return;
    }

    switch(offset)
    {
        case stub_exception_done:  // An exception handler returned: go on as its frame now says.
        {
            (void)pop();  // The error code.
            c.eip              = pop();
            c.cs               = static_cast<uint16_t>(pop());
            c.eflags           = pop();
            const uint32_t esp = pop();
            const uint16_t ss  = static_cast<uint16_t>(pop());

            c.esp = esp;
            c.ss  = ss;
            break;
        }
        case stub_vendor:  // A function of the "MS-DOS" vendor API, called far: none is there.
            set_carry(true);
            c.eip = pop();
            c.cs  = static_cast<uint16_t>(pop());
            break;
        case stub_expanded_done:  // An exception handler returned from DPMI 1.0's frame, which its RETF left.
        {
            const uint32_t ext = stack_top() - (client.big ? 8 : 4);

            c.eip    = read32(ext + 0x0C);
            c.cs     = read16(ext + 0x10);
            c.eflags = read32(ext + 0x14);
            c.esp    = read32(ext + 0x18);
            c.ss     = read16(ext + 0x1C);
            c.es     = read16(ext + 0x20);
            c.ds     = read16(ext + 0x24);
            c.fs     = read16(ext + 0x28);
            c.gs     = read16(ext + 0x2C);
            break;
        }
        case stub_exception:  // A handler chained to the host's default exception handler.
            unhandled("exception, through its handler,");
            break;
        case stub_state:  // Saving or restoring the state: a far return.
            c.eip = pop();
            c.cs  = static_cast<uint16_t>(pop());
            break;
        case stub_raw_switch:
            raw_to_real();
            break;
        case stub_callback_done:  // A real-mode callback's procedure returned, ES:(E)DI at the registers to go on with.
        case stub_interrupt_done:  // A hardware interrupt's handler returned.
            client.callback_done = true;
            break;
        default:
            unhandled("a jump into the host");
            break;
    }
}

// ----- The emulated devices' memory

/** True for an address the client reaches only through the emulated CPU. */
bool device_memory(uint32_t address)
{ return (address >= vga_start && address < vga_end) || (address >= lfb_start && address < lfb_end); }

/// The straight runs of instructions the emulated CPU carried out lately for the client (D382).
VDM_LineCache line_cache;

/// When the client's native run ends, in DOS64's milliseconds: an emulated run (D382) ends there too.
int64_t run_deadline = 0;

/**
 * The emulated CPU, borrowed to carry out the client's instructions in protected mode with the client's LDT, registers
 * and segments, so that what they read or write in the emulated devices' memory goes through the emulated devices.
 * The emulated CPU's own state is put back when it goes; store() gives the client what the instructions left first.
 * With @p tables, the instruction is SGDT, SIDT, SLDT, STR or SMSW, which raise general protection faults in ring 3
 * when DOS64 has turned on the processor's user-mode instruction prevention: they show no GDT (base and limit 0), no
 * LDT, the real-mode interrupt table, and CR0 as a client reads it.
 */
class ClientCpu
{
public:
    explicit ClientCpu(bool tables)
    {
        const dos64_dpmi_context &c = client.context;

        CPU_LGDT(bios_selector + 7, tables_linear);
        CPU_SET_CRX(0, cpu.cr0 | CR0_PROTECTION);
        CPU_LLDT(0x08);
        cpu.cpl = 0;

        if(tables)
        {
            CPU_LLDT(0);
            CPU_SET_CRX(0, client_cr0 & ~CR0_PAGING);
            CPU_LGDT(0, 0);
        }

        const uint16_t selectors[] = {c.es, c.cs, c.ss, c.ds, c.fs, c.gs};

        for(unsigned i = 0; i < 6; i++)
        {
            Segs.val[i]  = selectors[i];
            Segs.phys[i] = selector_valid(selectors[i]) || is_bios_selector(selectors[i]) ? base_of(selectors[i]) : 0;
        }

        cpu.code.big      = dpmi_descriptor_32bit(descriptor_of(c.cs));
        cpu.stack.big     = dpmi_descriptor_32bit(descriptor_of(c.ss));
        cpu.stack.mask    = cpu.stack.big ? 0xFFFFFFFF : 0xFFFF;
        cpu.stack.notmask = ~cpu.stack.mask;

        reg_eax = c.eax;
        reg_ebx = c.ebx;
        reg_ecx = c.ecx;
        reg_edx = c.edx;
        reg_esi = c.esi;
        reg_edi = c.edi;
        reg_ebp = c.ebp;
        reg_esp = c.esp;
        reg_eip = c.eip;
        CPU_SetFlags(c.eflags & ~(FLAG_IF | FLAG_TF), FMASK_NORMAL);
        lflags.type = t_UNKNOWN;
    }

    ClientCpu(const ClientCpu &)            = delete;
    ClientCpu &operator=(const ClientCpu &) = delete;

    ~ClientCpu()
    {
        cpu_regs   = saved_regs;
        Segs       = saved_segs;
        cpu        = saved_cpu;
        lflags     = saved_lflags;
        cpudecoder = saved_decoder;
        CPU_LGDT(cpu.gdt.GetLimit(), cpu.gdt.GetBase());

        // The instructions ran in the client's time, which idle() counts: the emulated machine's millisecond goes on.
        CPU_Cycles    = saved_cycles;
        CPU_CycleLeft = saved_left;
    }

    /** One step of the instruction at CS:EIP: a whole instruction, or a part of a REP string instruction. */
    static void step()
    {
        CPU_Cycles    = 1;
        CPU_CycleLeft = 0;
        CPU_Core_Normal_Run();
    }

    /** The instruction at CS:EIP, to its end: a REP string instruction stays at its instruction until it is done. */
    static void instruction()
    {
        const uint32_t start = reg_eip;

        for(unsigned steps = 0; reg_eip == start && steps < 0x400000; steps++) step();
    }

    /// The most passes of a REP string instruction carried out at once, between two looks at the time.
    static constexpr uint32_t max_repeat = 0x10000;

    /**
     * Reads VDM_LINE_CODE bytes of the client's code at linear address @p at into @p code; false for code in the
     * devices' memory, which is left to the client, which faults there as it would anyway. Within a page, the code is
     * read as the client would; across pages, through the emulated CPU, which reads a page the client has not as FFh,
     * so that the bytes past an instruction cannot fault here.
     */
    static bool read_code(uint32_t at, uint8_t (&code)[VDM_LINE_CODE])
    {
        if(device_memory(at) || device_memory(at + sizeof(code) - 1)) return false;

        if((at & 0xFFF) <= 0x1000 - sizeof(code))
            std::memcpy(code, linear(at), sizeof(code));
        else
            for(uint32_t i = 0; i < sizeof(code); i++) code[i] = mem_readb(at + i);

        return true;
    }

    /**
     * Goes on with the instructions that follow, for as long as they keep reaching the VGA window's planar or chain-4
     * memory (D382), until the client's slice ends: each straight run of them, up to a jump, a call or a return, is
     * decoded once and carried out in one go.
     *
     * @return why it ended: VDM_RunNext::port for an IN, OUT, CLI or STI, for the host to carry out; otherwise the
     *         client goes on natively from CS:EIP.
     */
    static VDM_RunNext run(VDM_RunBudget &budget)
    {
        const bool i486 = CPU_ArchitectureType >= ArchitectureType::Intel486OldSlow;

        for(uint32_t lines = 1;; lines++)
        {
            const uint32_t at = static_cast<uint32_t>(Segs.phys[cs] + reg_eip);
            uint8_t        code[VDM_LINE_CODE];

            if(!read_code(at, code)) return VDM_RunNext::stop;

            const VDM_Line &line = line_cache.get(at, code, cpu.code.big, i486);

            unsigned count = line.count;

            if(!count)
            {
                // A division of a register is carried out when it raises no divide error, which then stays the
                // processor's to raise, with the client's handlers.
                const uint32_t regs[8] = {reg_eax, reg_ecx, reg_edx, reg_ebx, reg_esp, reg_ebp, reg_esi, reg_edi};

                if(line.next != VDM_RunNext::divide || VDM_DivideFaults(code, cpu.code.big, regs))
                    return line.next == VDM_RunNext::port ? VDM_RunNext::port : VDM_RunNext::stop;

                count = 1;
            }

            CPU_CycleLeft = 0;

            if(line.repeat)
            {
                // The instructions before a REP string instruction, then it with as many cycles as its count, so that
                // it runs to its end, or a long one in parts, and the emulated CPU stops right after it.
                if(count > 1)
                {
                    CPU_Cycles = static_cast<int32_t>(count - 1);
                    CPU_Core_Normal_Run();

                    // Should the emulated CPU have stopped short of it, the run goes on from where it is.
                    if(static_cast<uint32_t>(Segs.phys[cs] + reg_eip) != at + line.last) continue;
                }

                const uint32_t left = line.repeat == 32 ? reg_ecx : reg_cx;

                CPU_Cycles = static_cast<int32_t>(left < 1 ? 1 : left > max_repeat ? max_repeat : left);
            }
            else
                CPU_Cycles = static_cast<int32_t>(count);

            CPU_Core_Normal_Run();

            if(!budget.step(VDM_VideoAccesses(), count)) return VDM_RunNext::stop;

            // The machine's time and interrupts come when the client's slice ends, as if it had run natively.
            if(lines % 64 == 0 && dos64_ticks() >= run_deadline) return VDM_RunNext::stop;
        }
    }

    /** Gives the client the registers and flags the instructions left. */
    static void store()
    {
        dos64_dpmi_context &c = client.context;

        FillFlags();
        c.eax    = reg_eax;
        c.ebx    = reg_ebx;
        c.ecx    = reg_ecx;
        c.edx    = reg_edx;
        c.esi    = reg_esi;
        c.edi    = reg_edi;
        c.ebp    = reg_ebp;
        c.esp    = reg_esp;
        c.eip    = reg_eip;
        c.eflags = (c.eflags & ~arithmetic_flags) | (reg_flags & arithmetic_flags);
    }

private:
    const CPU_Regs     saved_regs    = cpu_regs;
    const Segments     saved_segs    = Segs;
    const CPUBlock     saved_cpu     = cpu;
    const LazyFlags    saved_lflags  = lflags;
    CPU_Decoder *const saved_decoder = cpudecoder;
    const int32_t      saved_cycles  = CPU_Cycles;
    const int32_t      saved_left    = CPU_CycleLeft;
};

/**
 * Carries out the client's instruction at CS:EIP in the emulated CPU (D101); a string instruction runs to its end.
 * After an access to video memory, the emulated CPU goes on with the client's next instructions while they keep
 * drawing there, so that a loop drawing on the planes costs one fault (D382); IN, OUT, CLI and STI on the way are
 * carried out by the host as when they fault, and the client goes on natively from where the run ends. A client
 * that single-steps, with TF, sees one instruction at a time. With @p tables, the instruction is one of those that
 * read the descriptor tables (ClientCpu).
 */
bool emulate_instruction(bool tables)
{
    if(!client.tables) return false;

    const bool    go_on = !tables && !(client.context.eflags & FLAG_TF);
    bool          first = true;
    VDM_RunBudget budget(VDM_VideoAccesses());

    // The accesses to video memory are counted while the client's instructions run in the emulated CPU, and while the
    // host carries out its ports between two runs, which may change the adapter's handlers, whose new ones are counted.
    struct Counting
    {
        explicit Counting(bool on) : on(on)
        {
            if(on) VDM_VideoCountStart();
        }

        ~Counting()
        {
            if(on) VDM_VideoCountStop();
        }

        bool on;
    } counting(go_on);

    for(;;)
    {
        VDM_RunNext next = VDM_RunNext::stop;

        {
            ClientCpu emulated(tables);

            if(first) ClientCpu::instruction();

            if(go_on) next = ClientCpu::run(budget);

            ClientCpu::store();
        }

        first = false;

        if(next != VDM_RunNext::port) return true;

        // An interrupt the client took on the way, or its end, gives it back to the loop that runs it natively.
        const uint64_t taken = interrupts_taken;

        if(!privileged_instruction() || client.ending || interrupts_taken != taken || dos64_ticks() >= run_deadline)
            return true;
    }
}

void handle_event()
{
    dos64_dpmi_context &c = client.context;

    if(c.vector == DOS64_DPMI_SLICE)
    {
        idle();
        return;
    }

    if(c.vector == vector_gp && c.cs == client.host_cs && c.error_code == 0)
    {
        host_stub(c.eip);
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

    // The traps, single steps, INT 3 and INTO, come after their instruction: without an exception handler they are
    // interrupts, to the client's handler or reflected to real mode, as DPMI does by default for them.
    if((c.vector == 1 || c.vector == vector_breakpoint || c.vector == 4) && is_default(client.exceptions[c.vector]))
    {
        if(is_default(client.vectors[c.vector]))
            reflect(static_cast<uint8_t>(c.vector));
        else
            interrupt_to(client.vectors[c.vector]);
        return;
    }

    // Video memory and the linear framebuffer are the emulated devices': where the adapter keeps plain memory, it is
    // shown there and the client goes on (D375); otherwise the emulated CPU carries the access out.
    if(c.vector == 14 && device_memory(c.fault_address) && (VDM_VideoShow(c.fault_address) || emulate_instruction()))
        return;

    if(c.vector < 32)
    {
        exception(c.vector, c.error_code);
        return;
    }

    unhandled("event");
}

// ----- Raw mode switches

/** INT 31h AX=0306h, protected to real: the registers say where real mode goes on; it runs until it comes back. */
void raw_to_real()
{
    dos64_dpmi_context &c = client.context;
    SavedCpu            saved;

    reg_eax = c.eax;
    reg_ebx = c.ebx;
    reg_ecx = c.ecx;
    reg_edx = c.edx;
    reg_esi = c.esi;
    reg_edi = c.edi;
    reg_ebp = c.ebp;
    SegSet16(ds, ax());
    SegSet16(es, cx());
    SegSet16(ss, dx());
    reg_esp = bx();
    SegSet16(fs, 0);
    SegSet16(gs, 0);
    SegSet16(cs, si());
    reg_eip   = di();
    reg_flags = (reg_flags & ~arithmetic_flags) | (c.eflags & arithmetic_flags) | FLAG_IF;

    // Real mode runs until it jumps to the switch back, which stops the machine.
    raw_arrived = false;

    while(!raw_arrived && !DOSBOX_IsShutdownRequested()) DOSBOX_RunMachine();

    FillFlags();
    c.eax    = reg_eax;
    c.ecx    = reg_ecx;
    c.edx    = reg_edx;
    c.ebp    = reg_ebp;
    c.ds     = static_cast<uint16_t>(reg_eax);
    c.es     = static_cast<uint16_t>(reg_ecx);
    c.ss     = static_cast<uint16_t>(reg_edx);
    c.esp    = reg_ebx;
    c.cs     = static_cast<uint16_t>(reg_esi);
    c.eip    = reg_edi;
    c.ebx    = reg_ebx;
    c.esi    = reg_esi;
    c.edi    = reg_edi;
    c.fs     = 0;
    c.gs     = 0;
    c.eflags = (c.eflags & ~arithmetic_flags) | (reg_flags & arithmetic_flags);
}

/** Real to protected: the real-mode code jumped to INT 31h AX=0306h's real-mode address. */
Bitu raw_arrive()
{
    raw_arrived = true;
    return CBRET_STOP;
}

Bitu far_return() { return CBRET_NONE; }

// ----- The mode switch

/** Ends the client: the real-mode code goes on at a stub that ends the program with its code, as DOS's INT 21h AH=4Ch.
 */
void finish()
{
    const uint32_t stub = client.private_segment * 16u;

    // MOV AX,4Cxxh or 31xxh; MOV DX,paragraphs; INT 21h.
    mem_writeb(stub + 0, 0xB8);
    mem_writeb(stub + 1, client.exit_code);
    mem_writeb(stub + 2, client.resident ? 0x31 : 0x4C);
    mem_writeb(stub + 3, 0xBA);
    mem_writew(stub + 4, client.resident_paragraphs);
    mem_writeb(stub + 6, 0xCD);
    mem_writeb(stub + 7, 0x21);

    for(uint32_t index : client.shared_handles)
        if(index) unshare(index - 1);

    // The entry's RETF goes there, on the stack the program had.
    SegSet16(ss, client.real_ss);
    reg_esp = client.real_sp;
    real_writew(client.real_ss, client.real_sp, 0);
    real_writew(client.real_ss, client.real_sp + 2, client.private_segment);

    for(unsigned i = 0; i < 256; i++) hook_real_mode(static_cast<uint8_t>(i), false);

    for(unsigned i = 1; i < DPMI_LDT_ENTRIES; i++)
        if(client.used[i] && !client.inherited[i]) free_selector(static_cast<uint16_t>(i << 3 | 7));

    for(Block &block : client.blocks)
        if(block.memory) free_block(block);

    // The video memory shown goes with the client; the next one's accesses show it again.
    VDM_VideoHide();
    line_cache.clear();

    // The client that ran this one goes on, back from its EXEC; the host's area is its.
    if(client.nested)
    {
        client = parents.back();
        parents.pop_back();
        return;
    }

    if(client.host_page) dos64_free(client.host_page);

    if(client.tables) dos64_free(client.tables);

    client = Client{};
}

/** Runs the client and handles what it raises until it ends, or a real-mode callback's procedure returns. */
/**
 * Data segment registers whose selector the client freed or made unusable since loading it: the CPU would keep using
 * the segment until reloaded, but each run reloads it, so they are loaded null, which faults only if used.
 */
void null_stale_segments()
{
    dos64_dpmi_context &c = client.context;

    for(uint16_t *segment : {&c.ds, &c.es, &c.fs, &c.gs})
        if((*segment & ~3) && !is_bios_selector(*segment) &&
           (!selector_valid(*segment) || !dpmi_descriptor_loadable(descriptor_of(*segment), DPMI_SEGMENT_DATA)))
            *segment = 0;
}

void run_client()
{
    client.callback_done = false;

    // A client that runs nested, as a hardware interrupt's handler does, has its slice; the one below keeps its own.
    struct Deadline
    {
        int64_t outer = run_deadline;

        ~Deadline() { run_deadline = outer; }
    } deadline;

    // The emulated machine runs when the slice ends, whatever the client raised meanwhile: a client that comes back
    // often, as one reading the timer's ports in a loop does, would otherwise never let its timer tick or its screen
    // be drawn.
    int64_t slice_end = dos64_ticks() + slice_ms;

    while(!client.ending && !client.callback_done)
    {
        const int64_t now = dos64_ticks();

        if(now >= slice_end)
        {
            idle();

            // Time still to catch up after an interrupt comes after a millisecond of the client's (D365).
            slice_end = dos64_ticks() + (client_time() >= 1000 ? 1 : slice_ms);
            continue;
        }

        client.context.slice = static_cast<uint32_t>(slice_end - now);
        run_deadline         = slice_end;
        null_stale_segments();

        if(dos64_dpmi_run(&client.context) < 0)
        {
            dos64_log("vdm", "a DPMI client's registers could not be loaded");
            terminate(0xFF);
            break;
        }

        if(client.context.vector == DOS64_DPMI_SLICE)
            slice_end = 0;
        else
            handle_event();
    }
}

/** The loop that runs the client natively until it ends. */
void run()
{
    run_client();
    finish();
}

/**
 * Real-mode code called callback @p index: the client's procedure runs, nested, with DS:(E)SI at the real-mode stack
 * and ES:(E)DI at the call structure the host filled; it returns with IRET, and real mode goes on from the structure it
 * then points to, as DPMI's callbacks do.
 */
Bitu real_callback(unsigned index)
{
    const RealCallback &callback = client.callbacks[index];

    if(!client.active || !callback.used) return CBRET_NONE;

    const uint32_t structure = base_of(callback.structure.selector) + callback.structure.offset;

    FillFlags();
    write32(structure + 0, reg_edi);
    write32(structure + 4, reg_esi);
    write32(structure + 8, reg_ebp);
    write32(structure + 12, 0);
    write32(structure + 16, reg_ebx);
    write32(structure + 20, reg_edx);
    write32(structure + 24, reg_ecx);
    write32(structure + 28, reg_eax);
    write16(structure + 32, static_cast<uint16_t>(reg_flags));
    write16(structure + 34, SegValue(es));
    write16(structure + 36, SegValue(ds));
    write16(structure + 38, SegValue(fs));
    write16(structure + 40, SegValue(gs));
    write16(structure + 42, static_cast<uint16_t>(reg_eip));
    write16(structure + 44, SegValue(cs));
    write16(structure + 46, reg_sp);
    write16(structure + 48, SegValue(ss));

    const dos64_dpmi_context saved     = client.context;
    const bool               saved_vif = client.vif;
    dos64_dpmi_context      &c         = client.context;

    set_descriptor(client.real_stack >> 3, dpmi_descriptor_make(SegValue(ss) * 16u, 0xFFFF, false, false));

    // An interrupt's frame, on the client's stack below where it was, that returns to the host.
    push(c.eflags);
    push(client.host_cs);
    push(stub_callback_done);
    c.cs  = callback.procedure.selector;
    c.eip = callback.procedure.offset;
    c.ds  = client.real_stack;
    c.esi = reg_sp;
    c.es  = callback.structure.selector;
    c.edi = callback.structure.offset;
    c.eflags &= ~FLAG_TF;
    client.vif = false;

    run_client();

    if(!client.ending)
    {
        const uint32_t from = base_of(c.es) + offset_register(c.edi);

        reg_edi   = read32(from + 0);
        reg_esi   = read32(from + 4);
        reg_ebp   = read32(from + 8);
        reg_ebx   = read32(from + 16);
        reg_edx   = read32(from + 20);
        reg_ecx   = read32(from + 24);
        reg_eax   = read32(from + 28);
        reg_flags = (reg_flags & ~arithmetic_flags) | (read16(from + 32) & arithmetic_flags);
        SegSet16(es, read16(from + 34));
        SegSet16(ds, read16(from + 36));
        SegSet16(fs, read16(from + 38));
        SegSet16(gs, read16(from + 40));
        reg_eip = read16(from + 42);
        SegSet16(cs, read16(from + 44));
        reg_esp = read16(from + 46);
        SegSet16(ss, read16(from + 48));
    }

    client.context       = saved;
    client.vif           = saved_vif;
    client.callback_done = false;
    return CBRET_NONE;
}

template <unsigned N>
Bitu real_callback_entry()
{ return real_callback(N); }

template <unsigned... N>
constexpr std::array<Bitu (*)(), sizeof...(N)> callback_entries(std::integer_sequence<unsigned, N...>)
{ return {&real_callback_entry<N>...}; }

/** Points every interrupt and exception handler to the host's defaults. */
void set_default_handlers()
{
    for(unsigned i = 0; i < 256; i++) client.vectors[i] = FarPointer{client.host_cs, i};
    for(unsigned i = 0; i < 32; i++)
        client.exceptions[i] = client.real_exceptions[i] = FarPointer{client.host_cs, stub_exception};
}

/** The host's page of HLTs and its selectors, the client's default handlers pointing into it. */
bool make_host_page()
{
    void *page = dos64_allocate(host_size, DOS64_MEMORY_ZERO);

    if(DOS64_FAILED(page)) return false;

    std::memset(page, 0xF4, 0x200);

    if(dos64_map_low(page, host_linear) < 0)
    {
        dos64_free(page);
        return false;
    }

    client.host_page = page;

    // The emulated CPU's GDT, holding the LDT copy's descriptor: present, type 2, 64 KiB.
    void *tables = dos64_allocate(tables_size, DOS64_MEMORY_ZERO);

    if(DOS64_FAILED(tables)) return false;

    if(dos64_map_low(tables, tables_linear) < 0)
    {
        dos64_free(tables);
        return false;
    }

    client.tables = tables;

    const uint32_t ldt_base = tables_linear + ldt_copy;

    write32(tables_linear + 8, 0xFFFF | (ldt_base & 0xFFFF) << 16);
    write32(tables_linear + 12, ((ldt_base >> 16) & 0xFF) | 0x8200 | (ldt_base & 0xFF000000));

    // The kernel's BIOS data selector, for the client's instructions the emulated CPU carries out.
    const uint64_t bios = descriptor_of(bios_selector);

    std::memcpy(linear(tables_linear + bios_selector), &bios, sizeof(bios));
    client.host_cs    = allocate_selectors(1);
    client.host_ss    = allocate_selectors(1);
    client.real_stack = allocate_selectors(1);

    if(!client.host_cs || !client.host_ss || !client.real_stack) return false;

    set_descriptor(client.host_cs >> 3, dpmi_descriptor_make(host_linear, 0xFFF, true, false));
    set_descriptor(client.host_ss >> 3, dpmi_descriptor_make(host_linear, host_size - 1, false, client.big));

    set_default_handlers();
    return true;
}

/** INT 2Fh AX=1687h's entry point, called far from real mode: switches the caller to protected mode. */
Bitu entry()
{
    // A client running another program that is a client too waits in its EXEC: the new one runs on top of it, with
    // the host's area, the LDT's selectors in use and the real-mode vectors hooked as they are.
    const bool nested = client.active;

    if(nested)
    {
        parents.push_back(client);

        const Client &parent = parents.back();

        client                   = Client{};
        client.nested            = true;
        client.ldt               = parent.ldt;
        client.used              = parent.used;
        client.inherited         = parent.used;
        client.host_page         = parent.host_page;
        client.tables            = parent.tables;
        client.host_cs           = parent.host_cs;
        client.host_ss           = parent.host_ss;
        client.real_stack        = parent.real_stack;
        client.original_vectors  = parent.original_vectors;
        client.inherited_vectors = parent.original_vectors;
        client.callbacks         = parent.callbacks;
        client.next_linear       = parent.next_linear;
        set_default_handlers();
    }
    else
        client = Client{};

    client.active          = true;
    client.big             = reg_ax & 1;
    client.private_segment = SegValue(es);

    // Where the far call came from, which protected mode goes on at.
    const uint16_t return_ip = real_readw(SegValue(ss), reg_sp);
    const uint16_t return_cs = real_readw(SegValue(ss), reg_sp + 2);

    client.real_ss = SegValue(ss);
    client.real_sp = reg_sp;

    const bool     host    = nested || make_host_page();
    const uint16_t psp     = dos.psp();
    const uint16_t code    = segment_selector(return_cs, true);
    const uint16_t data    = segment_selector(SegValue(ds), false);
    const uint16_t stack   = SegValue(ss) == SegValue(ds) ? data : segment_selector(SegValue(ss), false);
    const uint16_t psp_sel = allocate_selectors(1);
    const uint16_t env_seg = real_readw(psp, 0x2C);
    const uint16_t env_sel = env_seg ? segment_selector(env_seg, false) : 0;

    if(!host || !code || !data || !stack || !psp_sel)
    {
        for(unsigned i = 1; i < DPMI_LDT_ENTRIES; i++)
            if(client.used[i] && !client.inherited[i]) free_selector(static_cast<uint16_t>(i << 3 | 7));

        if(!nested && client.host_page) dos64_free(client.host_page);

        if(!nested && client.tables) dos64_free(client.tables);

        if(nested)
        {
            client = parents.back();
            parents.pop_back();
        }
        else
            client = Client{};

        reg_ax = error_unavailable;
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

    client.psp_selector = psp_sel;
    client.dta          = FarPointer{psp_sel, 0x80};

    dos64_log("vdm", client.big ? "DPMI: a 32-bit client starts" : "DPMI: a 16-bit client starts");
    run();

    // Back in real mode for good: the stub ends the program, with the environment segment as it was.
    if(env_sel) real_writew(psp, 0x2C, env_seg);

    return CBRET_NONE;
}

/** True when the program's settings leave the native host out ([dpmi] host = off): it then runs fully emulated. */
bool host_off()
{
    const auto section = static_cast<SectionProp *>(control->GetSection("dpmi"));

    return section && section->GetString("host") == "off";
}

bool multiplex()
{
    if(reg_ax != 0x1687 || host_off()) return false;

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
    // While the native host is on, real mode looks like V86 mode, so that DOS extenders use it (D105).
    CPU_V86Look = !host_off();

    entry_callback = CALLBACK_Allocate();
    CALLBACK_Setup(entry_callback, &entry, CB_RETF, "DPMI entry");
    retf_callback = CALLBACK_Allocate();
    CALLBACK_Setup(retf_callback, &far_return, CB_RETF, "DPMI state");
    raw_callback = CALLBACK_Allocate();
    CALLBACK_Setup(raw_callback, &raw_arrive, CB_RETF, "DPMI raw switch");

    constexpr auto vectors = interrupt_entries(std::make_integer_sequence<unsigned, 256>{});

    for(unsigned i = 0; i < 256; i++)
        if(reflected_up(i))
        {
            interrupt_callbacks[i] = CALLBACK_Allocate();
            CALLBACK_Setup(interrupt_callbacks[i], vectors[i], CB_IRET, "DPMI interrupt");
        }

    constexpr auto entries = callback_entries(std::make_integer_sequence<unsigned, real_callbacks>{});

    for(unsigned i = 0; i < real_callbacks; i++)
    {
        callback_numbers[i] = CALLBACK_Allocate();
        CALLBACK_Setup(callback_numbers[i], entries[i], CB_RETF, "DPMI callback");
    }
    DOS_AddMultiplexHandler(multiplex);
}

bool VDM_NativePage(size_t phys_page)
{
    if(!client.active) return false;

    const uint64_t address = static_cast<uint64_t>(phys_page) * 4096;
    const auto within = [address](uint64_t start, uint64_t size) { return address >= start && address < start + size; };

    if(within(host_linear, host_size) || within(tables_linear, tables_size)) return true;

    for(const Block &block : client.blocks)
        if(block.memory && within(block.linear, block.size)) return true;

    for(const SharedBlock &block : shared_blocks)
        if(block.memory && within(block.linear, page_round(block.size))) return true;

    return false;
}

void VDM_AddConfigSection(const ConfigPtr &conf)
{
    using enum Property::Changeable::Value;

    auto section = conf->AddSection("dpmi");
    auto host    = section->AddString("host", OnlyAtStart, "native");

    host->SetValues({"native", "off"});
    host->SetHelp("Whether DPMI programs get DOS64's native DPMI host ('native' by default). With 'off', a program\n"
                  "finds no DPMI host and enters protected mode its own way, fully emulated: for the programs that\n"
                  "misbehave natively, in their own NAME.INI or NAME.VDM.");
}
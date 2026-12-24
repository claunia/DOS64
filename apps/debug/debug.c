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
 * @file debug.c
 * @brief DEBUG: MS-DOS DEBUG's commands for 64-bit programs.
 *
 * DEBUG [[drive:][path]filename [parameters]] loads a program, stopped at its entry, or a file into memory, and takes
 * MS-DOS DEBUG's commands at its - prompt: A, C, D, E, F, G, H, I, L, M, N, O, P, Q, R, S, T, U, W, and XA, XD, XM
 * and XS, which say that there is no expanded memory. Addresses are 64-bit, numbers hexadecimal. Without a program, a
 * 64 KiB work area plays the part of DEBUG's segment: files load at its offset 100h, and what A assembles there runs,
 * in a program of its own (DOS64_SYS_DEBUG_LOAD without a path) so that a fault ends it and not DEBUG.
 *
 * 16-bit and DPMI programs, which run in the VDM, go to FreeDOS DEBUG (D096): DEBUG starts \DOS64\VDM\DEBUG16.COM
 * with the same command line, so they are debugged with the commands they were written for, on the VDM's CPU. DEBUG
 * /16 starts it without a program, to work on 16-bit code.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include "bp.h"
#include "control.h"
#include "inspect.h"
#include "source.h"
#include "srclist.h"
#include "srcpos.h"
#include "step.h"
#include "view.h"
#include "vregs.h"
#include "watch.h"
#include "x86.h"

#define WORK_SIZE   (64 * 1024)
#define LOAD_OFFSET 0x100
#define MAX_BREAKS  16
#define LINE_SIZE   512

typedef struct
{
    uint8_t              *work;  ///< The work area, executable.
    dos64_debug_registers registers;
    bool                  running;     ///< A program, loaded or empty, waits to run.
    bool                  executable;  ///< It came from an executable file: W does not write it back.
    bool                  ended;       ///< A program ended: none runs until L, or G =address.
    char                  name[260];   ///< N's file name.
    char                  arguments[256];
    uint64_t              dump_at, unassemble_at, assemble_at;
    bool                  quit;
} debugger;

static debugger dbg;

/** The program's images and their debugging information, for the dot commands and @ symbols (D379). */
static src_session session;

/** The stopped program's frames and the expressions shown at each stop: .K, .F, .V, .P and .W (D379). */
static dbg_inspect inspect;

/** The breakpoints of .BP, found again in the images each time a program is loaded. */
static bp_table breakpoints;

/** What .SRC listed last, for the next .SRC to go on from. */
static src_listing listing;

/**
 * The debugging information's images: the program and the DLLs it was linked with, by the paths and bases the kernel
 * lists, read when the program is loaded, so that .DLL, .SYM and @ names cover them.
 */
static void sync_images(void)
{
    dos64_module_info info;

    insp_images_changed(&inspect);
    src_clear(&session);

    for(uint64_t i = 0; dos64_debug_module(i, &info) >= 0; i++) src_add_image(&session, info.path, info.address);
}

static char symbol_tree[SRC_PATH_SIZE];

// ----- Output

static void error_at(const char *line, const char *at)
{
    // MS-DOS DEBUG points at what it could not take, under the prompt's line.
    int column = (int)(at - line) + 1;

    printf("%*s^ Error\n", column, "");
}

// ----- Parsing

static const char *skip(const char *p)
{
    while(*p == ' ' || *p == '\t' || *p == ',') p++;

    return p;
}

/** A hexadecimal number. */
static bool number(const char **p, uint64_t *value)
{
    const char *s = skip(*p);

    if(!isxdigit((unsigned char)*s)) return false;

    uint64_t v      = 0;
    int      digits = 0;

    while(isxdigit((unsigned char)*s))
    {
        int d = isdigit((unsigned char)*s) ? *s - '0' : toupper((unsigned char)*s) - 'A' + 10;

        v = v << 4 | (uint64_t)d;
        s++;

        if(++digits > 16) return false;
    }

    *value = v;
    *p     = s;
    return true;
}

static bool at_end(const char *p) { return !*skip(p); }

/**
 * Whether @name gives a function's first instruction, for U, which shows its prologue too; elsewhere it gives the end
 * of its prologue, as a breakpoint on it stops, where its arguments are in place.
 */
static bool resolve_entries;

/**
 * An address: below 10000h, where DOS64 maps nothing, an offset in the work area, as DEBUG's addresses were offsets
 * in its segment; any other value is the address itself.
 */
static bool parse_address(const char **p, uint64_t *value)
{
    const char *s = skip(*p);

    // @name or @file:line, from the program's debugging information.
    if(*s == '@')
    {
        size_t length = strcspn(s + 1, " \t,");

        bool found = resolve_entries ? src_resolve_entry(&session, s + 1, length, value)
                                     : src_resolve(&session, s + 1, length, value);

        if(!found) return false;

        *p = s + 1 + length;
        return true;
    }

    if(!number(p, value)) return false;

    if(*value < WORK_SIZE) *value += (uint64_t)dbg.work;

    return true;
}

/** A range: "start end" or "start L length"; @p length is the default length when only the start is given. */
static bool range(const char **p, uint64_t *start, uint64_t *count, uint64_t default_start, uint64_t length)
{
    const char *s = skip(*p);

    if(!*s)
    {
        *start = default_start;
        *count = length;
        return true;
    }

    if(!parse_address(&s, start)) return false;

    s = skip(s);

    if(toupper((unsigned char)*s) == 'L')
    {
        s++;

        if(!number(&s, count) || !*count) return false;
    }
    else if(isxdigit((unsigned char)*s) || *s == '@')
    {
        uint64_t end;

        if(!parse_address(&s, &end) || end < *start) return false;

        *count = end - *start + 1;
    }
    else
        *count = length;

    *p = s;
    return true;
}

/** A list of bytes and quoted strings, as E, F and S take. */
static bool list(const char **p, uint8_t *out, size_t size, size_t *count)
{
    const char *s = skip(*p);

    *count = 0;

    while(*s)
    {
        if(*s == '\'' || *s == '"')
        {
            char quote = *s++;

            while(*s && !(*s == quote && s[1] != quote))
            {
                if(*s == quote) s++;
                if(*count >= size) return false;

                out[(*count)++] = (uint8_t)*s++;
            }

            if(*s != quote) return false;

            s = skip(s + 1);
            continue;
        }

        uint64_t value;

        if(!number(&s, &value) || value > 0xFF || *count >= size) return false;

        out[(*count)++] = (uint8_t)value;
        s               = skip(s);
    }

    *p = s;
    return *count > 0;
}

// ----- Memory

static size_t read_memory(uint64_t address, void *buffer, size_t bytes)
{
    int64_t n = dos64_debug_read(address, buffer, bytes);

    return n > 0 ? (size_t)n : 0;
}

static bool write_memory(uint64_t address, const void *buffer, size_t bytes)
{ return dos64_debug_write(address, buffer, bytes) == (int64_t)bytes; }

// ----- Frames and expressions

// DWARF's numbers of the general registers and RIP (dwexpr.h) to their slots in dos64_debug_registers.
static const int dwarf_slots[] = {0, 3, 2, 1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

static void inspect_registers(cfi_regs *regs)
{
    const uint64_t *slots = &dbg.registers.rax;

    memset(regs, 0, sizeof(*regs));

    for(unsigned reg = 0; reg < sizeof(dwarf_slots) / sizeof(dwarf_slots[0]); reg++)
        cfi_regs_set(regs, reg, slots[dwarf_slots[reg]]);
}

static bool inspect_read(void *user, uint64_t address, void *buffer, size_t size)
{
    (void)user;
    return dos64_debug_read(address, buffer, size) == (int64_t)size;
}

static bool inspect_write(void *user, uint64_t address, const void *buffer, size_t size)
{
    (void)user;
    return dos64_debug_write(address, buffer, size) == (int64_t)size;
}

static bool inspect_set_register(void *user, unsigned reg, uint64_t value)
{
    (void)user;

    if(reg >= sizeof(dwarf_slots) / sizeof(dwarf_slots[0])) return false;

    (&dbg.registers.rax)[dwarf_slots[reg]] = value;
    return true;
}

/**
 * Gives the frames the program's registers before a command uses them: none without a program, and those R changed
 * since the stop, which choose frame 0 again.
 */
static void inspect_sync(void)
{
    cfi_regs regs;

    if(!dbg.running)
    {
        insp_ended(&inspect);
        return;
    }

    inspect_registers(&regs);

    if(!inspect.stack.stopped || memcmp(&regs, &inspect.stack.registers, sizeof(regs)))
        stk_stopped(&inspect.stack, &regs);
}

/** The program stopped: its frames are walked again, and the expressions of .W shown. */
static void inspect_stopped(void)
{
    cfi_regs regs;

    inspect_registers(&regs);
    insp_stopped(&inspect, &regs, stdout);
}

// ----- Registers

static const char *const register_names[] = {"RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP", "RSP", "R8",
                                             "R9",  "R10", "R11", "R12", "R13", "R14", "R15", "RIP", "RFL"};

static uint64_t *register_slot(int index) { return &dbg.registers.rax + index; }

static void show_flags(uint64_t flags)
{
    static const struct
    {
        uint64_t    bit;
        const char *set, *clear;
    } names[] = {
        {0x800, "OV", "NV"},
        {0x400, "DN", "UP"},
        {0x200, "EI", "DI"},
        {0x080, "NG", "PL"},
        {0x040, "ZR", "NZ"},
        {0x010, "AC", "NA"},
        {0x004, "PE", "PO"},
        {0x001, "CY", "NC"},
    };

    for(unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        printf("%s%s", i ? " " : "", flags & names[i].bit ? names[i].set : names[i].clear);
}

/** One line of U: the address, the bytes, the instruction; the address after it. */
static uint64_t unassemble_one(uint64_t address)
{
    uint8_t         code[X86_MAX_LENGTH];
    size_t          n = read_memory(address, code, sizeof(code));
    x86_instruction in;

    if(!n)
    {
        printf("%016llX ??\n", (unsigned long long)address);
        return address + 1;
    }

    x86_decode(code, n, address, 64, &in);

    char bytes[40] = "";

    for(unsigned i = 0; i < in.length && i < 10; i++)
        snprintf(bytes + strlen(bytes), sizeof(bytes) - strlen(bytes), "%02X", code[i]);

    printf("%016llX %-20s %s", (unsigned long long)address, bytes, in.text);

    // The memory operand's value, as DEBUG shows it for the next instruction.
    return address + in.length;
}

// The general registers' slots are in the order RAX, RBX, RCX, RDX, RSI, RDI, RBP, RSP, R8...: the decoder numbers
// them RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8... Map one to the other for the memory operand above.
static int decoder_to_slot(int number)
{
    static const int map[16] = {0, 2, 3, 1, 7, 6, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15};

    return number >= 0 && number < 16 ? map[number] : number;
}

static void show_registers(void)
{
    for(int i = 0; i < 16; i++)
        printf("%s%-3s=%016llX%s", i % 4 ? "  " : "", register_names[i], (unsigned long long)*register_slot(i),
               i % 4 == 3 ? "\n" : "");

    printf("RIP=%016llX  ", (unsigned long long)dbg.registers.rip);
    show_flags(dbg.registers.rflags);
    printf("\n");

    uint8_t         code[X86_MAX_LENGTH];
    size_t          n = read_memory(dbg.registers.rip, code, sizeof(code));
    x86_instruction in;

    unassemble_one(dbg.registers.rip);

    // The value of the memory operand the next instruction uses.
    if(n)
    {
        x86_decode(code, n, dbg.registers.rip, 64, &in);

        // APX's R16 to R31 are not among the registers DEBUG keeps: an address made with them is not shown.
        if(in.valid && in.memory.present && in.memory.size && in.memory.size <= 8 && in.memory.segment < 4 &&
           in.memory.base < 16 && in.memory.index < 16)
        {
            uint64_t address = in.memory.rip ? in.memory.address : (uint64_t)in.memory.displacement;

            if(!in.memory.rip)
            {
                if(in.memory.base >= 0 && in.memory.base < 16)
                    address += *register_slot(decoder_to_slot(in.memory.base));
                if(in.memory.index >= 0) address += *register_slot(decoder_to_slot(in.memory.index)) * in.memory.scale;
            }

            uint64_t value = 0;

            if(read_memory(address, &value, in.memory.size) == in.memory.size)
                printf("  [%016llX]=%0*llX", (unsigned long long)address, in.memory.size * 2,
                       (unsigned long long)value);
        }
    }

    printf("\n");
    dbg.unassemble_at = dbg.registers.rip;
}

// ----- Running

/** Makes sure there is a program to run: the empty one, running the work area's code, when none was loaded. */
static bool ensure_program(void)
{
    if(dbg.running) return true;

    dos64_debug_registers registers;

    if(view_debug_load(NULL, dbg.arguments, &registers) < 0)
    {
        printf("Cannot make a program to run the code in\n");
        return false;
    }

    // The empty program's stack, the work area's offset 100h.
    uint64_t rip = dbg.registers.rip ? dbg.registers.rip : (uint64_t)dbg.work + LOAD_OFFSET;

    registers.rip     = rip;
    registers.rflags  = dbg.registers.rflags ? dbg.registers.rflags : 0x202;
    dbg.registers.rsp = registers.rsp;
    dbg.running       = true;
    dbg.executable    = false;
    watch_apply();

    // The other registers stay as the user set them.
    dbg.registers.rip    = registers.rip;
    dbg.registers.rflags = registers.rflags;
    return true;
}

/**
 * Runs the program once: one step, or until one of the @p count addresses of @p breaks, whose INT 3 go in for the run
 * and come out again. A stop at one of them is before its INT 3. The event's kind.
 */
static int64_t run_once(bool step, const uint64_t *breaks, size_t count, dos64_debug_event *event)
{
    uint8_t *saved  = count ? malloc(count) : NULL;
    bool    *placed = count ? calloc(count, sizeof(*placed)) : NULL;

    if(count && (!saved || !placed))
    {
        free(saved);
        free(placed);
        return -DOS64_E_NO_MEMORY;
    }

    for(size_t i = 0; i < count; i++)
    {
        static const uint8_t int3 = 0xCC;

        if(read_memory(breaks[i], &saved[i], 1) == 1 && write_memory(breaks[i], &int3, 1)) placed[i] = true;
    }

    int64_t kind = dos64_debug_run(&dbg.registers, step ? DOS64_DEBUG_STEP : 0, event);

    for(size_t i = 0; i < count; i++)
        if(placed[i])
        {
            write_memory(breaks[i], &saved[i], 1);

            if(kind == DOS64_DEBUG_EVENT_BREAKPOINT && dbg.registers.rip - 1 == breaks[i]) dbg.registers.rip--;
        }

    free(saved);
    free(placed);
    return kind;
}

/** Says why the program stopped, but for a step or a breakpoint. False when it is gone. */
static bool report(int64_t kind, const dos64_debug_event *event)
{
    if(kind == DOS64_DEBUG_EVENT_ENDED)
    {
        unsigned ending = (unsigned)(event->exit_code >> 8 & 0xFF);

        if(ending == DOS64_ENDED_NORMALLY)
            printf("\nProgram terminated normally (%u)\n", (unsigned)(event->exit_code & 0xFF));
        else if(ending == DOS64_ENDED_CTRL_C)
            printf("\nProgram terminated by Ctrl-C\n");
        else if(ending == DOS64_ENDED_RESIDENT)
            printf("\nProgram terminated and stayed resident\n");
        else
            printf("\nProgram terminated (%u)\n", ending);

        dbg.running       = false;
        dbg.executable    = false;
        dbg.ended         = true;
        dbg.registers.rip = 0;
        return false;
    }

    if(watch_report(event)) return true;

    if(kind == DOS64_DEBUG_EVENT_BREAK)
        printf("Stopped by Ctrl+Break\n");
    else if(kind == DOS64_DEBUG_EVENT_EXCEPTION)
    {
        printf("Exception %02X", event->vector);

        if(event->vector == 14)
            printf(" (page fault at %016llX, error %llX)", (unsigned long long)event->address,
                   (unsigned long long)event->error_code);
        else if(event->vector == 13)
            printf(" (general protection, error %llX)", (unsigned long long)event->error_code);
        else if(event->vector == 6)
            printf(" (invalid opcode)");
        else if(event->vector == 0)
            printf(" (divide error)");

        printf("\n");
    }
    else if(kind < 0)
    {
        printf("Cannot run the program\n");
        return false;
    }

    return true;
}

static bool among(const uint64_t *list, size_t count, uint64_t address)
{
    for(size_t i = 0; i < count; i++)
        if(list[i] == address) return true;

    return false;
}

dos64_debug_registers *ctl_registers(void) { return &dbg.registers; }

const src_session *ctl_session(void) { return &session; }

size_t ctl_read(uint64_t address, void *buffer, size_t bytes) { return read_memory(address, buffer, bytes); }

void ctl_stopped(void) { inspect_stopped(); }

bp_table *ctl_breakpoints(void) { return &breakpoints; }

dbg_inspect *ctl_inspect(void)
{
    inspect_sync();
    return &inspect;
}

bool ctl_loaded(void) { return dbg.running; }

bool ctl_quitting(void) { return dbg.quit; }

/** A breakpoint's condition, in frame 0 of the program where it stopped. */
static bool condition_truth(void *user, const char *text, bool *truth, char *error, size_t error_size)
{
    (void)user;

    inspect_sync();
    return insp_truth(&inspect, text, truth, error, error_size);
}

ctl_result ctl_run(bool step, const uint64_t *breaks, size_t count)
{
    // After the program's end, L loads it again, or G =address runs the work area's code in a new empty program.
    if(dbg.ended)
    {
        printf("No program is running\n");
        return CTL_GONE;
    }

    if(!ensure_program()) return CTL_GONE;

    uint64_t *all = malloc((count + BP_MAX * BP_PLACES) * sizeof(*all));

    if(!all)
    {
        printf("Insufficient memory\n");
        return CTL_GONE;
    }

    ctl_result result;

    // The run's own breakpoints, then those of .BP.
    if(count) memcpy(all, breaks, count * sizeof(*all));

    for(;;)
    {
        dos64_debug_event event;
        int64_t           kind = DOS64_DEBUG_EVENT_STEP;
        uint64_t          rip  = dbg.registers.rip;

        // From a breakpoint, its instruction runs first, without the INT 3 that is on it.
        if(step || bp_at(&breakpoints, rip) || among(breaks, count, rip)) kind = run_once(true, NULL, 0, &event);

        if(!step && kind == DOS64_DEBUG_EVENT_STEP)
        {
            size_t mine = bp_addresses(&breakpoints, all + count, BP_MAX * BP_PLACES);

            kind = run_once(false, all, count + mine, &event);
        }

        if(kind == DOS64_DEBUG_EVENT_STEP)
        {
            result = CTL_STOPPED;
            break;
        }

        if(kind == DOS64_DEBUG_EVENT_BREAKPOINT && among(breaks, count, dbg.registers.rip))
        {
            result = CTL_STOPPED;
            break;
        }

        if(kind == DOS64_DEBUG_EVENT_BREAKPOINT)
        {
            bp_decision decision = bp_hit(&breakpoints, dbg.registers.rip, condition_truth, NULL, stdout);

            if(decision == BP_GO_ON) continue;

            // A breakpoint of .BP, or the program's own INT 3.
            result = CTL_SHOWN;
            break;
        }

        result = report(kind, &event) ? CTL_SHOWN : CTL_GONE;
        break;
    }

    free(all);
    return result;
}

/** The next instruction, for P: its length and whether P steps over it. */
static bool steps_over(uint64_t address, uint64_t *next)
{
    uint8_t         code[X86_MAX_LENGTH];
    size_t          n = read_memory(address, code, sizeof(code));
    x86_instruction in;

    if(!n) return false;

    x86_decode(code, n, address, 64, &in);
    *next = address + in.length;

    return in.flow == X86_FLOW_CALL || in.flow == X86_FLOW_INTERRUPT || in.flow == X86_FLOW_REPEAT ||
           !strncmp(in.text, "LOOP", 4);
}

/** "=address" before G, P and T's other arguments. */
static bool start_address(const char **p)
{
    const char *s = skip(*p);

    if(*s != '=') return true;

    s++;

    uint64_t address;

    if(!parse_address(&s, &address)) return false;

    dbg.registers.rip = address;
    dbg.ended         = false;
    *p                = s;
    return true;
}

// ----- Commands

/**
 * A jump or call's target below 10000h is an offset in the work area, as other addresses are: it is written out as
 * the address it is for the assembler.
 */
static void target_in_work_area(const char *line, char *out, size_t size)
{
    const char *p = skip(line);
    size_t      n = strcspn(p, " \t");
    char        mnemonic[16];

    snprintf(out, size, "%s", line);
    snprintf(mnemonic, sizeof(mnemonic), "%.*s", (int)(n < 15 ? n : 15), p);

    for(char *c = mnemonic; *c; c++) *c = (char)toupper((unsigned char)*c);

    if(mnemonic[0] != 'J' && strncmp(mnemonic, "CALL", 4) && strncmp(mnemonic, "LOOP", 4)) return;

    const char *operand = skip(p + n);

    // SHORT and NEAR stay; the number after them is the target.
    char prefix[16] = "";

    if(!dos64_strnicmp(operand, "SHORT ", 6) || !dos64_strnicmp(operand, "NEAR ", 5))
    {
        size_t k = (size_t)(strchr(operand, ' ') - operand) + 1;

        snprintf(prefix, sizeof(prefix), "%.*s", (int)k, operand);
        operand = skip(operand + k);
    }

    uint64_t    value;
    const char *end = operand;

    if(!number(&end, &value) || !at_end(end) || value >= WORK_SIZE) return;

    snprintf(out, size, "%s %s%llX", mnemonic, prefix, (unsigned long long)(value + (uint64_t)dbg.work));
}

static bool command_assemble(const char *args)
{
    uint64_t address = dbg.assemble_at;

    if(!at_end(args) && !parse_address(&args, &address)) return false;

    // One instruction a line, until an empty one.
    for(;;)
    {
        char line[LINE_SIZE];

        printf("%016llX ", (unsigned long long)address);
        fflush(stdout);

        if(!fgets(line, sizeof(line), stdin)) break;

        line[strcspn(line, "\r\n")] = '\0';

        if(!*skip(line)) break;

        uint8_t     bytes[256];
        const char *error;
        char        text[LINE_SIZE];

        target_in_work_area(line, text, sizeof(text));

        size_t n = x86_assemble(text, address, 64, bytes, sizeof(bytes), &error);

        if(!n || !write_memory(address, bytes, n))
        {
            // The line was typed after the address and a blank.
            printf("%*s^ Error\n", 17, "");
            continue;
        }

        address += n;
    }

    dbg.assemble_at = address;
    return true;
}

static bool command_compare(const char *args)
{
    uint64_t start, count, other;

    if(!range(&args, &start, &count, 0, 0) || !count || !parse_address(&args, &other) || !at_end(args)) return false;

    for(uint64_t i = 0; i < count; i++)
    {
        uint8_t a = 0, b = 0;

        read_memory(start + i, &a, 1);
        read_memory(other + i, &b, 1);

        if(a != b)
            printf("%016llX  %02X  %02X  %016llX\n", (unsigned long long)(start + i), a, b,
                   (unsigned long long)(other + i));
    }

    return true;
}

static bool command_dump(const char *args)
{
    uint64_t start, count;

    if(!range(&args, &start, &count, dbg.dump_at, 0x80) || !at_end(args)) return false;

    // Lines of 16 bytes on 16-byte boundaries, with the characters on the right.
    uint64_t end = start + count;

    for(uint64_t line = start & ~15ULL; line < end; line += 16)
    {
        uint8_t bytes[16];
        size_t  have = read_memory(line, bytes, 16);
        char    text[17];

        printf("%016llX ", (unsigned long long)line);

        for(int i = 0; i < 16; i++)
        {
            uint64_t at = line + (uint64_t)i;

            text[i] = ' ';

            if(at < start || at >= end)
                printf("   ");
            else if((size_t)i >= have)
            {
                printf(" ??");
                text[i] = '?';
            }
            else
            {
                printf("%c%02X", i == 8 ? '-' : ' ', bytes[i]);
                text[i] = bytes[i] >= 0x20 && bytes[i] < 0x7F ? (char)bytes[i] : '.';
            }
        }

        text[16] = '\0';
        printf("   %s\n", text);
    }

    dbg.dump_at = end;
    return true;
}

static bool command_enter(const char *args)
{
    uint64_t address;

    if(!parse_address(&args, &address)) return false;

    // With a list: written at once.
    if(!at_end(args))
    {
        uint8_t bytes[LINE_SIZE];
        size_t  count;

        if(!list(&args, bytes, sizeof(bytes), &count)) return false;

        write_memory(address, bytes, count);
        return true;
    }

    // Without one: each byte shown, and replaced by what is typed; - goes back, an empty line ends.
    for(;;)
    {
        uint8_t old = 0;
        char    line[LINE_SIZE];

        if(read_memory(address, &old, 1) != 1)
        {
            printf("%016llX  ??\n", (unsigned long long)address);
            return true;
        }

        printf("%016llX  %02X.", (unsigned long long)address, old);
        fflush(stdout);

        if(!fgets(line, sizeof(line), stdin)) return true;

        line[strcspn(line, "\r\n")] = '\0';

        const char *p = skip(line);

        if(!*p) return true;

        while(*p)
        {
            uint64_t value;

            if(*p == '-')
            {
                address--;
                p = skip(p + 1);
                continue;
            }

            if(!number(&p, &value) || value > 0xFF)
            {
                printf("        ^ Error\n");
                break;
            }

            uint8_t byte = (uint8_t)value;

            write_memory(address++, &byte, 1);
            p = skip(p);
        }
    }
}

static bool command_fill(const char *args)
{
    uint64_t start, count;
    uint8_t  pattern[LINE_SIZE];
    size_t   n;

    if(!range(&args, &start, &count, 0, 0) || !count || !list(&args, pattern, sizeof(pattern), &n)) return false;

    for(uint64_t i = 0; i < count; i++) write_memory(start + i, &pattern[i % n], 1);

    return true;
}

static bool command_go(const char *args, bool step, bool proceed)
{
    if(!start_address(&args)) return false;

    if(!step)
    {
        uint64_t breaks[MAX_BREAKS];
        int      count = 0;

        while(!at_end(args))
        {
            if(count >= MAX_BREAKS || !parse_address(&args, &breaks[count])) return false;

            count++;
        }

        ctl_result result = ctl_run(false, breaks, (size_t)count);

        if(result == CTL_GONE) return true;

        show_registers();

        // Stopped by a breakpoint of .BP, a watchpoint or Ctrl+Break: where in the source.
        if(result == CTL_SHOWN) src_show(&session, dbg.registers.rip, stdout);

        inspect_stopped();

        return true;
    }

    // T and P: a number of instructions.
    uint64_t times = 1;

    if(!at_end(args) && (!number(&args, &times) || !times || !at_end(args))) return false;

    for(uint64_t i = 0; i < times; i++)
    {
        uint64_t next;
        bool     alive;

        if(proceed && steps_over(dbg.registers.rip, &next))
            alive = ctl_run(false, &next, 1) != CTL_GONE;
        else
            alive = ctl_run(true, NULL, 0) != CTL_GONE;

        if(!alive) break;

        show_registers();
        inspect_stopped();
    }

    return true;
}

static bool command_hex(const char *args)
{
    uint64_t a, b;

    if(!number(&args, &a) || !number(&args, &b) || !at_end(args)) return false;

    printf("%016llX  %016llX\n", (unsigned long long)(a + b), (unsigned long long)(a - b));
    return true;
}

static bool command_port(const char *args, bool output)
{
    uint64_t port, value = 0;

    if(!number(&args, &port) || port > 0xFFFF) return false;
    if(output && (!number(&args, &value) || value > 0xFF)) return false;
    if(!at_end(args)) return false;

    int64_t result = dos64_debug_port((uint16_t)port, 1, (uint32_t)value, output);

    if(!output) printf("%02X\n", (unsigned)(result & 0xFF));

    return true;
}

static bool command_move(const char *args)
{
    uint64_t start, count, to;

    if(!range(&args, &start, &count, 0, 0) || !count || !parse_address(&args, &to) || !at_end(args)) return false;

    uint8_t *copy = malloc(count);

    if(!copy)
    {
        printf("Insufficient memory\n");
        return true;
    }

    size_t have = read_memory(start, copy, count);

    write_memory(to, copy, have);
    free(copy);
    return true;
}

static bool command_name(const char *args)
{
    const char *p = skip(args);
    size_t      n = strcspn(p, " \t");

    snprintf(dbg.name, sizeof(dbg.name), "%.*s", (int)n, p);
    snprintf(dbg.arguments, sizeof(dbg.arguments), "%s", p);
    return true;
}

/** Whether a file is a DOS64 program: an MZ header leading to a PE32+ for AMD64. */
static bool is_program(const uint8_t *data, size_t size)
{
    if(size < 0x40 || data[0] != 'M' || data[1] != 'Z') return false;

    uint32_t pe = (uint32_t)(data[0x3C] | data[0x3D] << 8 | data[0x3E] << 16 | (uint32_t)data[0x3F] << 24);

    return pe + 6 < size && !memcmp(data + pe, "PE\0\0", 4) && data[pe + 4] == 0x64 && data[pe + 5] == 0x86;
}

/** Absolute sectors, for L and W with a drive: drive 0 is A:. */
static bool sectors(uint64_t address, const char **args, bool write)
{
    uint64_t drive, first, count;

    if(!number(args, &drive) || !number(args, &first) || !number(args, &count) || !at_end(*args) || !count)
        return false;

    dos64_disk_info info;
    int             number_ = (int)drive + 1;

    if(dos64_ioctl(number_, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0)
    {
        printf("Invalid drive specification\n");
        return true;
    }

    size_t   bytes  = (size_t)(count * info.sector_size);
    uint8_t *buffer = malloc(bytes);

    if(!buffer)
    {
        printf("Insufficient memory\n");
        return true;
    }

    dos64_sector_request request = {.sector = first, .count = (uint32_t)count, .buffer = buffer};
    bool                 ok;

    if(write)
    {
        // Writing a volume's sectors needs it locked.
        read_memory(address, buffer, bytes);
        ok = dos64_ioctl(number_, DOS64_IOCTL_LOCK_VOLUME, 0) >= 0 &&
             dos64_ioctl(number_, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request) >= 0;
        dos64_ioctl(number_, DOS64_IOCTL_UNLOCK_VOLUME, 0);
    }
    else
    {
        ok = dos64_ioctl(number_, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;

        if(ok) write_memory(address, buffer, bytes);
    }

    free(buffer);

    if(!ok) printf("Disk error %s drive %c\n", write ? "writing" : "reading", (int)('A' + drive));

    return true;
}

static void load_file(uint64_t address)
{
    FILE *file = dbg.name[0] ? fopen(dbg.name, "rb") : NULL;

    if(!file)
    {
        printf(dbg.name[0] ? "File not found\n" : "File name must be specified\n");
        return;
    }

    fseek(file, 0, SEEK_END);

    long size = ftell(file);

    fseek(file, 0, SEEK_SET);

    uint8_t *data = size > 0 ? malloc((size_t)size) : NULL;
    size_t   have = data ? fread(data, 1, (size_t)size, file) : 0;

    fclose(file);

    if(data && is_program(data, have))
    {
        free(data);

        // A program is loaded stopped at its entry, in a program of its own.
        if(dbg.running) dos64_debug_end();

        const char *rest = dbg.arguments + strcspn(dbg.arguments, " \t");

        if(view_debug_load(dbg.name, rest, &dbg.registers) < 0)
        {
            printf("Cannot load %s\n", dbg.name);
            dbg.running = false;
            return;
        }

        dbg.running       = true;
        dbg.executable    = true;
        dbg.ended         = false;
        dbg.unassemble_at = dbg.assemble_at = dbg.registers.rip;
        watch_apply();

        // Its debugging information, found as D379 says, for the dot commands and @ symbols: the program's and its
        // DLLs', by the paths and bases the kernel lists; the breakpoints are found in them again.
        sync_images();
        bp_resolve(&breakpoints, &session);
        return;
    }

    // Any other file goes into memory, its size in RCX, as DEBUG gave it in BX:CX.
    if(have) write_memory(address, data, have);

    free(data);
    dbg.registers.rcx = have;
}

static bool command_load(const char *args, bool write)
{
    uint64_t address = (uint64_t)dbg.work + LOAD_OFFSET;

    if(!at_end(args))
    {
        if(!parse_address(&args, &address)) return false;

        if(!at_end(args)) return sectors(address, &args, write);
    }

    if(!write)
    {
        load_file(address);
        return true;
    }

    if(dbg.executable)
    {
        printf("EXE and HEX files cannot be written\n");
        return true;
    }

    if(!dbg.name[0])
    {
        printf("File name must be specified\n");
        return true;
    }

    uint64_t bytes = dbg.registers.rcx;
    uint8_t *data  = malloc(bytes ? bytes : 1);
    FILE    *file  = data ? fopen(dbg.name, "wb") : NULL;

    if(!file)
    {
        free(data);
        printf("Access denied\n");
        return true;
    }

    size_t have = read_memory(address, data, bytes);

    printf("Writing %016llX bytes\n", (unsigned long long)have);

    if(fwrite(data, 1, have, file) != have) printf("Disk full\n");

    fclose(file);
    free(data);
    return true;
}

static bool command_register(const char *args)
{
    const char *p = skip(args);

    if(!*p)
    {
        show_registers();
        return true;
    }

    char name[8];
    int  n = 0;

    while(isalnum((unsigned char)*p) && n < 7) name[n++] = (char)toupper((unsigned char)*p++);

    name[n] = '\0';

    if(!at_end(p)) return false;

    char line[LINE_SIZE];

    // F: the flags, by MS-DOS DEBUG's names.
    if(!strcmp(name, "F"))
    {
        show_flags(dbg.registers.rflags);
        printf("  -");
        fflush(stdout);

        if(!fgets(line, sizeof(line), stdin)) return true;

        static const struct
        {
            const char *name;
            uint64_t    bit;
            bool        set;
        } flags[] = {
            {"OV", 0x800,  true},
            {"NV", 0x800, false},
            {"DN", 0x400,  true},
            {"UP", 0x400, false},
            {"EI", 0x200,  true},
            {"DI", 0x200, false},
            {"NG", 0x080,  true},
            {"PL", 0x080, false},
            {"ZR", 0x040,  true},
            {"NZ", 0x040, false},
            {"AC", 0x010,  true},
            {"NA", 0x010, false},
            {"PE", 0x004,  true},
            {"PO", 0x004, false},
            {"CY", 0x001,  true},
            {"NC", 0x001, false},
        };

        for(char *t = strtok(line, " \t\r\n,"); t; t = strtok(NULL, " \t\r\n,"))
        {
            bool found = false;

            for(unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]) && !found; i++)
                if(!dos64_stricmp(t, flags[i].name))
                {
                    found = true;

                    if(flags[i].set)
                        dbg.registers.rflags |= flags[i].bit;
                    else
                        dbg.registers.rflags &= ~flags[i].bit;
                }

            if(!found)
            {
                printf("Bad flag\n");
                break;
            }
        }

        return true;
    }

    int index = -1;

    for(int i = 0; i < 18; i++)
        if(!strcmp(name, register_names[i])) index = i;

    if(!strcmp(name, "RFLAGS")) index = 17;

    if(index < 0)
    {
        printf("Bad register name\n");
        return true;
    }

    printf("%s %016llX\n:", register_names[index], (unsigned long long)*register_slot(index));
    fflush(stdout);

    if(!fgets(line, sizeof(line), stdin)) return true;

    const char *q = line;
    uint64_t    value;

    if(!*skip(q) || *skip(q) == '\r' || *skip(q) == '\n') return true;

    if(!number(&q, &value) || (*skip(q) && *skip(q) != '\r' && *skip(q) != '\n'))
    {
        printf(" ^ Error\n");
        return true;
    }

    *register_slot(index) = value;
    return true;
}

static bool command_search(const char *args)
{
    uint64_t start, count;
    uint8_t  pattern[LINE_SIZE];
    size_t   n;

    if(!range(&args, &start, &count, 0, 0) || !count || !list(&args, pattern, sizeof(pattern), &n)) return false;

    for(uint64_t i = 0; i + n <= count; i++)
    {
        uint8_t here[LINE_SIZE];

        if(read_memory(start + i, here, n) == n && !memcmp(here, pattern, n))
            printf("%016llX\n", (unsigned long long)(start + i));
    }

    return true;
}

static bool command_unassemble(const char *args)
{
    uint64_t start, count;

    resolve_entries = true;

    bool parsed = range(&args, &start, &count, dbg.unassemble_at, 0x20) && at_end(args);

    resolve_entries = false;

    if(!parsed) return false;

    uint64_t address = start;

    while(address < start + count)
    {
        address = unassemble_one(address);
        printf("\n");
    }

    dbg.unassemble_at = address;
    return true;
}

static void help(void)
{
    printf("A [address]                  Assembles instructions until an empty line\n"
           "C range address              Compares two blocks of memory\n"
           "D [range]                    Shows memory in hexadecimal and as text\n"
           "E address [list]             Changes bytes of memory\n"
           "F range list                 Fills memory with a list of bytes\n"
           "G [=address] [addresses]     Runs, until one of the addresses\n"
           "H value1 value2              Shows the sum and the difference\n"
           "I port                       Reads a byte from a port\n"
           "L [address] [drive first count]  Loads the named file, or sectors\n"
           "M range address              Copies a block of memory\n"
           "N [pathname] [arglist]       Names the file for L and W\n"
           "O port byte                  Writes a byte to a port\n"
           "P [=address] [number]        Steps over calls, loops and interrupts\n"
           "Q                            Quits\n"
           "R [register]                 Shows the registers, or changes one\n"
           "S range list                 Searches memory for a list of bytes\n"
           "T [=address] [number]        Steps one instruction at a time\n"
           "U [range]                    Unassembles instructions\n"
           "W [address] [drive first count]  Writes the named file, or sectors\n"
           "XA, XD, XM, XS               Expanded memory, which DOS64 does not have\n"
           ".WP [address|variable [W|R|X] [size]]\n"
           "                             Watches memory, code or a variable, or lists them\n"
           ".WPC n|*                     Clears a watchpoint, or all\n"
           ".BP place [IF expr] [HITS n] Breaks at a function, a file:line or an address\n"
           ".BL                          Lists the breakpoints\n"
           ".BC n|*, .BD n|*, .BE n|*    Clears, disables or enables a breakpoint, or all\n"
           ".S [n], .N [n]               Steps a line, or n, into calls (.S) or over (.N)\n"
           ".O                           Steps out of the function, to its caller\n"
           ".LINE address|name|file:line Shows the line of an address or a function, or\n"
           "                             the addresses of a line\n"
           ".SRC [file:line|name|address]\n"
           "                             Lists source lines where it stopped, or at a place\n"
           ".SYM name|address            Finds symbols, with * and ?, or one at an address\n"
           ".DLL                         Lists the images and their debugging information\n"
           ".K                           Shows the call stack\n"
           ".F [n]                       Chooses frame n, or shows the chosen one\n"
           ".V                           Shows the chosen frame's arguments and locals\n"
           ".P expr                      Shows a C or C++ expression in its type\n"
           ".P lvalue = expr             Sets a variable, member, element or register\n"
           ".W expr                      Shows an expression at every stop\n"
           ".WL                          Lists the expressions shown at every stop\n"
           ".WC n|*                      Stops showing an expression, or all\n"
           ".VR [register]               Shows the x87, SSE, AVX and AVX-512 registers\n"
           ".VIEW                        Shows the full-screen view; Alt+X leaves it\n"
           "Numbers are hexadecimal; a range is start end, or start L length. An address\n"
           "may be @name or @file:line. The . commands take numbers as C writes them:\n"
           "decimal, or hexadecimal after 0x. Ctrl+Break stops the program while it runs.\n");
}

/** .VR [register]: the stopped program's x87, SSE, AVX and AVX-512 registers, or one of them. */
static bool vector_command(const char *args)
{
    char name[16];
    int  length = 0;

    args = skip(args);

    while(*args && *args != ' ' && *args != '\t' && length + 1 < (int)sizeof(name)) name[length++] = *args++;

    name[length] = '\0';

    if(*skip(args)) return false;

    dos64_debug_vectors vectors;

    if(!dbg.running)
        printf("No program loaded\n");
    else if(dos64_debug_vector_registers(&vectors, 0) < 0)
        printf("The vector registers cannot be read\n");
    else
        return vr_print(&vectors, name, stdout);

    return true;
}

/** .SRC [place]: the source around the chosen frame's line, or a place, or after the lines listed last. */
static bool list_command(const char *args)
{
    dbg_stack *stack  = &inspect.stack;
    size_t     frames = dbg.running && stack->stopped ? stk_walk(stack) : 0;
    src_here   here   = {0};

    if(frames)
    {
        size_t chosen = stack->chosen < frames ? stack->chosen : 0;

        here.address = stack->frames[chosen].frame.pc;

        if(!stk_frame_position(stack, chosen, &here.file, &here.line)) here.file = NULL;
    }

    return src_list_command(&listing, &session, &breakpoints, &here, args, stdout);
}

/** The commands beginning with a dot: a word, then its arguments. */
static bool dot_command(const char *args)
{
    size_t length = 0;

    while(isalpha((unsigned char)args[length])) length++;

    if(length == 2 && !dos64_strnicmp(args, "WP", 2))
    {
        // A variable is found in the frame chosen with .F.
        dbg_expr_env env;

        stk_chosen_env(&inspect.stack, &env);
        return watch_command(args + 2, &dbg.registers, &env, &session);
    }
    if(length == 3 && !dos64_strnicmp(args, "WPC", 3)) return watch_clear_command(args + 3);
    if(length == 2 && !dos64_strnicmp(args, "VR", 2)) return vector_command(args + 2);
    if(length == 3 && !dos64_strnicmp(args, "SRC", 3)) return list_command(args + 3);
    if(length == 4 && !dos64_strnicmp(args, "VIEW", 4)) return view_command(args + 4);

    return false;
}

static void execute(const char *line)
{
    const char *p = skip(line);

    if(!*p) return;

    // The source-level commands are a dot and a word, which no MS-DOS DEBUG command starts with: the watchpoints',
    // then the debugging information's.
    if(*p == '.')
    {
        inspect_sync();

        // The ended program's variables are gone with its memory.
        if(dbg.ended && toupper((unsigned char)p[1]) == 'P' && (!p[2] || p[2] == ' ' || p[2] == '\t'))
        {
            printf("No program is running\n");
            return;
        }

        if(!dot_command(p + 1) && !src_command(&session, p, stdout) && !insp_command(&inspect, p, stdout) &&
           !bp_command(&breakpoints, &session, p, stdout) && !step_command(p))
            error_at(line, p);

        return;
    }

    char        letter = (char)toupper((unsigned char)*p);
    const char *args   = p + 1;
    bool        ok     = true;

    switch(letter)
    {
        case 'A':
            ok = command_assemble(args);
            break;
        case 'C':
            ok = command_compare(args);
            break;
        case 'D':
            ok = command_dump(args);
            break;
        case 'E':
            ok = command_enter(args);
            break;
        case 'F':
            ok = command_fill(args);
            break;
        case 'G':
            ok = command_go(args, false, false);
            break;
        case 'H':
            ok = command_hex(args);
            break;
        case 'I':
            ok = command_port(args, false);
            break;
        case 'L':
            ok = command_load(args, false);
            break;
        case 'M':
            ok = command_move(args);
            break;
        case 'N':
            ok = command_name(args);
            break;
        case 'O':
            ok = command_port(args, true);
            break;
        case 'P':
            ok = command_go(args, true, true);
            break;
        case 'Q':
            dbg.quit = at_end(args);
            ok       = dbg.quit;
            break;
        case 'R':
            ok = command_register(args);
            break;
        case 'S':
            ok = command_search(args);
            break;
        case 'T':
            ok = command_go(args, true, false);
            break;
        case 'U':
            ok = command_unassemble(args);
            break;
        case 'W':
            ok = command_load(args, true);
            break;
        case 'X':
            // DOS64 has no expanded memory.
            if(strchr("ADMS", toupper((unsigned char)*args)))
                printf("EMS not installed\n");
            else
                ok = false;

            break;
        case '?':
            help();
            break;
        default:
            ok = false;
            break;
    }

    if(!ok) error_at(line, p);
}

void ctl_execute(const char *line) { execute(line); }

/** True when @p path is a DOS program the VDM runs: an MZ program that is not a 64-bit one, or any other .COM file. */
static bool is_dos_program(const char *path)
{
    FILE *file = fopen(path, "rb");

    if(!file) return false;

    uint8_t header[4096];
    size_t  have = fread(header, 1, sizeof(header), file);

    fclose(file);

    if(have >= 2 && header[0] == 'M' && header[1] == 'Z') return !is_program(header, have);

    const char *dot = strrchr(path, '.');

    return dot && !strchr(dot, '\\') && !dos64_stricmp(dot, ".COM");
}

/**
 * Runs FreeDOS DEBUG in the VDM with the command line from argv[@p first] on, the program named in it by its short
 * name, which DOS programs can open. Returns its exit code.
 */
static int debug16(int argc, char **argv, int first)
{
    char path[LINE_SIZE], line[LINE_SIZE] = "";

    // It is in \DOS64\VDM, below DEBUG.EXE's own directory.
    const char *slash = argc ? strrchr(argv[0], '\\') : NULL;

    if(slash)
        snprintf(path, sizeof(path), "%.*s\\VDM\\DEBUG16.COM", (int)(slash - argv[0]), argv[0]);
    else
    {
        const char *comspec = getenv("COMSPEC");
        char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

        snprintf(path, sizeof(path), "%c:\\DOS64\\VDM\\DEBUG16.COM", drive);
    }

    for(int i = first; i < argc; i++)
    {
        char        short_name[LINE_SIZE];
        const char *word = argv[i];

        if(i == first && dos64_short_name(argv[i], short_name, sizeof(short_name)) >= 0) word = short_name;

        snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", i > first ? " " : "", word);
    }

    int64_t result = dos64_exec(path, line, NULL, 0);

    if(result < 0)
    {
        printf("Cannot start the 16-bit DEBUG, %s\n", path);
        return 1;
    }

    return (int)(result & 0xFF);
}

int main(int argc, char **argv)
{
    if(argc > 1 && !strcmp(argv[1], "/?"))
    {
        printf("Loads a program, stopped at its first instruction, or a file, to look at and\n"
               "change it, its memory and the disks.\n\n"
               "DEBUG [[drive:][path]filename [parameters]]\n"
               "DEBUG /16 [[drive:][path]filename [parameters]]\n\n"
               "  [drive:][path]filename  The program, or the file, to load.\n"
               "  parameters              The command line given to the program.\n"
               "  /16                     Starts the 16-bit DEBUG in the VDM, with or without\n"
               "                          a program.\n\n"
               "16-bit and DPMI programs go to the 16-bit DEBUG by themselves.\n"
               "A program built with debugging information is followed by its source: its\n"
               "debugging information is taken from the program, from a .DBG or PDB file\n"
               "beside it, from \\DOS64\\SYMBOLS, or from the directories DBGPATH lists.\n"
               "Stopped in it, DEBUG shows its call stack, its variables and C and C++\n"
               "expressions in their types, and sets them. Its command .VIEW shows the\n"
               "source, the registers, the stack, the variables and memory on one screen,\n"
               "with keys to step and to set breakpoints.\n"
               "Type ? at the - prompt for the list of commands.\n");
        return 0;
    }

    // 16-bit and DPMI programs are debugged in the VDM.
    if(argc > 1 && !dos64_stricmp(argv[1], "/16")) return debug16(argc, argv, 2);

    if(argc > 1 && is_dos_program(argv[1])) return debug16(argc, argv, 1);

    dbg.work = dos64_allocate(WORK_SIZE, DOS64_MEMORY_EXECUTE | DOS64_MEMORY_ZERO);

    if(!dbg.work)
    {
        printf("Insufficient memory\n");
        return 1;
    }

    // The symbol tree is SYMBOLS beside DEBUG.EXE, in \DOS64 (D379).
    const char *slash = strrchr(argv[0], '\\');

    if(slash) snprintf(symbol_tree, sizeof(symbol_tree), "%.*s\\SYMBOLS", (int)(slash - argv[0]), argv[0]);

    session.tree   = symbol_tree[0] ? symbol_tree : NULL;
    session.search = getenv("DBGPATH");
    insp_init(&inspect, &session, NULL, inspect_read, inspect_write, inspect_set_register);

    uint64_t origin      = (uint64_t)dbg.work + LOAD_OFFSET;
    dbg.dump_at          = origin;
    dbg.unassemble_at    = origin;
    dbg.assemble_at      = origin;
    dbg.registers.rip    = origin;
    dbg.registers.rflags = 0x202;

    // The file named on the command line, with its parameters.
    if(argc > 1)
    {
        char line[LINE_SIZE] = "";

        for(int i = 1; i < argc; i++)
            snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", i > 1 ? " " : "", argv[i]);

        command_name(line);
        load_file(origin);
    }

    char line[LINE_SIZE];

    while(!dbg.quit)
    {
        printf("-");
        fflush(stdout);

        if(!fgets(line, sizeof(line), stdin)) break;

        line[strcspn(line, "\r\n")] = '\0';
        execute(line);
    }

    if(dbg.running) dos64_debug_end();

    insp_images_changed(&inspect);
    src_clear(&session);

    return 0;
}
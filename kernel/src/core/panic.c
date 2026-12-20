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
 * @file panic.c
 * @brief Stopping the machine on a fatal error.
 *
 * The panic screen is drawn straight on the framebuffer with the built-in font, white on blue, and the same text goes
 * to COM1 tagged [panic]. It shows the message, the registers, the page fault details when there are any, and a stack
 * trace that follows the frame pointers the kernel is built with.
 */

#include <base/format.h>
#include <base/string.h>

#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/panic.h"
#include "dev/font.h"
#include "dev/framebuffer.h"
#include "dev/serial.h"

#define BACKGROUND 0x0000AA
#define FOREGROUND 0xFFFFFF
#define HIGHLIGHT  0xFFFF55
#define MARGIN     2  ///< Character cells left free around the text.
#define MAX_FRAMES 16

/** Where the next character of the panic screen goes. */
static struct
{
    uint32_t column;
    uint32_t row;
    uint32_t columns;
    uint32_t rows;
    uint32_t color;
} screen;

static volatile int panicking;

static void screen_putc(char c)
{
    if(!framebuffer_available()) return;

    if(c == '\n' || screen.column >= screen.columns)
    {
        screen.column = MARGIN;
        screen.row++;

        if(c == '\n') return;
    }

    if(screen.row >= screen.rows) return;

    framebuffer_draw_char(screen.column * FONT_WIDTH, screen.row * FONT_HEIGHT, (unsigned char)c, screen.color,
                          BACKGROUND);
    screen.column++;
}

/** Sends panic text to the screen and to COM1, tagging each serial line with [panic]. */
static void out(void *context, char c)
{
    static bool line_start = true;

    (void)context;

    if(line_start && klog_on_serial())
        for(const char *tag = "[panic] "; *tag; tag++) serial_putc(*tag);

    line_start = false;

    if(klog_on_serial()) serial_putc(c);

    screen_putc(c);

    if(c == '\n') line_start = true;
}

static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    base_vformat(out, NULL, format, args);
    va_end(args);
}

static void begin(void)
{
    cpu_disable_interrupts();

    // A fault while drawing the panic screen must not loop.
    if(panicking++) cpu_halt_forever();

    if(!framebuffer_available()) framebuffer_init();

    if(framebuffer_available())
    {
        framebuffer_fill(0, 0, framebuffer_width(), framebuffer_height(), BACKGROUND);
        screen.columns = framebuffer_width() / FONT_WIDTH - MARGIN;
        screen.rows    = framebuffer_height() / FONT_HEIGHT - 1;
        screen.row     = 1;
        screen.column  = MARGIN;
    }

    if(klog_on_serial()) serial_putc('\n');

    screen.color = HIGHLIGHT;
    say("DOS64 has stopped because of a fatal error.\n\n");
    screen.color = FOREGROUND;
}

/** True when an address can be read without faulting: in the direct map or in the kernel's own range. */
static bool readable(uint64_t address)
{
    if(address & 7) return false;

    if(address >= DIRECT_MAP_BASE && address < DIRECT_MAP_BASE + boot_info->direct_map_size - 16) return true;

    return address >= boot_info->kernel_virtual && address < boot_info->kernel_virtual + boot_info->kernel_size - 16;
}

static void stack_trace(uint64_t rbp)
{
    say("\nStack trace:\n");

    for(int i = 0; i < MAX_FRAMES && readable(rbp); i++)
    {
        uint64_t *frame        = (uint64_t *)rbp;
        uint64_t  return_point = frame[1];

        if(!return_point) break;

        say("  %016llx\n", (unsigned long long)return_point);

        if(frame[0] <= rbp) break;  // Frames must go up the stack.

        rbp = frame[0];
    }
}

static _Noreturn void end(void)
{
    screen.color = HIGHLIGHT;
    say("\nThe system is halted. Restart the computer.\n");
    cpu_halt_forever();
}

static void registers(const interrupt_frame *f)
{
    say("RAX %016llx  RBX %016llx  RCX %016llx  RDX %016llx\n", (unsigned long long)f->rax, (unsigned long long)f->rbx,
        (unsigned long long)f->rcx, (unsigned long long)f->rdx);
    say("RSI %016llx  RDI %016llx  RBP %016llx  RSP %016llx\n", (unsigned long long)f->rsi, (unsigned long long)f->rdi,
        (unsigned long long)f->rbp, (unsigned long long)f->rsp);
    say("R8  %016llx  R9  %016llx  R10 %016llx  R11 %016llx\n", (unsigned long long)f->r8, (unsigned long long)f->r9,
        (unsigned long long)f->r10, (unsigned long long)f->r11);
    say("R12 %016llx  R13 %016llx  R14 %016llx  R15 %016llx\n", (unsigned long long)f->r12, (unsigned long long)f->r13,
        (unsigned long long)f->r14, (unsigned long long)f->r15);
    say("RIP %016llx  RFLAGS %08llx  CS %04llx  SS %04llx\n", (unsigned long long)f->rip, (unsigned long long)f->rflags,
        (unsigned long long)f->cs, (unsigned long long)f->ss);
    say("CR2 %016llx  CR3 %016llx\n", (unsigned long long)read_cr2(), (unsigned long long)read_cr3());
}

_Noreturn void panic(const char *format, ...)
{
    va_list  args;
    uint64_t rbp;

    __asm__ volatile("mov %%rbp, %0" : "=r"(rbp));

    begin();
    va_start(args, format);
    base_vformat(out, NULL, format, args);
    va_end(args);
    say("\n");
    stack_trace(rbp);
    end();
}

_Noreturn void panic_exception(const interrupt_frame *f)
{
    begin();
    say("Exception %llu: %s, error code %llx\n\n", (unsigned long long)f->vector, exception_name(f->vector),
        (unsigned long long)f->error_code);

    if(f->vector == VECTOR_PAGE_FAULT)
        say("Page fault at %016llx: %s, %s access, in %s mode%s\n\n", (unsigned long long)read_cr2(),
            f->error_code & 1 ? "protection violation" : "page not present",
            f->error_code & 0x10 ? "instruction fetch"
            : f->error_code & 2  ? "write"
                                 : "read",
            f->error_code & 4 ? "user" : "kernel", f->error_code & 8 ? ", reserved bit set" : "");

    registers(f);
    stack_trace(f->rbp);
    end();
}
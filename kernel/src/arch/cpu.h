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
 * @file cpu.h
 * @brief Inline wrappers for x86-64 instructions the kernel uses.
 */

#ifndef DOS64_KERNEL_ARCH_CPU_H
#define DOS64_KERNEL_ARCH_CPU_H

#include <stdint.h>

static inline void outb(uint16_t port, uint8_t value) { __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port)); }

static inline void outw(uint16_t port, uint16_t value) { __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port)); }

static inline void outl(uint16_t port, uint32_t value) { __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port)); }

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;

    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));

    return value;
}

static inline uint16_t inw(uint16_t port)
{
    uint16_t value;

    __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));

    return value;
}

static inline uint32_t inl(uint16_t port)
{
    uint32_t value;

    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));

    return value;
}

/** Waits about a microsecond by writing to an unused port, as PC hardware drivers traditionally do. */
static inline void io_wait(void) { outb(0x80, 0); }

static inline uint64_t rdmsr(uint32_t msr)
{
    uint32_t low, high;

    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));

    return (uint64_t)high << 32 | low;
}

static inline void wrmsr(uint32_t msr, uint64_t value)
{ __asm__ volatile("wrmsr" : : "c"(msr), "a"((uint32_t)value), "d"((uint32_t)(value >> 32))); }

static inline void cpuid(uint32_t leaf, uint32_t subleaf, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{ __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(subleaf)); }

static inline uint64_t read_cr2(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr2, %0" : "=r"(value));

    return value;
}

static inline uint64_t read_cr3(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr3, %0" : "=r"(value));

    return value;
}

static inline void write_cr3(uint64_t value) { __asm__ volatile("mov %0, %%cr3" : : "r"(value) : "memory"); }

/** The debug registers: DR6 says which conditions were met, DR7 enables DR0 to DR3. */
static inline uint64_t read_dr6(void)
{
    uint64_t value;

    __asm__ volatile("mov %%dr6, %0" : "=r"(value));

    return value;
}

static inline void write_dr6(uint64_t value) { __asm__ volatile("mov %0, %%dr6" : : "r"(value)); }

static inline void write_dr7(uint64_t value) { __asm__ volatile("mov %0, %%dr7" : : "r"(value) : "memory"); }

/** Loads DR0 to DR3 with @p address. */
static inline void write_dr0_3(const uint64_t address[4])
{
    __asm__ volatile("mov %0, %%dr0\n"
                     "mov %1, %%dr1\n"
                     "mov %2, %%dr2\n"
                     "mov %3, %%dr3\n"
                     :
                     : "r"(address[0]), "r"(address[1]), "r"(address[2]), "r"(address[3]));
}

static inline void invlpg(uint64_t address) { __asm__ volatile("invlpg (%0)" : : "r"(address) : "memory"); }

static inline uint64_t rdtsc(void)
{
    uint32_t low, high;

    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));

    return (uint64_t)high << 32 | low;
}

static inline void cpu_disable_interrupts(void) { __asm__ volatile("cli" : : : "memory"); }

static inline void cpu_enable_interrupts(void) { __asm__ volatile("sti" : : : "memory"); }

/** Returns the flags register, to restore the interrupt flag later with cpu_restore_flags(). */
static inline uint64_t cpu_save_flags_and_disable(void)
{
    uint64_t flags;

    __asm__ volatile("pushfq; pop %0; cli" : "=r"(flags) : : "memory");

    return flags;
}

static inline void cpu_restore_flags(uint64_t flags)
{ __asm__ volatile("push %0; popfq" : : "r"(flags) : "memory", "cc"); }

/** Enables interrupts and waits for one, without a window in which an interrupt could be missed. */
static inline void cpu_wait_for_interrupt(void) { __asm__ volatile("sti; hlt" : : : "memory"); }

static inline _Noreturn void cpu_halt_forever(void)
{
    for(;;) __asm__ volatile("cli; hlt");
}

static inline void cpu_pause(void) { __asm__ volatile("pause"); }

#endif  // DOS64_KERNEL_ARCH_CPU_H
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
 * @file timer.c
 * @brief The system timer: a 1 kHz tick.
 */

#include "dev/timer.h"
#include "arch/apic.h"
#include "arch/cpu.h"
#include "arch/irq.h"
#include "core/log.h"
#include "core/panic.h"
#include "core/work.h"
#include "dev/hpet.h"
#include "dev/pit.h"

#define LAPIC_TIMER_PERIODIC (1U << 17)
#define LAPIC_DIVIDE_BY_16   0x3

/// The kernel's users of the tick, ten of them (the clock, the screen, the cache, the monitor, serial ports, the access
/// aids, beeps, ShowSounds, CD audio and the drivers' timers), with room.
#define MAX_CALLBACKS 16

static volatile uint64_t ticks;
static timer_callback    callbacks[MAX_CALLBACKS];

static uint64_t tick_hpet;  ///< hpet_microseconds() at the last tick.

static void tick(interrupt_frame *frame)
{
    (void)frame;
    ticks++;

    if(hpet_available()) tick_hpet = hpet_microseconds();

    for(int i = 0; i < MAX_CALLBACKS && callbacks[i]; i++) callbacks[i](ticks);
}

bool timer_on_tick(timer_callback callback)
{
    for(int i = 0; i < MAX_CALLBACKS; i++)
        if(!callbacks[i])
        {
            callbacks[i] = callback;
            return true;
        }

    klog("timer", "no room for another tick callback: something will not be called");
    return false;
}

/** Waits 10 ms with whichever clock is available. */
static void wait_10ms(void)
{
    if(hpet_available())
        hpet_delay_us(10000);
    else
        pit_wait_10ms();
}

/** True when the local APIC timer goes on while the CPU sleeps in a C-state (CPUID 6, EAX bit 2: ARAT). */
static bool apic_timer_always_runs(void)
{
    uint32_t a, b, c, d;

    cpuid(0, 0, &a, &b, &c, &d);

    if(a < 6) return false;

    cpuid(6, 0, &a, &b, &c, &d);

    return a & 4;
}

/**
 * Ticks with the PIT through the I/O APIC, an interrupt from outside the CPU that wakes it, and checks against the HPET
 * that the ticks come. False, with the PIT's interrupt let go, when they do not.
 */
static bool pit_tick(void)
{
    pit_start_periodic(TIMER_HZ);

    if(!irq_install_isa(0, tick)) return false;

    if(!hpet_available()) return true;

    uint64_t before = ticks;

    cpu_enable_interrupts();
    hpet_delay_us(50000);
    cpu_disable_interrupts();

    // 50 expected; chipsets whose PIT is gated give none.
    if(ticks - before >= 40 && ticks - before <= 60) return true;

    irq_remove_isa(0);
    klog("timer", "the PIT ticked %llu times in 50 ms", (unsigned long long)(ticks - before));
    return false;
}

void timer_init(void)
{
    hpet_init();

    if(!irq_uses_apic())
    {
        pit_start_periodic(TIMER_HZ);

        if(!irq_install_isa(0, tick)) panic("cannot route the PIT interrupt");

        klog("timer", "PIT tick at %u Hz", TIMER_HZ);
        return;
    }

    // Without ARAT the local APIC timer stops while the CPU sleeps in the deeper C-states that hlt may lead to, as on
    // AMD processors, and time would only go on when something else woke it (D079).
    if(!apic_timer_always_runs() && pit_tick())
    {
        klog("timer", "PIT tick at %u Hz: the local APIC timer stops while the CPU sleeps", TIMER_HZ);
        return;
    }

    // Count the local APIC timer down from the top for 10 ms to learn its rate.
    lapic_write(LAPIC_TIMER_DIVIDE, LAPIC_DIVIDE_BY_16);
    lapic_write(LAPIC_TIMER_INITIAL, 0xFFFFFFFF);
    wait_10ms();

    uint32_t elapsed = 0xFFFFFFFF - lapic_read(LAPIC_TIMER_CURRENT);
    uint32_t per_ms  = elapsed / 10;

    if(!per_ms) panic("the local APIC timer does not count");

    idt_set_handler(IRQ_VECTOR_TIMER, tick);
    lapic_write(LAPIC_TIMER_LVT, LAPIC_TIMER_PERIODIC | IRQ_VECTOR_TIMER);
    lapic_write(LAPIC_TIMER_INITIAL, per_ms * 1000 / TIMER_HZ);

    klog("timer", "local APIC timer tick at %u Hz, calibrated with the %s (%u kHz after the divider)", TIMER_HZ,
         hpet_available() ? "HPET" : "PIT", per_ms);
}

uint64_t timer_ticks(void) { return ticks; }

uint64_t timer_microseconds(void)
{
    uint64_t saved = cpu_save_flags_and_disable();
    uint64_t ms = ticks, since = hpet_available() && tick_hpet ? hpet_microseconds() - tick_hpet : 0;

    cpu_restore_flags(saved);

    // Within the tick, so the count never passes the next one however late its interrupt comes.
    return ms * 1000 + (since < 1000 ? since : 999);
}

uint64_t timer_dos_ticks(void) { return ticks * PIT_FREQUENCY / 65536 / TIMER_HZ; }

void timer_sleep(uint64_t milliseconds)
{
    // The tick under way has partly gone: one more, so that the wait is never shorter than asked.
    uint64_t until = milliseconds ? ticks + milliseconds + 1 : ticks;

    while(ticks < until) kernel_wait();
}
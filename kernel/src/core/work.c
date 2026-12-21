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
 * @file work.c
 * @brief Deferred work and the idle loop.
 */

#include "core/work.h"
#include "arch/cpu.h"
#include "core/log.h"
#include "dev/timer.h"

#define QUEUE_SIZE 256

typedef struct
{
    work_function function;
    void         *argument;
} work_item;

static work_item         queue[QUEUE_SIZE];
static volatile uint32_t head;  ///< Next item to run.
static volatile uint32_t tail;  ///< Next free slot.
static uint32_t          dropped;

static work_item safe_queue[QUEUE_SIZE / 8];
static uint32_t  safe_count;

bool work_defer(work_function function, void *argument)
{
    uint64_t flags = cpu_save_flags_and_disable();
    bool     full  = tail - head == QUEUE_SIZE;

    if(!full)
    {
        queue[tail % QUEUE_SIZE] = (work_item){function, argument};
        tail++;
    }
    else
        dropped++;

    cpu_restore_flags(flags);

    return !full;
}

void work_run_pending(void)
{
    if(head == tail && !dropped) return;

    for(;;)
    {
        uint64_t flags = cpu_save_flags_and_disable();

        if(head == tail)
        {
            cpu_restore_flags(flags);
            break;
        }

        work_item item = queue[head % QUEUE_SIZE];

        head++;
        cpu_restore_flags(flags);
        item.function(item.argument);
    }

    if(dropped)
    {
        klog("kernel", "deferred work queue overflowed, %u items dropped", dropped);
        dropped = 0;
    }
}

bool work_defer_safe(work_function function, void *argument)
{
    if(safe_count == sizeof(safe_queue) / sizeof(safe_queue[0])) return false;

    safe_queue[safe_count++] = (work_item){function, argument};
    return true;
}

void work_run_safe(void)
{
    // Work queued meanwhile runs too, after what came before it.
    for(uint32_t i = 0; i < safe_count; i++) safe_queue[i].function(safe_queue[i].argument);

    safe_count = 0;
}

void (*work_idle_hook)(void);

static uint64_t idle_microseconds;

static unsigned busy;

void work_busy_enter(void) { busy++; }

void work_busy_leave(void) { busy--; }

bool work_is_busy(void) { return busy != 0; }

void kernel_wait(void)
{
    work_run_pending();

    // TSR hooks run only when no file system operation waits halfway (D156).
    if(work_idle_hook && !busy) work_idle_hook();

    // Only halt when nothing is queued; "sti; hlt" takes the next interrupt even if it is already pending.
    cpu_disable_interrupts();

    if(head == tail)
    {
        // The time halted, for POWER (D205).
        uint64_t start = timer_microseconds();

        cpu_wait_for_interrupt();
        idle_microseconds += timer_microseconds() - start;
    }
    else
        cpu_enable_interrupts();
}

uint64_t work_idle_microseconds(void) { return idle_microseconds; }

_Noreturn void kernel_idle(void)
{
    for(;;) kernel_wait();
}
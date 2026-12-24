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
 * @file syscalls.h
 * @brief Registration of the smaller groups of syscalls, each in its own file.
 */

#ifndef DOS64_KERNEL_PROC_SYSCALLS_H
#define DOS64_KERNEL_PROC_SYSCALLS_H

/** Character and line input and output through the standard handles (console.c). */
void console_syscalls_init(void);

/** Takes the keyboard out of raw mode when the program that put it there ends. */
void console_process_ended(uint64_t process_id);

/** The installable file systems' attaching and functions: FS_ATTACH, FS_QUERY_ATTACH and FS_CTL (fsattach.c). */
void fsattach_syscalls_init(void);

/** Current drive, drive information and labels (drive.c). */
void drive_syscalls_init(void);

/** Device information, raw mode and input and output status (ioctl.c). */
void ioctl_syscalls_init(void);

/** Allocating, freeing, resizing and querying program memory (memory.c). */
void memory_syscalls_init(void);

/** The mouse, with INT 33h's functions (mouse.c). */
void mouse_syscalls_init(void);

/** Graphics tablets' pens: their pressure, tilt and buttons (pen.c). */
void pen_syscalls_init(void);

/** Registers the DPMI syscalls, which run DPMI clients natively for the VDM (D099). */
void dpmi_syscalls_init(void);

/** Removes the LDT of a process that ends. */
void dpmi_process_ended(uint64_t process_id);

/** Memory statistics and what is loaded, for MEM (sysinfo.c). */
void sysinfo_syscalls_init(void);

/** Debugging a program, for DEBUG (debug.c). */
void debug_syscalls_init(void);

struct process;

/** A debugger that ends ends the program it debugs. */
void debug_process_ended(struct process *p);

/** The settings of the serial and parallel ports (ports.c). */
void ports_syscalls_init(void);

/** UEFI variables, restarting and turning off (system.c). */
void system_syscalls_init(void);

/** Date, time, ticks and sleeping (time.c). */
void time_syscalls_init(void);

/** Video modes, the text screen, and later palettes, fonts and graphics (video.c). */
void video_syscalls_init(void);

/** LASTDRIVE=: how many drive letters there are, never fewer than the drives that exist. */
void drive_set_last(int letters);
int  drive_last(void);

#endif  // DOS64_KERNEL_PROC_SYSCALLS_H
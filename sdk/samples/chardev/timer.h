// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file timer.h
 * @brief What TIMER$, the character device of TIMER.SYS, gives and takes on its control channel, shared by TIMER.SYS
 * and TIMER.EXE as a DOS device driver's header was by its programs.
 *
 * A program reads a timer_status with DOS64_IOCTL_READ_CONTROL and writes a timer_command with
 * DOS64_IOCTL_WRITE_CONTROL, on a handle of TIMER$: binary structures, apart from the text that reading TIMER$ gives.
 */

#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

#define TIMER_SET   1  ///< The timer becomes value microseconds, running or stopped as it was.
#define TIMER_START 2  ///< The timer runs on from where it is.
#define TIMER_STOP  3  ///< The timer stops where it is, until started.
#define TIMER_RESET 4  ///< The timer goes back to 0 and runs.

/** What DOS64_IOCTL_WRITE_CONTROL takes: a command. */
typedef struct
{
    uint32_t command;  ///< TIMER_*.
    uint32_t reserved;
    uint64_t value;  ///< TIMER_SET's microseconds.
} timer_command;

/** What DOS64_IOCTL_READ_CONTROL gives: the timer, and how fine it is. */
typedef struct
{
    uint64_t microseconds;  ///< The timer now.
    uint64_t frequency;     ///< Counts a second of the counter it counts from.
    uint32_t resolution;    ///< Nanoseconds a count lasts, at least 1.
    uint32_t running;       ///< 1 while it runs, 0 while it is stopped.
    uint32_t readers;       ///< Opens of TIMER$ not closed yet, this one among them.
    uint32_t reserved;
} timer_status;

#endif  // TIMER_H
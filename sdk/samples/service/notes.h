// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file notes.h
 * @brief The NOTES multiplex service, which SERVICE.EXE offers while resident and CALLER.EXE calls: its name, its
 * functions and what they take, shared by both programs as a TSR's header was by its callers.
 *
 * A service is called by its name with a function number and one 64-bit argument, here a pointer: programs share
 * DOS64's address space, and the TSR reads and writes the caller's memory directly. Results are 0 or more, or a
 * negated DOS64_E_* code.
 */

#ifndef NOTES_H
#define NOTES_H

#include <stdint.h>

#define NOTES_SERVICE "NOTES"  ///< The name it is offered under.
#define NOTES_MAX     16       ///< Notes kept at most.
#define NOTES_LENGTH  80       ///< The longest note, with its terminating zero.

#define NOTES_VERSION 0  ///< (): the service's version, 0x0100 for 1.0: the call that tells it is there.
#define NOTES_ADD     1  ///< (const char *): keeps a note; returns how many there are.
#define NOTES_COUNT   2  ///< (): how many notes there are.
#define NOTES_GET     3  ///< (notes_entry *): copies the note of the entry's index.
#define NOTES_CLEAR   4  ///< (): forgets every note.
#define NOTES_UNLOAD  5  ///< (): the resident program unloads itself.

/** A note, as NOTES_GET gives it. */
typedef struct
{
    uint32_t index;  ///< In: from 0.
    uint32_t added;  ///< When it was added, in seconds since the TSR loaded.
    char     text[NOTES_LENGTH];
} notes_entry;

#endif  // NOTES_H
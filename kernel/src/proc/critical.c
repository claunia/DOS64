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
 * @file critical.c
 * @brief Critical errors: what INT 24h was, a drive or device that fails and a choice of what to do.
 *
 * When a syscall fails after noting a critical error, the program's critical-error handler chooses what to do, or,
 * without one, the user answers DOS's prompt on the console: "Not ready reading drive A" and "Abort, Retry, Ignore,
 * Fail?". Retry runs the syscall again; Ignore makes it return as if it had worked; Fail returns DOS's error 83 to the
 * program; Abort ends the program, which then ended by a critical error.
 */

#include <base/format.h>
#include <base/string.h>

#include "console/con.h"
#include "console/keyboard.h"
#include "core/syscall.h"
#include "core/work.h"
#include "mm/pmm.h"
#include "proc/callback.h"
#include "proc/critical.h"
#include "proc/process.h"
#include "proc/umem.h"

#define ALL_ACTIONS \
    (1 << DOS64_CRITICAL_IGNORE | 1 << DOS64_CRITICAL_RETRY | 1 << DOS64_CRITICAL_ABORT | 1 << DOS64_CRITICAL_FAIL)

static struct
{
    bool    noted;
    int     drive;
    char    device[16];
    bool    writing;
    int64_t ignored;
    uint8_t allowed;
} note;

void critical_note(int drive, const char *device, bool writing, int64_t ignored)
{
    note.noted   = true;
    note.drive   = drive;
    note.writing = writing;
    note.ignored = ignored;
    note.allowed = ALL_ACTIONS;
    base_strlcpy(note.device, device ? device : "", sizeof(note.device));
}

void critical_note_sharing(int drive, bool writing)
{
    critical_note(drive, NULL, writing, 0);
    note.allowed = 1 << DOS64_CRITICAL_RETRY | 1 << DOS64_CRITICAL_ABORT | 1 << DOS64_CRITICAL_FAIL;
}

static const char *error_text(uint16_t error)
{
    switch(error)
    {
        case DOS64_E_NOT_READY:
            return "Not ready";
        case DOS64_E_WRITE_PROTECT:
            return "Write protect error";
        case DOS64_E_SEEK:
            return "Seek error";
        case DOS64_E_READ_FAULT:
            return "Read fault error";
        case DOS64_E_WRITE_FAULT:
            return "Write fault error";
        case DOS64_E_SHARING_VIOLATION:
            return "Sharing violation";
        case DOS64_E_LOCK_VIOLATION:
            return "Lock violation";
        default:
            return "General failure";
    }
}

/** DOS's prompt on the console. Without a console the answer is Fail. */
static int prompt(const dos64_critical_error *e)
{
    char line[96];

    if(e->drive == 0xFF)
        base_snprintf(line, sizeof(line), "\r\n%s %s device %s\r\n", error_text(e->error),
                      e->writing ? "writing" : "reading", e->device);
    else
        base_snprintf(line, sizeof(line), "\r\n%s %s drive %c\r\n", error_text(e->error),
                      e->writing ? "writing" : "reading", 'A' + e->drive);

    con_print(line);

    // The choices the error allows, in DOS's order.
    static const struct
    {
        int         action;
        const char *word;
    } choices[] = {
        { DOS64_CRITICAL_ABORT,  "Abort"},
        { DOS64_CRITICAL_RETRY,  "Retry"},
        {DOS64_CRITICAL_IGNORE, "Ignore"},
        {  DOS64_CRITICAL_FAIL,   "Fail"},
    };

    char question[40] = "";

    for(unsigned i = 0; i < sizeof(choices) / sizeof(choices[0]); i++)
        if(e->allowed & 1 << choices[i].action)
        {
            if(question[0]) base_strlcat(question, ", ", sizeof(question));

            base_strlcat(question, choices[i].word, sizeof(question));
        }

    base_strlcat(question, "?", sizeof(question));

    // The answer is typed: a program that reads the keyboard raw or as key events, as the VDM does, gets its mode
    // back after it, or the prompt would wait for a key that never comes.
    int mode = keyboard_mode();

    if(mode != DOS64_KEYBOARD_MODE_NORMAL) keyboard_set_mode(DOS64_KEYBOARD_MODE_NORMAL);

    for(;;)
    {
        con_print(question);

        // Keys typed before the question do not answer it, as DOS took the answer with INT 21h function 0Ch.
        con_flush_input();

        int c = con_read_char(true, false, false);

        con_print("\r\n");

        for(unsigned i = 0; i < sizeof(choices) / sizeof(choices[0]); i++)
            if((e->allowed & 1 << choices[i].action) && (c | 0x20) == (choices[i].word[0] | 0x20))
            {
                if(mode != DOS64_KEYBOARD_MODE_NORMAL) keyboard_set_mode(mode);

                return choices[i].action;
            }
    }
}

/** Asks the program's handler, in its own memory, or the user. */
static int ask(process *p, const dos64_critical_error *e)
{
    if(!p->critical_handler) return prompt(e);

    // The handler cannot meet another critical error of its own.
    if(p->in_callback) return DOS64_CRITICAL_FAIL;

    // What the handler reads lives in the program's memory for the call.
    uint64_t at = umem_alloc(1, p->id, UMEM_WRITE | UMEM_SYSTEM);

    if(!at) return DOS64_CRITICAL_FAIL;

    base_memcpy((void *)at, e, sizeof(*e));

    bool    returned;
    int64_t answer = callback_call(p, p->critical_handler, at, 0, 0, 0, &returned);

    umem_free(at);

    if(!returned || answer < DOS64_CRITICAL_IGNORE || answer > DOS64_CRITICAL_FAIL) return DOS64_CRITICAL_ABORT;

    // An answer the error does not allow becomes Fail, as DOS made it, and a Fail it does not allow Abort.
    if(!(e->allowed & 1 << answer)) answer = DOS64_CRITICAL_FAIL;

    return e->allowed & 1 << answer ? (int)answer : DOS64_CRITICAL_ABORT;
}

/** The check of the dispatcher: true to run the syscall again. */
static bool check(int64_t *result)
{
    if(!result)
    {
        note.noted = false;
        return false;
    }

    if(!note.noted) return false;

    note.noted = false;

    uint16_t error = (uint16_t)-*result;

    // Only the errors DOS treated as critical.
    if(error != DOS64_E_NOT_READY && error != DOS64_E_WRITE_PROTECT && error != DOS64_E_SEEK &&
       error != DOS64_E_READ_FAULT && error != DOS64_E_WRITE_FAULT && error != DOS64_E_GENERAL_FAILURE &&
       error != DOS64_E_SHARING_VIOLATION && error != DOS64_E_LOCK_VIOLATION)
        return false;

    process *p = process_current();

    if(!p) return false;

    dos64_critical_error e;

    base_memset(&e, 0, sizeof(e));
    e.drive   = note.device[0] ? 0xFF : (uint8_t)note.drive;
    e.writing = note.writing;
    e.allowed = note.allowed;
    e.error   = error;
    base_strlcpy(e.device, note.device, sizeof(e.device));

    int64_t ignored = note.ignored;

    switch(ask(p, &e))
    {
        case DOS64_CRITICAL_RETRY:
            // The call is run again from its start, a safe point as any call's: a disk plugged back in while the
            // question waited gets its letters now, so that the retry finds it (D249).
            work_run_safe();
            return true;
        case DOS64_CRITICAL_IGNORE:
            *result = ignored;
            return false;
        case DOS64_CRITICAL_FAIL:
            *result = SYSCALL_ERROR(DOS64_E_FAIL_ON_CRITICAL);
            return false;
        default:
            user_end(USER_CRITICAL, 0);
    }
}

/** DOS64_SYS_CRITICAL_ASK: DOS's question, for a handler that chooses itself what the answer does. */
static int64_t sys_critical_ask(syscall_frame *frame)
{
    dos64_critical_error e;

    if(user_read(&e, (const void *)SYSCALL_ARG0(frame), sizeof(e)) < 0) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    e.device[sizeof(e.device) - 1] = '\0';
    e.allowed &= ALL_ACTIONS;

    if(!e.allowed) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return prompt(&e);
}

void critical_init(void)
{
    syscall_critical = check;
    syscall_register(DOS64_SYS_CRITICAL_ASK, sys_critical_ask);
}
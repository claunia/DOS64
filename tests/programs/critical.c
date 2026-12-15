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
 * @brief Checks critical errors through a handler, on LPT2, which the test VM does not have; the failure mask goes to
 * AUX.
 *
 * With "abort" on its command line it answers Abort and must end; with "prompt" it has no handler, for answering
 * the prompt from LEMU.
 */

#include "dos64.h"

static volatile int         calls;
static int                  answers[4];
static dos64_critical_error seen;

static int handler(const dos64_critical_error *e)
{
    seen = *e;

    return answers[calls++ & 3];
}

int main(dos64_pib *pib)
{
    int     failed = 0;
    int64_t lpt2   = DOS64_CALL3(DOS64_SYS_OPEN, "LPT2", DOS64_OPEN_WRITE, 0);

    if(lpt2 < 0) return test_report("CRITICAL.EXE", 1);

    if(!test_strcmp(pib->command_line, "prompt"))
    {
        int64_t result = test_write(lpt2, "x");

        test_write(DOS64_STDAUX, result == -DOS64_E_FAIL_ON_CRITICAL ? "CRITICAL.EXE: answered Fail\r\n"
                                 : result == 1                       ? "CRITICAL.EXE: answered Ignore\r\n"
                                                                     : "CRITICAL.EXE: other answer\r\n");
        return 0;
    }

    DOS64_CALL2(DOS64_SYS_SET_HANDLER, DOS64_HANDLER_CRITICAL_ERROR, handler);

    if(!test_strcmp(pib->command_line, "abort"))
    {
        answers[0] = DOS64_CRITICAL_ABORT;
        test_write(lpt2, "x");

        return 99;  // Never reached.
    }

    // Fail: the error comes back as DOS's error 83.
    answers[0] = DOS64_CRITICAL_FAIL;

    if(test_write(lpt2, "x") != -DOS64_E_FAIL_ON_CRITICAL || calls != 1) failed |= 1 << 1;
    if(seen.drive != 0xFF || !seen.writing || seen.error != DOS64_E_NOT_READY || test_strcmp(seen.device, "LPT2"))
        failed |= 1 << 2;

    // Ignore: the write looks done.
    calls      = 0;
    answers[0] = DOS64_CRITICAL_IGNORE;

    if(test_write(lpt2, "abc") != 3 || calls != 1) failed |= 1 << 3;

    // Retry runs the write again.
    calls      = 0;
    answers[0] = DOS64_CRITICAL_RETRY;
    answers[1] = DOS64_CRITICAL_FAIL;

    if(test_write(lpt2, "x") != -DOS64_E_FAIL_ON_CRITICAL || calls != 2) failed |= 1 << 4;

    // Abort ends the program.
    if(DOS64_CALL3(DOS64_SYS_EXEC, "C:\\TESTS\\CRITICAL.EXE", "abort", 0) != DOS64_ENDED_CRITICAL << 8)
        failed |= 1 << 5;

    return test_report("CRITICAL.EXE", failed);
}
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ctrlc.c
 * @brief A program that keeps control: Ctrl+C and Ctrl+Break caught and ignored, as INT 23h's handler did, a critical
 * error's question answered by the program, as INT 24h's handler did, and atexit() handlers that run however the
 * program ends.
 *
 * CTRLC [drive:] first reads the drive given, an empty CD-ROM drive for instance, whose "Not ready" error the program's
 * handler answers: Retry twice, then Fail. Then it waits: Ctrl+C and Ctrl+Break are counted and ignored, the third
 * ends the program with exit(), and Esc ends it by returning from main(). Its atexit() handlers run either way.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

#define ESC 0x1B

/**
 * What the handlers saw. They run in the middle of a system call the program made, so they only take note, and the
 * program reports it later: printing from a handler could break into a printf() of the program's that was under way.
 */
static volatile int         breaks;   ///< Ctrl+C and Ctrl+Break pressed.
static volatile int         retries;  ///< Times the critical-error handler answered Retry.
static dos64_critical_error last_error;

static int64_t break_was;  ///< The BREAK setting before the program changed it.

/**
 * The Ctrl+C handler, which DOS64 calls for Ctrl+C and for Ctrl+Break, after it has shown ^C. Returning 1 lets the
 * program go on; 0 would end it, "by Ctrl+C", without its atexit() handlers.
 */
static int on_break(void)
{
    breaks++;

    return 1;
}

/**
 * The critical-error handler: DOS64 asks it, instead of the user, what to do about a drive or device that failed.
 * Retry makes the system call try again, Fail makes it return DOS64_E_FAIL_ON_CRITICAL, Ignore makes it return as
 * though it had worked, and Abort ends the program. @p error->allowed says which of them this error takes.
 */
static int on_critical_error(const dos64_critical_error *error)
{
    last_error = *error;

    if(retries < 2 && error->allowed & 1 << DOS64_CRITICAL_RETRY)
    {
        retries++;
        return DOS64_CRITICAL_RETRY;
    }

    return DOS64_CRITICAL_FAIL;
}

/** atexit() handlers run in the reverse of the order they were registered in, at exit() or main()'s return. */
static void put_break_back(void)
{
    dos64_set_break((int)break_was);
    printf("atexit: BREAK put back %s\n", break_was ? "ON" : "OFF");
}

static void goodbye(void) { printf("atexit: %d breaks caught, goodbye\n", breaks); }

/** DOS's words for a critical error, as its prompt says them: "Not ready reading drive D". */
static void show_critical_error(void)
{
    const char *what;

    switch(last_error.error)
    {
        case DOS64_E_WRITE_PROTECT:
            what = "Write protect error";
            break;
        case DOS64_E_NOT_READY:
            what = "Not ready";
            break;
        case DOS64_E_SHARING_VIOLATION:
            what = "Sharing violation";
            break;
        case DOS64_E_LOCK_VIOLATION:
            what = "Lock violation";
            break;
        default:
            what = "General failure";
            break;
    }

    if(last_error.drive == 0xFF)
        printf("  The handler was asked about: %s %s device %s\n", what, last_error.writing ? "writing" : "reading",
               last_error.device);
    else
        printf("  The handler was asked about: %s %s drive %c\n", what, last_error.writing ? "writing" : "reading",
               'A' + last_error.drive);

    printf("  It answered Retry %d times, then Fail\n", retries);
}

int main(int argc, char **argv)
{
    // BREAK ON: a break is noticed after every system call, not only the console's, as the program's loop makes few.
    break_was = dos64_set_break(1);
    atexit(goodbye);
    atexit(put_break_back);

    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break);
    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)on_critical_error);

    if(argc > 1)
    {
        // A drive whose medium is missing: without the handler, DOS64 would ask the user "Abort, Retry, Fail?".
        char            pattern[] = "?:\\*.*";
        dos64_find_data data;

        pattern[0] = argv[1][0];
        printf("Reading drive %c:\n", pattern[0]);

        int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &data);

        if(search >= 0)
        {
            printf("  It is ready: %s is its first entry\n", data.name);
            dos64_find_close(search);
        }
        else if(-search == DOS64_E_FAIL_ON_CRITICAL)
        {
            printf("  It failed with error %lld, the critical error answered Fail\n", (long long)-search);
            show_critical_error();
        }
        else
            printf("  It failed with error %lld\n", (long long)-search);
    }

    printf("Press Ctrl+C or Ctrl+Break: each is caught and ignored, and the third ends the program with exit().\n");
    printf("Esc ends it by returning from main().\n");
    fflush(stdout);

    int shown = 0;

    for(;;)
    {
        // The console calls are where a break is seen; a key other than Esc is read and dropped.
        if(dos64_console_status() && dos64_console_read(0) == ESC)
        {
            printf("Esc: returning from main()\n");
            return 0;
        }

        if(breaks != shown)
        {
            shown = breaks;
            printf("Break %d caught and ignored\n", shown);
            fflush(stdout);

            if(shown >= 3)
            {
                printf("The third: ending with exit(3)\n");
                exit(3);
            }
        }

        dos64_sleep(20);
    }
}
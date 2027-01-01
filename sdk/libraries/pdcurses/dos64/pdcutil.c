// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdcutil.c
 * @brief The beep, waiting and the platform's name.
 */

#include "pdcdos64.h"

#include <threads.h>

void PDC_beep(void)
{
    PDC_LOG(("PDC_beep() - called\n"));

    dos64_beep(800, 100);
}

void PDC_napms(int ms)
{
    // C11's sleep lets the program's other threads run.
    const struct timespec time = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000};

    PDC_LOG(("PDC_napms() - called: ms=%d\n", ms));

    thrd_sleep(&time, NULL);
}

const char *PDC_sysname(void) { return "DOS64"; }
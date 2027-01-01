// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdcgetsc.c
 * @brief What the screen's size and cursor are.
 */

#include "pdcdos64.h"

#include <stdlib.h>

/** @p size, or less when the environment variable @p variable says so. */
static int limited(int size, const char *variable)
{
    const char *value = getenv(variable);

    return value && atoi(value) > 0 ? min(atoi(value), size) : size;
}

int PDC_get_columns(void)
{
    dos64_video_mode mode;

    return limited(dos64_video_get_mode(&mode) >= 0 && mode.columns ? mode.columns : 80, "COLS");
}

int PDC_get_rows(void)
{
    dos64_video_mode mode;

    return limited(dos64_video_get_mode(&mode) >= 0 && mode.rows ? mode.rows : 25, "LINES");
}

int PDC_get_cursor_mode(void)
{
    unsigned row, column, shape = 0;

    dos64_video_get_cursor(0, &row, &column, &shape);

    return (int)shape;
}
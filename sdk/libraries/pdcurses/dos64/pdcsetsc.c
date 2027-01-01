// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdcsetsc.c
 * @brief The cursor's shape and the meaning of the blink attribute.
 */

#include "pdcdos64.h"

int PDC_curs_set(int visibility)
{
    const int previous = SP->visibility;

    PDC_LOG(("PDC_curs_set() - called: visibility=%d\n", visibility));

    SP->visibility = visibility;

    if(visibility == 0)
        dos64_video_cursor_shape(0, 0, 1);
    else if(visibility == 2)  // The whole cell: DOS64 takes scan lines in sixteenths of it.
        dos64_video_cursor_shape(0, 15, 0);
    else
        dos64_video_cursor_shape((unsigned)(SP->orig_cursor >> 8) & 0xFF, (unsigned)SP->orig_cursor & 0xFF, 0);

    return previous;
}

void PDC_set_title(const char *title) { PDC_LOG(("PDC_set_title() - called: <%s>\n", title)); (void)title; }

int PDC_set_blink(bool blinkon)
{
    if(!SP || dos64_video_blink(blinkon) < 0) return ERR;

    if(SP->color_started) COLORS = blinkon ? 8 : 16;

    if(blinkon)
        SP->termattrs |= A_BLINK;
    else
        SP->termattrs &= ~A_BLINK;

    return OK;
}

int PDC_set_bold(bool boldon) { return boldon ? ERR : OK; }
// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdcscrn.c
 * @brief The screen: opening and closing it, its size and its colours.
 */

#include "pdcdos64.h"

#include <stdlib.h>

/* COLOR_PAIR to attribute encoding table. Curses' colours are numbered as the screen's are. */
static struct
{
    short f, b;
} atrtab[PDC_COLOR_PAIRS];

static uint16_t *saved_screen;
static int       saved_rows, saved_columns;
static int       saved_mode_rows[3];

/* The colours PDC_init_color() changed, as they were. */
static dos64_rgb saved_dac[16];
static unsigned  changed_dac;

/** The screen's mode: a text mode, 80x25 when it was none. */
static dos64_video_mode text_mode(void)
{
    dos64_video_mode mode = {0};

    if(dos64_video_get_mode(&mode) < 0 || !mode.columns || !mode.rows || mode.bits_per_pixel)
    {
        dos64_video_set_mode(DOS64_VIDEO_TEXT_80X25, 0);
        dos64_video_get_mode(&mode);
    }

    return mode;
}

/** The DAC register of one of the 16 colours, as the attribute palette says. */
static unsigned dac_index(short color)
{
    uint8_t registers[17];

    return dos64_video_get_palette(registers) >= 0 ? registers[color & 15] : (unsigned)(color & 15);
}

void PDC_scr_close(void)
{
    PDC_LOG(("PDC_scr_close() - called\n"));

    if(getenv("PDC_RESTORE_SCREEN") && saved_screen)
    {
        for(int row = 0; row < saved_rows; row++)
            dos64_video_write_cells((unsigned)row, 0, saved_screen + (size_t)row * (size_t)saved_columns,
                                    (size_t)saved_columns);

        free(saved_screen);
        saved_screen = NULL;
    }

    for(unsigned i = 0; i < 16; i++)
        if(changed_dac & (1U << i)) dos64_video_set_dac(dac_index((short)i), 1, &saved_dac[i]);

    changed_dac = 0;
    dos64_video_blink(1);
    reset_shell_mode();

    if(SP->visibility != 1) curs_set(1);

    /* The cursor to the bottom left, where what the program writes next goes. */
    PDC_gotoyx(PDC_get_rows() - 2, 0);
}

void PDC_scr_free(void) { free(SP); }

int PDC_scr_open(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    PDC_LOG(("PDC_scr_open() - called\n"));

    SP = calloc(1, sizeof(SCREEN));

    if(!SP) return ERR;

    const dos64_video_mode mode = text_mode();

    PDC_dos64_codepage();

    SP->orig_attr  = FALSE;
    SP->mono       = FALSE;
    SP->lines      = PDC_get_rows();
    SP->cols       = PDC_get_columns();
    SP->mouse_wait = PDC_CLICK_PERIOD;
    SP->audible    = TRUE;
    SP->termattrs  = A_COLOR | A_REVERSE | A_BLINK;

    dos64_video_set_page(0);

    if(getenv("PDC_RESTORE_SCREEN"))
    {
        saved_rows    = mode.rows;
        saved_columns = mode.columns;
        saved_screen  = malloc((size_t)saved_rows * (size_t)saved_columns * sizeof(uint16_t));

        if(saved_screen)
            for(int row = 0; row < saved_rows; row++)
                dos64_video_read_cells((unsigned)row, 0, saved_screen + (size_t)row * (size_t)saved_columns,
                                       (size_t)saved_columns);
    }

    SP->_preserve = getenv("PDC_PRESERVE_SCREEN") != NULL;

    PDC_dos64_keyboard(TRUE);

    return OK;
}

int PDC_resize_screen(int nlines, int ncols)
{
    PDC_LOG(("PDC_resize_screen() - called. Lines: %d Cols: %d\n", nlines, ncols));

    /* The 80-column text mode has 25, 43 or 50 rows. */
    if(nlines && (ncols == 0 || ncols == PDC_get_columns()))
        dos64_video_text_rows(nlines >= 50 ? 50 : nlines >= 43 ? 43 : 25);

    SP->orig_cursor = PDC_get_cursor_mode();
    PDC_set_blink(COLORS == 8);

    return OK;
}

void PDC_reset_prog_mode(void)
{
    PDC_LOG(("PDC_reset_prog_mode() - called.\n"));

    PDC_dos64_keyboard(TRUE);

    if(SP->color_started) PDC_set_blink(COLORS == 8);
}

void PDC_reset_shell_mode(void)
{
    PDC_LOG(("PDC_reset_shell_mode() - called.\n"));

    PDC_dos64_keyboard(FALSE);
}

void PDC_restore_screen_mode(int i)
{
    if(i >= 0 && i <= 2 && saved_mode_rows[i] && saved_mode_rows[i] != PDC_get_rows())
        dos64_video_text_rows((unsigned)saved_mode_rows[i]);
}

void PDC_save_screen_mode(int i)
{
    if(i >= 0 && i <= 2) saved_mode_rows[i] = PDC_get_rows();
}

void PDC_init_pair(short pair, short fg, short bg)
{
    atrtab[pair].f = fg;
    atrtab[pair].b = bg;
}

int PDC_pair_content(short pair, short *fg, short *bg)
{
    *fg = atrtab[pair].f;
    *bg = atrtab[pair].b;

    return OK;
}

bool PDC_can_change_color(void) { return TRUE; }

int PDC_color_content(short color, short *red, short *green, short *blue)
{
    dos64_rgb rgb;

    if(dos64_video_get_dac(dac_index(color), 1, &rgb) < 0) return ERR;

    *red   = (short)(DIVROUND((unsigned)rgb.red * 1000, 255));
    *green = (short)(DIVROUND((unsigned)rgb.green * 1000, 255));
    *blue  = (short)(DIVROUND((unsigned)rgb.blue * 1000, 255));

    return OK;
}

int PDC_init_color(short color, short red, short green, short blue)
{
    const unsigned index = dac_index(color);
    dos64_rgb      rgb   = {0};

    if(!(changed_dac & (1U << (color & 15))) && dos64_video_get_dac(index, 1, &saved_dac[color & 15]) >= 0)
        changed_dac |= 1U << (color & 15);

    rgb.red   = (uint8_t)(DIVROUND((unsigned)red * 255, 1000));
    rgb.green = (uint8_t)(DIVROUND((unsigned)green * 255, 1000));
    rgb.blue  = (uint8_t)(DIVROUND((unsigned)blue * 255, 1000));

    return dos64_video_set_dac(index, 1, &rgb) < 0 ? ERR : OK;
}
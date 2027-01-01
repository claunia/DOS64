// SPDX-License-Identifier: LicenseRef-PublicDomain
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Released to the public domain, as PDCurses' DOS platform is, which it follows.
 */
/**
 * @file pdcdos64.h
 * @brief What the files of PDCurses' DOS64 platform share.
 */

#ifndef PDCDOS64_H
#define PDCDOS64_H

#include <curspriv.h>
#include <string.h>

#include <dos64.h>

/** The byte that shows the Unicode character @p character in the screen's code page. */
unsigned char PDC_dos64_byte(unsigned character);

/** The Unicode character of the byte @p byte of the screen's code page. */
unsigned PDC_dos64_character(unsigned char byte);

/** Reads the screen's code page. */
void PDC_dos64_codepage(void);

/** The screen's size in character cells, and the virtual coordinates of the mouse in one cell. */
void PDC_dos64_mouse_cell(int *width, int *height);

/** Sets the keyboard to give key events (on), or back to characters. */
void PDC_dos64_keyboard(bool events);

#endif
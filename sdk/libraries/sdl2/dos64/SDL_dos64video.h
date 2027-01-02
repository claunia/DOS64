// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_dos64video.h
 * @brief What the DOS64 video driver and its keyboard and mouse show each other.
 */
#include "video/SDL_sysvideo.h"

/* SDL_dos64video.c. */

/** The window on the screen, NULL when none is shown. */
extern SDL_Window *SDL_DOS64_Window(void);

/** The screen's size. */
extern void SDL_DOS64_ScreenSize(int *width, int *height);

/** The window's pixel shown at the screen's @p x and @p y, the nearest one outside the picture. */
extern void SDL_DOS64_ToWindow(int x, int y, int *window_x, int *window_y);

/** The screen's pixel that shows the window's @p x and @p y. */
extern void SDL_DOS64_ToScreen(int window_x, int window_y, int *x, int *y);

/** Shows again rows @p top to @p bottom, not included, of the window's picture. */
extern void SDL_DOS64_Redraw(int top, int bottom);

/* SDL_dos64events.c. */

/** Sets up the mouse and its cursors, as the video driver starts. */
extern void SDL_DOS64_InitMouse(void);

/** Takes the keyboard's events, once there is a window to give them to. */
extern void SDL_DOS64_StartInput(void);

/** Gives the keyboard back to the console. */
extern void SDL_DOS64_StopInput(void);

/** Gives SDL what the keyboard and the mouse did. */
extern void SDL_DOS64_PumpInput(void);

/** The cursor to draw over the window's picture, NULL for none, and where its top left corner is in the window. */
extern SDL_Surface *SDL_DOS64_Cursor(int *x, int *y);
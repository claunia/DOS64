// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64.h
 * @brief The text-mode user interface on DOS64's screen and keyboard.
 */

#ifndef DOS64_TUI_DOS64_H
#define DOS64_TUI_DOS64_H

#include <tui/tui.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Opens a screen as large as the text screen, saving what it shows and the cursor, and shows the mouse cursor;
     * @p theme NULL for MS-DOS's. False when the screen cannot be read or memory is short.
     */
    bool tui_dos64_open(tui_screen *screen, const tui_theme *theme);

    /** Whether the screens opened from now on use the mouse, as they do unless told not to. */
    void tui_dos64_use_mouse(bool enabled);

    /** Puts back what the screen showed, and the cursor, and frees the screen. */
    void tui_dos64_close(tui_screen *screen);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TUI_DOS64_H
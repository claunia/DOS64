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
 * @file viewlay.h
 * @brief What DEBUG's full-screen view computes without the screen: where its panes go, which commands of its
 * command line run the program or ask for more, its command line's editing, and the lines of its panes' text.
 *
 * view.c draws the view with lib/tui; this part is the host's to test.
 */

#ifndef DOS64_DEBUG_VIEWLAY_H
#define DOS64_DEBUG_VIEWLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define VIEW_MIN_COLUMNS 80
#define VIEW_MIN_ROWS    25
#define VIEW_RIGHT_WIDTH 23  ///< The registers' column: "RAX 0000000000000000" and DEBUG's flags line.
#define VIEW_LINE_SIZE   512
#define VIEW_LOG_LINES   256
#define VIEW_LOG_WIDTH   160

    /** The view's panes, in the order F6 goes through them. */
    typedef enum
    {
        VIEW_PANE_CODE,       ///< The source, or the instructions mixed with the source lines.
        VIEW_PANE_STACK,      ///< The call stack.
        VIEW_PANE_LOCALS,     ///< The chosen frame's arguments and locals.
        VIEW_PANE_MEMORY,     ///< Memory, eight bytes a line.
        VIEW_PANE_OUTPUT,     ///< What the commands wrote.
        VIEW_PANE_WATCHES,    ///< The expressions of .W.
        VIEW_PANE_REGISTERS,  ///< The registers and the flags, then the vector registers.
        VIEW_PANES
    } view_pane;

    /** A pane's place: its title on row, its lines below it. */
    typedef struct
    {
        bool shown;
        int  row, column, rows, columns;  ///< rows counts the title.
    } view_box;

    typedef struct
    {
        view_box panes[VIEW_PANES];
        int      area_top, area_bottom;  ///< The rows the panes share.
        int      divider;                ///< The column between the left panes and the registers, or -1.
        int      band_divider;           ///< The column between the stack and the locals, or -1.
        int      band_row, band_rows;    ///< The rows of that divider.
        int      command_row;            ///< DEBUG's command line.
        int      status_row;             ///< The keys.
    } view_layout;

    /**
     * Places the panes on a screen of @p columns x @p rows, or @p zoomed alone over them all (VIEW_PANES for none).
     * False when the screen is smaller than VIEW_MIN_COLUMNS x VIEW_MIN_ROWS.
     */
    bool view_layout_make(unsigned columns, unsigned rows, view_pane zoomed, view_layout *out);

    /** What a command line does, for the view to know how to run it. */
    typedef enum
    {
        VIEW_LINE_EMPTY,
        VIEW_LINE_PLAIN,  ///< Writes and returns: its output goes to the output pane.
        VIEW_LINE_RUNS,   ///< Runs the program (G, P, T, .S, .N, .O): the program's screen is shown while it runs.
        VIEW_LINE_ASKS,   ///< Reads lines of its own (A, E without a list, R with a register): run at the prompt.
        VIEW_LINE_QUIT,   ///< Q: DEBUG ends.
        VIEW_LINE_VIEW,   ///< .VIEW, already in the view.
    } view_line_kind;

    view_line_kind view_line_classify(const char *line);

    /** The command line being typed. */
    typedef struct
    {
        char   text[VIEW_LINE_SIZE];
        size_t length, cursor;
    } view_edit;

    typedef enum
    {
        VIEW_EDIT_NOT_MINE,  ///< A key the line does not take.
        VIEW_EDIT_CHANGED,
        VIEW_EDIT_ENTER,  ///< Enter: the line is to run.
    } view_edit_result;

    /**
     * Gives @p key (a character or TUI_KEY_*) to the line: characters are put in at the cursor, Backspace and Del
     * delete, Left, Right, Home and End move, Esc empties it.
     */
    view_edit_result view_edit_key(view_edit *edit, uint16_t key);

    /** Empties the line. */
    void view_edit_clear(view_edit *edit);

    /** Lines of text, the oldest forgotten past VIEW_LOG_LINES. */
    typedef struct
    {
        char     lines[VIEW_LOG_LINES][VIEW_LOG_WIDTH];
        unsigned first, count;
        bool     open;  ///< The last line has no end yet: the next text goes on with it.
    } view_log;

    void view_log_clear(view_log *log);

    /** Adds @p length bytes of @p text: lines end at '\n', '\r' is dropped, a tab goes to the next multiple of 8. */
    void view_log_add(view_log *log, const char *text, size_t length);

    /** The rows the log takes in a pane @p width wide, its long lines wrapped; unwrapped with @p width 0. */
    size_t view_log_rows(const view_log *log, int width);

    /** Row @p index of those, into @p out of @p size bytes; false past the last. */
    bool view_log_row(const view_log *log, int width, size_t index, char *out, size_t size);

    /**
     * A frame of .K without its address, for the narrow call stack pane: ">1  0000000100791683  main()  hello.c:9"
     * becomes ">1  main()  hello.c:9". Other lines stay as they are.
     */
    void view_frame_brief(char *line);

    /** The flags as DEBUG's R shows them: "NV UP EI PL NZ NA PO NC", 24 bytes with its end. */
    void view_flags_text(uint64_t flags, char *out, size_t size);

    /** The first row to show so that @p row is seen in @p visible rows, scrolling from @p top as little as needed. */
    size_t view_scroll(size_t top, size_t row, size_t visible);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEBUG_VIEWLAY_H
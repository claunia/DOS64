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
 * @file ide.h
 * @brief RBASIC's IDE: QBasic 1.1's screen, menus, dialogs and editor on lib/tui, and programs run from it (D330).
 *
 * The screen is QBasic's, measured on QBasic 1.1: the menu bar on the first row, one or two View windows (Split), each
 * showing a procedure of the program with its title, scroll bars on the active one, the Immediate window of two lines
 * above the status line, which shows the keys and the cursor's line and column. F6 goes from window to window, Ctrl+F10
 * zooms the active one. The editing is apps/rbasic/edit/'s, which this part draws and gives the keys to; programs run
 * on the interpreter (interp/interp.h) with DOS64's host (dos64/host.h), their screen shown while they run and kept
 * for F4.
 */

#ifndef RBASIC_IDE_IDE_H
#define RBASIC_IDE_IDE_H

#include <stdbool.h>
#include <stdint.h>

#include <tui/tui.h>

#include "dos64/host.h"
#include "edit/cont.h"
#include "edit/debug.h"
#include "edit/edit.h"
#include "edit/helpview.h"
#include "edit/layout.h"
#include "edit/options.h"
#include "interp/interp.h"

#define IDE_PATH 260

/** What the command line gives the IDE. */
typedef struct
{
    const char *file;     ///< The program to load, or NULL.
    bool        run;      ///< /RUN: run it at once.
    bool        mono;     ///< /B
    bool        most;     ///< /H: the most lines the display has.
    bool        nohi;     ///< /NOHI: no high-intensity colours.
    bool        mbf;      ///< /MBF
    const char *program;  ///< RBASIC.EXE's path, where RBASIC.INI is kept.
    char      **envp;
    const char *command;  ///< COMMAND$ for the programs run, from what follows the file's name.
} ide_args;

/** A window: a View window on a procedure, or the Immediate window. */
typedef struct
{
    rbe_view view;
    int      top;   ///< Its title's row.
    int      rows;  ///< Its rows, the title's included.
} ide_window;

/** Where the debugger's current statement is, or an error's token, shown in a View window. */
typedef struct
{
    bool      shown;
    rbf_proc *proc;
    uint32_t  line;
    uint16_t  from, to;  ///< Columns of the line as listed.
} ide_mark;

typedef struct ide
{
    tui_screen  screen;
    tui_theme   theme;
    rbe_options options;
    char        ini_path[IDE_PATH];
    bool        mono, nohi, mbf;
    char      **envp;

    /* The program. */
    rbe_doc doc;
    char    path[IDE_PATH];  ///< Its file, empty while Untitled.

    /* The windows: views[0], views[1] when split, and the Immediate window. */
    ide_window views[2];
    int        nviews;
    ide_window immediate;
    rbe_doc    immediate_doc;
    int        active;  ///< 0 or 1, a View window; 2, the Immediate window; 3, the help window.
    bool       zoomed;
    rbe_layout wins;  ///< The windows' rows, which Split, Alt+Plus and Alt+Minus change.

    /* The help window (D336): above the others while it is open. */
    rbh_file  *help_file;  ///< RBASIC.HLP, read the first time the help is asked for.
    rbe_help   help;
    bool       help_open;
    ide_window help_window;        ///< Its place; its view is not used.
    int        help_from;          ///< The window that was active when the help window was made active.
    char       exe_dir[IDE_PATH];  ///< RBASIC.EXE's directory, where RBASIC.HLP and RBASIC\RBRT.OVL are.

    /* Editing. */
    char    *clip;
    size_t   clip_len;
    char     find[128], change[128];
    unsigned find_flags;
    bool     wordstar_q, wordstar_k;
    int      dragging;  ///< The mouse: 0 none, 1 selecting text, 2 the vertical thumb, 3 the horizontal thumb.

    /* What the editor shows of a run: the current statement and an error's token. */
    ide_mark current, error;

    /* Running. */
    rbd_host       host;
    rbi_machine   *machine;
    rbir_program  *ir;
    uint32_t       ir_generation;  ///< The program's generation the machine was made from.
    bool           resumable;      ///< The machine stopped (STOP, Ctrl+Break, the debugger) and can go on.
    rbe_debug      debug;          ///< Breakpoints, Trace On, and how the machine runs on (D336).
    bool           in_immediate;   ///< An Immediate window's line runs: the hook looks at Ctrl+Break alone.
    rbe_snapshot   snap;           ///< The program's lines as the machine's program was checked from (D340).
    rbe_journal    journal;        ///< The changes of the edit being made while a program is stopped.
    uint32_t       edit_from;      ///< The program's generation before that edit.
    rbir_program **retired;        ///< Programs CHAIN and RUN left, kept until the machine goes (D339).
    uint32_t       nretired;
    bool           chain_failed;  ///< A program CHAIN or RUN loaded has an error, in chain_error.
    rbc_error      chain_error;
    uint16_t      *output;  ///< The output screen's text, as DOS or the last program left it.
    int            output_rows, output_cols;
    unsigned       output_row, output_col;
    int            rows;  ///< The display's.
    bool           quit;
    bool           system;  ///< A program ended with SYSTEM: RBASIC ends, leaving its screen.
    /**
     * The program runs as /RUN asked: SYSTEM ends RBASIC then, as it does after QBASIC /RUN, where from the editor it
     * ends the program as END does (measured on QBasic 1.1).
     */
    bool           run_switch;
    char           command[128];  ///< COMMAND$ of the programs run from the IDE: Run, Modify COMMAND$.
    bool           mouse_hidden;  ///< The mouse pointer is hidden while the output screen shows.
    int            menu_shown;    ///< The menu whose command runs, its title highlighted, or -1.
} ide;

/** Runs the IDE until File, Exit, or a program's SYSTEM. RBASIC's exit code. */
int ide_main(const ide_args *args);

/* ide.c */
/** Before each key or command: the journal of the edit it may make, while a program is stopped. */
void        ide_edit_begin(ide *e);
ide_window *ide_window_active(ide *e);
void        ide_layout(ide *e);
void        ide_redraw(ide *e);
void        ide_status(ide *e, const char *keys);
void        ide_show_proc(ide *e, rbf_proc *proc);
void        ide_show_error(ide *e, rbf_proc *proc, uint32_t line, uint16_t col, const char *message, bool token);
const char *ide_title(const ide *e, const rbf_proc *proc, char *out, size_t size);

/**
 * @p text, UTF-8, in the screen's code page, which the cells hold; a character the code page lacks as ?, though names
 * are given by their aliases where the code page does not spell them.
 */
void        ide_screen_text(const char *text, char *out, size_t size);
void        ide_handle_result(ide *e, rbe_result r);
bool        ide_commit_all(ide *e);
/** The View window commands act on: the active one, or the first while the Immediate or the help window is. */
ide_window *ide_view_window(ide *e);
/** A window's title row: its frame, its centred title, and the maximize arrow of the View and help windows. */
void        ide_draw_title(ide *e, const ide_window *w, const char *title, bool active, bool arrow, uint8_t normal);

/* help.c */
/** The topics the help opens by themselves, besides a topic's number. */
enum
{
    IDE_HELP_CONTENTS = -2,
    IDE_HELP_INDEX    = -3,
    IDE_HELP_USING    = -4,
};

/**
 * Shows a topic of the help (one of IDE_HELP_*, or a topic's number) in the help window, reading RBASIC.HLP first,
 * and makes the help window active with @p activate. False when the help file cannot be read.
 */
bool ide_help_show(ide *e, int topic, bool activate);
/** The topic of the word at the cursor of the active window, -1 for none; the word in @p word (Help menu, Topic:). */
int  ide_help_word(ide *e, char *word, size_t size);
/** Closes the help window. */
void ide_help_close(ide *e);
/** A key for the help window, when it is active. True when it took the key. */
bool ide_help_key(ide *e, const tui_event *ev);
/** The mouse in the help window. */
void ide_help_mouse(ide *e, const tui_event *ev);
/** Draws the help window at its place. */
void ide_help_draw(ide *e);
/** Places the cursor in the help window. */
void ide_help_cursor(ide *e);
/** Copies the help window's selection to the clipboard (Edit, Copy). */
void ide_help_copy(ide *e);
/** The Help button of a message box: the error messages for an error's, the contents for another. */
void ide_help_for_message(ide *e, const char *message);

/* menu.c */
/** Runs QBasic's menus from @p event: the command chosen, or 0. */
int  ide_menu_run(ide *e, const tui_event *event);
bool ide_menu_opens(const ide *e, const tui_event *event);
void ide_menu_bar_draw(ide *e, int highlighted, bool letters);

enum
{
    CMD_NEW = 1,
    CMD_OPEN,
    CMD_SAVE,
    CMD_SAVE_AS,
    CMD_PRINT,
    CMD_EXIT,
    CMD_CUT,
    CMD_COPY,
    CMD_PASTE,
    CMD_CLEAR,
    CMD_NEW_SUB,
    CMD_NEW_FUNCTION,
    CMD_SUBS,
    CMD_SPLIT,
    CMD_OUTPUT,
    CMD_FIND,
    CMD_REPEAT,
    CMD_CHANGE,
    CMD_START,
    CMD_RESTART,
    CMD_CONTINUE,
    CMD_STEP,
    CMD_PROCEDURE_STEP,
    CMD_TRACE,
    CMD_BREAKPOINT,
    CMD_CLEAR_BREAKPOINTS,
    CMD_NEXT_STATEMENT,
    CMD_DISPLAY,
    CMD_HELP_PATH,
    CMD_SYNTAX_CHECKING,
    CMD_HELP_INDEX,
    CMD_HELP_CONTENTS,
    CMD_HELP_TOPIC,
    CMD_HELP_USING,
    CMD_ABOUT,
    CMD_COMMAND,
    CMD_MAKE_EXE,
};

/* dialogs.c */
/** QBasic's message box: @p text, and @p buttons apart with '|'; the index of the one pressed, -1 for Esc. */
int          ide_message(ide *e, const char *text, const char *buttons);
bool         ide_open(ide *e);
bool         ide_save_as(ide *e);
bool         ide_save(ide *e);
/** Asks "Loaded file is not saved. Save it now?" when it is not: false when the user cancels. */
bool         ide_ask_save(ide *e);
bool         ide_load(ide *e, const char *path);
/** A program's file read and parsed, or NULL with QBasic's error: File not found, Out of memory. */
rbf_program *ide_read_program(const char *path, int *err);
/** Makes @p prog, read from @p path, the program the IDE edits, in place of the one it had. */
void         ide_take_program(ide *e, rbf_program *prog, const char *path);
void         ide_new_program(ide *e);
void         ide_print(ide *e);
void         ide_find(ide *e, bool change);
bool         ide_find_next(ide *e);
void         ide_subs(ide *e);
void         ide_new_proc(ide *e, bool function);
void         ide_display(ide *e);
void         ide_help_path(ide *e);
void         ide_about(ide *e);
void         ide_save_options(ide *e);
/** Run, Modify COMMAND$: what COMMAND$ gives the programs run from the IDE. */
void         ide_modify_command(ide *e);
/** Run, Make EXE File: the program compiled to an executable beside it (D331, D336). */
void         ide_make_exe(ide *e);

/* run.c */
void ide_start(ide *e);
void ide_continue(ide *e);
void ide_restart(ide *e);
void ide_output_screen(ide *e);
void ide_execute_immediate(ide *e, const char *text, size_t len);
void ide_run_end(ide *e);
/**
 * After each key or command (D340): when the program is stopped and was edited, it is checked again and the machine
 * moved to it, or QBasic's question asked: OK ends the program, which starts again next time; Cancel takes the edit
 * back.
 */
void ide_after_edit(ide *e);
/**
 * Before an edit the stopped program cannot go on after (deleting a SUB): QBasic's question. True to go on with the
 * edit, the program ended; true at once when no program is stopped.
 */
bool ide_may_restart(ide *e);
/** Debug, Step (F8) and Procedure Step (F10): one statement, from the first when no program is stopped. */
void ide_step(ide *e, bool over);
/** Debug, Toggle Breakpoint (F9): on the cursor's line of the active View window. */
void ide_toggle_breakpoint(ide *e);
/** Debug, Set Next Statement: the statement at the cursor goes next. */
void ide_set_next_statement(ide *e);
void ide_capture_output(ide *e);
/** Puts the output screen on DOS64's screen, with its cursor. */
void ide_put_output(ide *e);

#endif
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
 * @file edit.h
 * @brief RBASIC's editor without its screen: a view of a procedure, its cursor and the line being typed (D330).
 *
 * QBasic's editor shows each procedure in a view of its own, and checks a line when the cursor leaves it: the line is
 * parsed (front/front.h), listed back with its keywords in capitals, and a syntax error is shown at once, the cursor on
 * the column the error is at. An rbe_view is that: a procedure of an rbf_program, the cursor and the selection, and the
 * cursor's line while it is typed, as text, until it is committed. Typing a SUB or FUNCTION line makes the procedure
 * and its view, as QBasic does. The IDE (ide/) draws views and gives them the keys; this part is plain C and tested
 * on the host.
 *
 * Columns are bytes of a line from 0; the cursor may stand past a line's end, in the blanks QBasic lets it reach, and
 * typing there pads the line with blanks. Every view has one empty line more than its procedure, where new lines are
 * typed.
 */

#ifndef RBASIC_EDIT_EDIT_H
#define RBASIC_EDIT_EDIT_H

#include "front/program.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define RBE_LINE_MAX 255  ///< The longest line QBasic's editor takes.

    /** A place in a view: its line and its column, from 0. */
    typedef struct
    {
        uint32_t line, col;
    } rbe_pos;

    /** A change an edit made to a program's lines, which a journal keeps to take it back. */
    typedef struct
    {
        uint8_t   kind;   ///< RBE_CHANGE_*
        rbf_proc *proc;   ///< The procedure changed, or made
        uint32_t  index;  ///< The line
        char     *text;   ///< The line as it was, from malloc(), for a line replaced or deleted
    } rbe_change;

    enum
    {
        RBE_CHANGE_INSERT,   ///< A line was put at index
        RBE_CHANGE_REPLACE,  ///< The line at index was text
        RBE_CHANGE_DELETE,   ///< The line text was at index
        RBE_CHANGE_PROC,     ///< The procedure was made
    };

    /**
     * The changes made to a program since it was last cleared, newest last, so that an edit a stopped program cannot
     * go on after can be taken back when the user cancels it (D340).
     */
    typedef struct
    {
        rbe_change *changes;
        uint32_t    n, cap;
        bool        lost;  ///< A change could not be noted: the journal cannot take them back.
    } rbe_journal;

    /** Forgets the changes noted. */
    void rbe_journal_clear(rbe_journal *j);
    void rbe_journal_free(rbe_journal *j);

    /** A program being edited: what every view of it shares. */
    typedef struct
    {
        rbf_program *prog;
        bool         modified;    ///< Changed since it was loaded or saved.
        uint32_t     generation;  ///< Counts the changes, so that a run knows the program changed since it started.
        rbe_journal *journal;     ///< Where the changes are noted, or NULL.
    } rbe_doc;

    /**
     * Takes back the changes the document's journal noted, newest first, and clears it: the lines are as they were
     * (new objects in place of the lines taken back), a procedure made goes. False when the journal lost a change or
     * memory ran out; the changes taken back by then stay taken back.
     */
    bool rbe_journal_undo(rbe_doc *doc);

    /** Puts a line in place of line @p index of @p proc as rbf_program_replace_line() does, noted in the journal. */
    rbf_line *rbe_doc_replace_line(rbe_doc *doc, rbf_proc *proc, uint32_t index, const char *text, size_t len);

    /** What committing a line, or an edit that commits one, did. */
    typedef enum
    {
        RBE_OK,         ///< Nothing to say.
        RBE_ERROR,      ///< The line has a syntax error: message and col.
        RBE_NEW_PROC,   ///< The line made a SUB or FUNCTION, proc, which a view should show now.
        RBE_DUPLICATE,  ///< The line names a SUB or FUNCTION that exists: message is QBasic's.
        RBE_NO_MEMORY,
    } rbe_status;

    typedef struct
    {
        rbe_status  status;
        const char *message;  ///< RBE_ERROR, RBE_DUPLICATE: QBasic's words.
        uint32_t    col;      ///< RBE_ERROR: where the cursor goes.
        rbf_proc   *proc;     ///< RBE_NEW_PROC: the procedure made.
    } rbe_result;

    /** A view of a procedure. */
    typedef struct
    {
        rbe_doc  *doc;
        rbf_proc *proc;
        rbe_pos   cursor;
        rbe_pos   anchor;   ///< Where the selection started, when marking.
        bool      marking;  ///< A selection runs from anchor to cursor.
        uint32_t  top, left;
        uint32_t  want;  ///< The column moving up and down keeps to.

        char     text[RBE_LINE_MAX + 1];  ///< The cursor's line, once loaded, NUL-terminated.
        uint32_t len;
        bool     loaded;   ///< text holds line cursor.line.
        bool     changed;  ///< text was typed since it was loaded: it is checked when the cursor leaves it.
    } rbe_view;

    void rbe_view_init(rbe_view *v, rbe_doc *doc, rbf_proc *proc);

    /** The lines the view shows: the procedure's and the empty one after them. */
    uint32_t rbe_lines(const rbe_view *v);

    /**
     * Line @p line's text as it shows, in @p buf of @p size bytes, NUL-terminated: the line being typed as typed, the
     * others as listed. Its length.
     */
    size_t rbe_line_text(const rbe_view *v, uint32_t line, char *buf, size_t size);

    /** The parsed line shown at @p line, or NULL for the empty last line and for the line being typed. */
    const rbf_line *rbe_line(const rbe_view *v, uint32_t line);

    /** The index of the procedure's SUB or FUNCTION line, or UINT32_MAX in the main module. */
    uint32_t rbe_header(const rbf_proc *proc);

    /* ---- Typing ------------------------------------------------------------------------------------------------- */

    /** Types @p c at the cursor, putting it in or, with @p overtype, over the character there. False when full. */
    bool rbe_type(rbe_view *v, char c, bool overtype);
    /** Types @p len bytes as rbe_type() does, as a paste into the line. False when they do not all fit. */
    bool rbe_type_text(rbe_view *v, const char *text, size_t len);
    /** Backspace: the character before the cursor; at the start of a line, joins it to the line before. */
    void rbe_backspace(rbe_view *v);
    /** Del: the character at the cursor; past the end of a line, joins the next one to it. */
    void rbe_delete(rbe_view *v);
    /** Tab: blanks to the next stop of @p stops columns, or over them in overtype. */
    void rbe_tab(rbe_view *v, unsigned stops, bool overtype);
    /**
     * Tab and Shift+Tab (@p back) on a selection of whole lines: each line indented by @p cols blanks, or its leading
     * blanks taken away up to @p cols, as QBasic 1.1 does; the lines stay selected. False when no lines are selected,
     * and Tab is then the cursor's.
     */
    bool rbe_indent(rbe_view *v, unsigned cols, bool back);
    /** Ctrl+T: the word at the cursor and the blanks after it. */
    void rbe_delete_word(rbe_view *v);
    /** Ctrl+Q Y: from the cursor to the end of the line. */
    void rbe_delete_to_end(rbe_view *v);

    /**
     * Enter: checks the line, and when it has no error splits it at the cursor, the new line indented as this one; in
     * overtype at the end of the program's last line, a new line too. An error leaves the line as it is.
     */
    rbe_result rbe_enter(rbe_view *v);
    /** Ctrl+N: an empty line put before the cursor's, which goes on it. */
    rbe_result rbe_insert_line(rbe_view *v);

    /**
     * Checks the cursor's line if it was typed, as when the cursor leaves it: it is listed again, or keeps its error,
     * or makes a procedure.
     */
    rbe_result rbe_commit(rbe_view *v);

    /** Moves the cursor, committing its line first when it goes to another; an error keeps it on the line. */
    rbe_result rbe_goto(rbe_view *v, uint32_t line, uint32_t col);
    /** The first column that is not a blank, where Home goes; 0 for an empty line. */
    uint32_t   rbe_first_column(const rbe_view *v, uint32_t line);
    /** Ctrl+Left and Ctrl+Right: the start of the word before or after the cursor, across lines. */
    rbe_result rbe_word_left(rbe_view *v);
    rbe_result rbe_word_right(rbe_view *v);

    /* ---- The selection and the clipboard ------------------------------------------------------------------------ */

    /** Starts marking from the cursor unless already marking; rbe_unmark() stops. */
    void rbe_mark(rbe_view *v);
    void rbe_unmark(rbe_view *v);

    /**
     * The selection: within a line, from one column to another; across lines, whole lines, as QBasic selects them:
     * from the first line to the last, less the last when the selection ends at its column 0. False when none.
     */
    bool rbe_selection(const rbe_view *v, rbe_pos *from, rbe_pos *to, bool *lines);

    /** The selected text from malloc(), lines each ending in '\n'; NULL when none or out of memory. */
    char      *rbe_copy(const rbe_view *v, size_t *len);
    /** Deletes the selection (Clear, and Cut after rbe_copy()). */
    void       rbe_clear(rbe_view *v);
    /**
     * Puts @p text at the cursor: whole lines, ending in '\n', before the cursor's line; text within a line into it.
     * The lines are checked as they are put; the first error is returned, the others kept on their lines.
     */
    rbe_result rbe_paste(rbe_view *v, const char *text, size_t len);
    /** Ctrl+Y: deletes the cursor's line, returning its text with '\n' from malloc() for the clipboard. */
    char      *rbe_delete_line(rbe_view *v, size_t *len);

    /* ---- Finding ------------------------------------------------------------------------------------------------ */

#define RBE_FIND_CASE  0x01u  ///< Match Upper/Lowercase.
#define RBE_FIND_WHOLE 0x02u  ///< Whole Word.

    /**
     * Finds @p what from @p from (included) to the end of the view's lines, as shown. True with where in @p at.
     * rbe_find_back() looks from @p from (excluded) back to the start.
     */
    bool rbe_find(const rbe_view *v, const char *what, unsigned flags, rbe_pos from, rbe_pos *at);

    /** Whether @p what is at column @p col of @p text (of @p len bytes), with @p flags. */
    bool rbe_match(const char *text, size_t len, size_t col, const char *what, unsigned flags);

    /* ---- Colours (D329) ----------------------------------------------------------------------------------------- */

    /**
     * The syntax class (tui_syntax_class's numbers) of each column of line @p line as it shows, in @p classes of
     * @p width columns: from the front end's tokens, of the line as listed, or as typed for the line being typed; a
     * line with a syntax error is the error's class whole. The line being typed shows no error until it is checked.
     */
    void rbe_colour(const rbe_view *v, uint32_t line, uint8_t *classes, size_t width);

    /**
     * The same for a parsed line shown as @p text of @p len bytes: as listed, or as typed when @p typed; a line with
     * an error in the error's class when @p show_error.
     */
    void rbe_colour_line(const rbf_line *line, const char *text, size_t len, bool typed, bool show_error,
                         uint8_t *classes, size_t width);

    /** The classes: tui_syntax_class's, kept here so that the part needs no lib/tui. */
    enum
    {
        RBE_CLASS_NAME,
        RBE_CLASS_KEYWORD,
        RBE_CLASS_TYPE,
        RBE_CLASS_FUNCTION,
        RBE_CLASS_OPERATOR,
        RBE_CLASS_NUMBER,
        RBE_CLASS_STRING,
        RBE_CLASS_COMMENT,
        RBE_CLASS_DIRECTIVE,
        RBE_CLASS_LABEL,
        RBE_CLASS_ERROR,
    };

#ifdef __cplusplus
}
#endif

#endif
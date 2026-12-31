// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of DOS64.
// Copyright (c) 2026 Natalia Portillo.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
//
// tutorgen.c: the host-side generator of TUTORIAL.SWD, the tutorial Sapphire Write ships beside
// itself, dogfooding the .SWD format (D522). It builds the document in the model's own buffer —
// the logical paragraphs joined by NUL separators, the attribute and size markers inline, each
// paragraph
// never pre-wrapped so the text re-wraps at any width — and writes it with the
// program's own wt_swd_save, then reads it back with wt_swd_load and checks the round trip. The
// tutorial's text lives in this file, in the build_tutorial() calls below; the template defaults
// it carries are WRITE.FMT's own (wt_fmt_defaults), mapped to the ruler's units as main.c's
// apply_format maps them.
//
// Build and run on the host, from a directory holding copies of doc.c, doc.h, swd.c, swd.h,
// fmt.c, fmt.h and this file (the -I. keeps apps/write/strings.h off the include path):
//
//   clang -Wall -Wextra -Werror=shadow -I. -o tutorgen tutorgen.c doc.c swd.c fmt.c
//   ./tutorgen TUTORIAL.SWD
//
// The result is committed as apps/write/TUTORIAL.SWD and staged to \APPS\WRITE with the WRITE
// package; regenerate it whenever the text below changes.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doc.h"
#include "fmt.h"
#include "swd.h"

/* ----- The model buffer being built: the logical paragraphs joined by NUL separators. */

static uint8_t *tbuf;
static size_t   tlen, tcap;

static void put_bytes(const void *data, size_t n)
{
    if(tlen + n > tcap)
    {
        size_t  cap = tcap ? tcap : 1024;
        uint8_t *nb;

        while(cap < tlen + n) cap *= 2;

        nb = realloc(tbuf, cap);

        if(!nb)
        {
            fprintf(stderr, "tutorgen: out of memory\n");
            exit(1);
        }

        tbuf = nb;
        tcap = cap;
    }

    memcpy(tbuf + tlen, data, n);
    tlen += n;
}

static void put(const char *s)
{
    put_bytes(s, strlen(s));
}

/* An attribute marker: 01 <b>, the low 7 bits the attribute (1 bold, 2 italic, 3 underline),
 * bit 7 on. */
static void attr(unsigned num, int on)
{
    uint8_t m[2] = {0x01, (uint8_t)(num | (on ? 0x80 : 0))};

    put_bytes(m, 2);
}

/* A size marker: 04 <n>, the em size in pixels, WT_SIZE_DEFAULT the document's default. */
static void size_mark(unsigned em)
{
    uint8_t m[2] = {WT_MARK_SIZE, (uint8_t)(em == 0 ? WT_SIZE_DEFAULT : em)};

    put_bytes(m, 2);
}

/* Ends the current paragraph: the NUL separator. Call between paragraphs, not after the last. */
static void para(void)
{
    uint8_t z = 0;

    put_bytes(&z, 1);
}

/* A whole logical paragraph of plain text, ended by the separator. */
static void line(const char *s)
{
    put(s);
    para();
}

/* A paragraph centered by leading spaces, as Center Line stores it, in the given style. */
static void centered(const char *s, unsigned style)
{
    int n = 36 - (int)strlen(s) / 2;

    if(n < 0) n = 0;

    while(n-- > 0) put(" ");

    if(style) attr(style, 1);
    put(s);
    if(style) attr(style, 0);
    para();
}

/* ----- The tutorial's text, in the spirit of GEM Write's included tutorial: welcoming, second
 * person, and asking the reader to try each thing on the document itself. Each line() below is
 * one logical paragraph; the program wraps it at the window's width. */

static void build_tutorial(void)
{
    centered("Using Sapphire Write", 1);
    centered("A tutorial", 2);
    para();

    line("Welcome! This tutorial shows you how to create, edit and format documents using Sapphire Write. We think you will be delighted at how easy Sapphire Write is to use — and how powerful it is.");
    para();

    line("Before we do anything else, let us find out how to read the rest of this tutorial. How do you bring more text into view when you have read to the bottom of the screen?");
    para();

    line("Find the cursor movement keys on your keyboard. To move one screenful down towards the end of the tutorial, press PgDn. To move back up, press PgUp. Try it now.");
    para();

    line("To move one line at a time, press the Up and Down arrow keys. To move within a line, press Left and Right. Home and End jump to the line's start and end.");
    para();

    line("You can also drag the scroll bar's slider on the right edge of the window, or click its arrows to move a line at a time.");
    para();

    centered("Typing", 1);
    para();

    line("Sapphire Write starts in overwrite mode: each character you type replaces the one under the cursor, as a typewriter does. Page > Turn Insert Mode On switches to insert mode, where your characters push the text along instead. The menu item names the state you would switch to.");
    para();

    line("Paragraphs re-wrap live at the current width as you type. Press Enter to end a paragraph and start a new one, and Tab to jump to the next tab stop. Try typing a few words at the end of this paragraph, and watch it re-wrap.");
    para();

    centered("Deleting and the line commands", 1);
    para();

    line("To delete the character before the cursor press Backspace; the one under the cursor, press Del. F4 deletes the word under the cursor, and Shift+F4 deletes from the cursor to the end of the line.");
    para();

    line("Edit > Insert Line (Alt+F3) opens an empty line at the cursor. Edit > Center Line (Alt+F9) centers the line between the margins, as these headings are. Edit > Delete Line (Ctrl+F4) removes the whole line.");
    para();

    centered("Selections", 1);
    para();

    line("To mark a selection, press F5 at its first character, move the cursor to its last character, and press F6. The selected text shows inverted. Esc clears the selection.");
    para();

    put("Edit > Move (Shift+F5) carries the selection to a new place: choose it, then click the destination — the status line hints ");
    attr(2, 1);
    put("Move: click the destination");
    attr(2, 0);
    put(". Edit > Copy (Alt+F6) leaves the original and places a duplicate, and Edit > Delete (Alt+F8) removes the selection. Try moving this sentence to the end of the document.");
    para();

    centered("The type's style and size", 1);
    para();

    put("The Font menu sets the type's style on the selection. This word is ");
    attr(1, 1);
    put("bold");
    attr(1, 0);
    put(". This word is ");
    attr(2, 1);
    put("italic");
    attr(2, 0);
    put(". This word is ");
    attr(3, 1);
    put("underlined");
    attr(3, 0);
    put(". And this word is ");
    attr(1, 1);
    attr(2, 1);
    attr(3, 1);
    put("all three");
    attr(3, 0);
    attr(2, 0);
    attr(1, 0);
    put(".");
    para();

    line("Select a word with F5 and F6, then pick Bold (Shift+F7), Italic (Shift+F10) or Underline (Shift+F9) to toggle the attribute; Normal clears all three. Try it on this sentence.");
    para();

    put("The Font menu sets the type size too: Size 10, 12, 14, 16, 20 and 24. With a selection it sets the selected text's size, as this ");
    size_mark(20);
    put("larger word");
    size_mark(0);
    put(" shows, the line growing to hold it and every word sitting on the same baseline. Without a selection it sets the size of the characters you type next, leaving the text already there as it is. This tutorial is set at Size 12, the default.");
    para();
    para();

    centered("The ruler", 1);
    para();

    line("Page > Show Ruler brings the ruler up above the text. Drag the > and < marks to set the left and right margins; the paragraphs re-wrap at once. Click in the ruler to set a tab stop, and click the stop again to clear it.");
    para();

    line("Press Tab in the text and the cursor jumps to the next tab stop, inserting the spaces that reach it. Try it on this paragraph, and watch the ruler's diamonds.");
    para();

    line("Page > Set Tabs & Margins (F9) opens a small panel with the same hints while you work the ruler.");
    para();

    centered("The page format", 1);
    para();

    line("Page > Format (Ctrl+F1) opens the page format dialog: pagination, line spacing, the page length and the first and last text lines. While pagination is on, the status line reads Page N Line M; while it is off, Line M counts from the document's start.");
    para();

    centered("Searching", 1);
    para();

    line("Search > Find asks for a text and jumps to its next occurrence; Find Next (F7) repeats it. Search > Replace asks for two texts and replaces them; Esc stops a replace in progress. Search > Go To (Ctrl+F7) jumps to a page or a line.");
    para();

    centered("The symbols mode", 1);
    para();

    line("Ctrl+F3 shows the document's embedded characters — the attribute markers, the tabs and the picture anchors — as symbols in a fixed grid, where the proportional type hides them. The status line notes that text selection is disabled while they show. Press Ctrl+F3 again to return to the normal view. Try it now, and find the markers around the bold word above.");
    para();

    centered("Saving and opening", 1);
    para();

    line("File > Save (F2) writes the document to its file. A new document asks the name first; this tutorial you are reading is C:\\APPS\\WRITE\\TUTORIAL.SWD. When Create *.BAK files is on (Options > Set Preferences), saving over an existing file keeps the previous version as a .BAK.");
    para();

    line("File > Save as... asks a new name, and the document takes it. File > Abandon brings the last saved version back, throwing away the changes made since. File > New (Alt+F10) starts an untitled document, and File > Open opens a saved one — including GEM Write's .DOC documents, imported with their .FMT companions.");
    para();

    centered("Inserting text and graphics", 1);
    para();

    line("File > Insert Text (Alt+F2) splices another document's text in at the cursor. File > Insert Graphics anchors a picture from Sapphire Paint or GEM Paint in the text. Page > Turn Graphics Off hides the pictures, leaving their anchors as placeholders.");
    para();

    centered("Getting help and leaving", 1);
    para();

    line("Options > Short Cuts (F1) lists every key command. WRITE > Write Info shows the about box. And the User's Guide, WRITE.PDF beside this program, tells every command in full.");
    para();

    line("File > Quit leaves the program, asking first when the document has unsaved changes. Cancel is the default button, so Enter keeps you here.");
    para();

    line("That is the tour. Now try things on this document — it is yours to play with. Select this sentence and make it bold; drag the margins; save a copy under a new name. Happy writing!");

    /* The last paragraph carries no trailing separator: the buffer ends with its text. */
    tlen -= 1;
}

/* ----- The template defaults, as wt_fmt_defaults gives them and main.c's apply_format maps
 * them to the ruler's units: a column is a tenth of an inch, ten pixels at 100 DPI. */

static void fill_info(wt_swd_info *info)
{
    wt_fmt fmt;
    int    i;

    memset(info, 0, sizeof(*info));
    wt_fmt_defaults(&fmt);

    info->page = fmt.page;

    info->left  = fmt.left_col > 0 ? (fmt.left_col - 1) * 10 : 0;
    info->right = fmt.right_col > 0 ? (fmt.right_col - 1) * 10 : 0;

    info->tab_count = fmt.tab_count < WT_FMT_MAX_STOPS ? fmt.tab_count : WT_FMT_MAX_STOPS;

    for(i = 0; i < info->tab_count; i++) info->tabs[i] = (fmt.tab_cols[i] - 1) * 10;

    snprintf(info->font_name, sizeof(info->font_name), "ARIMO.TTF");
    info->font_size = 12;

    /* A fixed DOS datetime for the reproducible build: 2026-12-31 12:00:00. */
    info->created  = ((uint32_t)(2026 - 1980) << 25) | (12u << 21) | (31u << 16) | (12u << 11);
    info->modified = info->created;
}

int main(int argc, char **argv)
{
    const char *path;
    wt_doc      doc, back;
    wt_swd_info info, info2;
    size_t      i, paras;

    if(argc != 2)
    {
        fprintf(stderr, "usage: tutorgen OUT.SWD\n");
        return 1;
    }

    path = argv[1];

    build_tutorial();
    fill_info(&info);

    wt_doc_init(&doc);
    wt_doc_set_bytes(&doc, tbuf, tlen, path);

    if(!wt_swd_save(path, &doc, &info))
    {
        fprintf(stderr, "tutorgen: cannot write %s\n", path);
        return 1;
    }

    /* The round trip: load the file back and check the text and the info survive. */
    wt_doc_init(&back);
    memset(&info2, 0, sizeof(info2));

    if(!wt_swd_load(path, &back, &info2))
    {
        fprintf(stderr, "tutorgen: cannot read back %s\n", path);
        return 1;
    }

    if(back.len != doc.len || memcmp(back.buf, doc.buf, doc.len) != 0)
    {
        fprintf(stderr, "tutorgen: the text did not survive the round trip\n");
        return 1;
    }

    if(info2.page.page_length != info.page.page_length || info2.page.pagination != info.page.pagination ||
       info2.left != info.left || info2.right != info.right || info2.tab_count != info.tab_count ||
       info2.font_size != info.font_size || strcmp(info2.font_name, info.font_name) != 0)
    {
        fprintf(stderr, "tutorgen: the info did not survive the round trip\n");
        return 1;
    }

    for(i = 0, paras = 1; i < doc.len; i++)
        if(doc.buf[i] == 0) paras++;

    printf("tutorgen: %s written and read back: %zu bytes, %zu paragraphs, %d tab stops\n",
           path, doc.len, paras, info.tab_count);

    wt_doc_free(&back);
    wt_doc_free(&doc);

    return 0;
}
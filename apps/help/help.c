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
 * @file help.c
 * @brief HELP: the hypertext help for every command, program, driver and setting of DOS64 (D193).
 *
 *     HELP [topic] [/B] [/G] [/H] [/NOHI]
 *
 * It shows a topic of \DOS64\HELP.HLP, the CONTENTS without one, as MS-DOS 6's HELP did: a menu bar, the topic's
 * title and its pages (its main one, Notes, Examples), its text with links to follow, and a status bar. Tab and
 * Shift+Tab choose a link and Enter follows it, as does a click; Alt+B goes back, Alt+C to the contents, Alt+N and
 * Alt+P to the next and previous topics. With its output redirected, HELP writes the topic's pages as plain text.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/dos64.h>
#include <tui/tui.h>

#include "helpfile.h"

#define HISTORY 64

enum
{
    CMD_PRINT = 1,
    CMD_EXIT,
    CMD_FIND,
    CMD_AGAIN,
};

/** A link on the page shown: a page of the topic (line SIZE_MAX) or a line's. */
typedef struct
{
    size_t line;  ///< Within the page, or SIZE_MAX for the row of pages.
    int    column, width;
    char   target[32];
    int    page;  ///< For the row of pages: the page.
} view_link;

typedef struct
{
    size_t topic, page, top;
} place;

static struct
{
    help_book  book;
    tui_screen screen;
    bool       mono;
    size_t     topic, page, top;
    int        selected;  ///< The chosen link, or -1.
    view_link *links;
    size_t     link_count, link_capacity;
    place      history[HISTORY];
    size_t     history_count;
    char       find[64];
    bool       find_case;
    size_t     found_line;  ///< The line of the page the last search found, or SIZE_MAX.
    int        found_column, found_width;
} h;

static tui_menu_item file_items[] = {
    {"&Print...", NULL, CMD_PRINT, 0},
    {    "E&xit", NULL,  CMD_EXIT, 0},
};
static tui_menu_item search_items[] = {
    {         "&Find...", NULL,  CMD_FIND, 0},
    {"&Repeat Last Find", "F3", CMD_AGAIN, 0},
};
static tui_menu menus[] = {
    {  "&File",   file_items, 2},
    {"&Search", search_items, 2},
};
static tui_menu_bar menu_bar = {menus, 2, 0};

static void usage(void)
{
    printf("Shows the help for DOS64's commands, programs, drivers and settings.\n\n"
           "HELP [topic] [/B] [/G] [/H] [/NOHI]\n\n"
           "  topic  A command, program, driver, CONFIG.SYS directive or other topic.\n"
           "  /B     Uses a monochrome screen's colours.\n"
           "  /G     Accepted: the screen is always drawn fast.\n"
           "  /H     Accepted: HELP uses every line the screen has.\n"
           "  /NOHI  Uses no high-intensity colours.\n\n"
           "Without a topic, HELP shows its contents. In HELP, Tab and Enter follow a\n"
           "link, Alt+B goes back, Alt+C shows the contents and F1 explains HELP.\n");
}

// ----- The help file

/** Reads HELP.HLP from beside HELP.EXE. */
static bool load(void)
{
    char        path[512];
    const char *program = dos64_get_pib()->program;
    const char *slash   = program ? strrchr(program, '\\') : NULL;

    snprintf(path, sizeof(path), "%.*sHELP.HLP", slash ? (int)(slash - program + 1) : 0, program ? program : "");

    FILE *f = fopen(path, "rb");

    if(!f)
    {
        printf("Unable to read the help file %s\n", path);
        return false;
    }

    fseek(f, 0, SEEK_END);

    long  length = ftell(f);
    char *text   = length > 0 ? malloc((size_t)length + 1) : NULL;

    fseek(f, 0, SEEK_SET);

    bool read = text && fread(text, 1, (size_t)length, f) == (size_t)length;

    fclose(f);

    if(!read || !help_parse(text, (size_t)length, &h.book))
    {
        if(!read) free(text);

        printf("The help file %s is damaged\n", path);
        return false;
    }

    return true;
}

/** The topic of @p name, with .EXE, .COM or .BAT taken off when it has none with them. */
static const help_topic *topic_named(const char *name)
{
    const help_topic *t = help_find(&h.book, name);
    const char       *dot;

    if(!t && (dot = strrchr(name, '.')) != NULL &&
       (!dos64_stricmp(dot, ".EXE") || !dos64_stricmp(dot, ".COM") || !dos64_stricmp(dot, ".BAT")))
    {
        char shorter[64];

        snprintf(shorter, sizeof(shorter), "%.*s", (int)(dot - name), name);
        t = help_find(&h.book, shorter);
    }

    return t;
}

static const help_topic *current(void) { return &h.book.topics[h.topic]; }

static const help_page *current_page(void) { return &current()->pages[h.page]; }

static const char *page_label(const help_topic *t, size_t page) { return page ? t->pages[page].name : t->names[0]; }

// ----- Writing a topic as text, when the output is not the screen

static void write_topic(const help_topic *t)
{
    char      line[HELP_LINE_MAX];
    help_link links[HELP_LINKS];

    printf("%s\n", t->title);

    for(size_t p = 0; p < t->page_count; p++)
    {
        if(p) printf("\n%s\n\n", t->pages[p].name);

        for(size_t i = 0; i < t->pages[p].count; i++)
        {
            help_render(&h.book, t->pages[p].first + i, line, links);
            printf("%s\n", line);
        }
    }
}

// ----- The screen

static int text_top(void) { return 4; }

static int text_rows(void) { return (int)h.screen.rows - 5; }

static uint8_t attr_text(void) { return h.mono ? 0x07 : 0x17; }

static uint8_t attr_link(void) { return h.mono ? 0x0F : 0x1F; }

static uint8_t attr_selected(void) { return h.mono ? 0x70 : 0x71; }

static uint8_t attr_bar(void) { return h.mono ? 0x70 : 0x70; }

static bool add_link(size_t line, int column, int width, const char *target, int page)
{
    if(h.link_count == h.link_capacity)
    {
        size_t     larger = h.link_capacity ? h.link_capacity * 2 : 64;
        view_link *more   = realloc(h.links, larger * sizeof(view_link));

        if(!more) return false;

        h.links         = more;
        h.link_capacity = larger;
    }

    view_link *l = &h.links[h.link_count++];

    l->line   = line;
    l->column = column;
    l->width  = width;
    l->page   = page;
    snprintf(l->target, sizeof(l->target), "%s", target);
    return true;
}

/** The links of the page: the row of pages first, then the text's, in order. */
static void collect_links(void)
{
    const help_topic *t      = current();
    int               column = 1;
    char              line[HELP_LINE_MAX];
    help_link         links[HELP_LINKS];

    h.link_count = 0;

    if(t->page_count > 1)
        for(size_t p = 0; p < t->page_count; p++)
        {
            int width = (int)strlen(page_label(t, p)) + 2;

            add_link(SIZE_MAX, column, width, "", (int)p);
            column += width + 1;
        }

    for(size_t i = 0; i < current_page()->count; i++)
    {
        size_t n = help_render(&h.book, current_page()->first + i, line, links);

        for(size_t k = 0; k < n; k++) add_link(i, links[k].column, links[k].width, links[k].target, -1);
    }
}

static void draw(void)
{
    tui_screen       *s = &h.screen;
    const help_topic *t = current();
    char              line[HELP_LINE_MAX], text[HELP_LINE_MAX + 32];
    help_link         links[HELP_LINKS];
    int               rows = text_rows();

    tui_menu_bar_draw(s, &menu_bar, -1, false);

    // The title, and the topic's pages.
    tui_fill(s, (tui_rect){1, 0, 1, (int)s->columns}, ' ', attr_bar());
    snprintf(text, sizeof(text), " %s%s%s", t->title, h.page ? ": " : "", h.page ? current_page()->name : "");
    tui_text(s, 1, 0, (int)s->columns, text, attr_bar(), false);
    tui_fill(s, (tui_rect){2, 0, 2, (int)s->columns}, ' ', attr_text());

    for(size_t i = 0; i < h.link_count && h.links[i].line == SIZE_MAX; i++)
    {
        view_link *l       = &h.links[i];
        bool       chosen  = (int)i == h.selected;
        bool       showing = (size_t)l->page == h.page;
        uint8_t    attr    = chosen ? attr_selected() : showing ? attr_bar() : attr_link();

        snprintf(text, sizeof(text), "<%s>", page_label(t, (size_t)l->page));
        tui_text(s, 2, l->column, l->width, text, attr, false);
    }

    for(int c = 0; c < (int)s->columns; c++) tui_put(s, 3, c, 0xC4, attr_text());

    // The text, with its links, and the scroll bar.
    for(int r = 0; r < rows; r++)
    {
        size_t i   = h.top + (size_t)r;
        int    row = text_top() + r;

        tui_fill(s, (tui_rect){row, 0, 1, (int)s->columns - 1}, ' ', attr_text());

        if(i >= current_page()->count) continue;

        size_t n = help_render(&h.book, current_page()->first + i, line, links);

        tui_text(s, row, 0, (int)s->columns - 1, line, attr_text(), false);

        for(size_t k = 0; k < n; k++)
        {
            bool chosen = false;

            for(size_t m = 0; m < h.link_count; m++)
                if(h.links[m].line == i && h.links[m].column == links[k].column) chosen = (int)m == h.selected;

            for(int c = 0; c < links[k].width && links[k].column + c < (int)s->columns - 1; c++)
                tui_put(s, row, links[k].column + c, (uint8_t)line[links[k].column + c],
                        chosen ? attr_selected() : attr_link());
        }

        if(i == h.found_line)
            for(int c = 0; c < h.found_width && h.found_column + c < (int)s->columns - 1; c++)
                tui_put(s, row, h.found_column + c, (uint8_t)line[h.found_column + c], attr_selected());
    }

    size_t count = current_page()->count;
    int    thumb = count > (size_t)rows ? (int)(h.top * (size_t)(rows - 1) / (count - (size_t)rows)) : 0;

    for(int r = 0; r < rows; r++)
        tui_put(s, text_top() + r, (int)s->columns - 1, r == thumb && count > (size_t)rows ? 0xDB : 0xB1, attr_text());

    tui_status(s, " <Alt+C=Contents>  <Alt+N=Next>  <Alt+B=Back>  <F1=Help on HELP>");
    tui_flush(s);
}

// ----- Moving about

static void clamp_top(void)
{
    size_t count = current_page()->count, rows = (size_t)text_rows();

    if(count <= rows)
        h.top = 0;
    else if(h.top > count - rows)
        h.top = count - rows;
}

static void remember(void)
{
    if(h.history_count == HISTORY)
    {
        memmove(h.history, h.history + 1, (HISTORY - 1) * sizeof(place));
        h.history_count--;
    }

    h.history[h.history_count++] = (place){h.topic, h.page, h.top};
}

static void show(size_t topic, size_t page, size_t top)
{
    h.topic      = topic;
    h.page       = page < h.book.topics[topic].page_count ? page : 0;
    h.top        = top;
    h.selected   = -1;
    h.found_line = SIZE_MAX;
    clamp_top();
    collect_links();
}

static void go(const char *name)
{
    const help_topic *t = help_find(&h.book, name);

    if(!t) return;

    remember();
    show(help_index(&h.book, t), 0, 0);
}

static void back(void)
{
    if(!h.history_count) return;

    place p = h.history[--h.history_count];

    show(p.topic, p.page, p.top);
}

static void follow(int index)
{
    if(index < 0 || (size_t)index >= h.link_count) return;

    view_link *l = &h.links[index];

    if(l->line == SIZE_MAX)
    {
        if((size_t)l->page == h.page) return;

        remember();
        show(h.topic, (size_t)l->page, 0);
    }
    else
        go(l->target);
}

/** Chooses the next or previous link, and scrolls the text to it. */
static void choose(int step)
{
    if(!h.link_count) return;

    h.selected = h.selected < 0 ? (step > 0 ? 0 : (int)h.link_count - 1)
                                : (h.selected + step + (int)h.link_count) % (int)h.link_count;

    size_t line = h.links[h.selected].line, rows = (size_t)text_rows();

    if(line != SIZE_MAX && (line < h.top || line >= h.top + rows)) h.top = line >= rows / 2 ? line - rows / 2 : 0;

    clamp_top();
}

// ----- Searching

static bool matches(const char *line, size_t at, const char *what)
{
    for(size_t i = 0; what[i]; i++)
    {
        char a = line[at + i], b = what[i];

        if(!a || (h.find_case ? a != b : toupper((unsigned char)a) != toupper((unsigned char)b))) return false;
    }

    return true;
}

/** Finds the next place with the text, after the last one found, through every page of every topic. */
static void find_next(void)
{
    if(!h.find[0]) return;

    size_t topics = h.book.topic_count, topic = h.topic, page = h.page;
    size_t line  = h.found_line == SIZE_MAX ? h.top : h.found_line;
    int    after = h.found_line == SIZE_MAX ? 0 : h.found_column + 1;
    char   shown[HELP_LINE_MAX];

    help_link links[HELP_LINKS];

    for(size_t step = 0; step <= topics * 8; step++)
    {
        const help_topic *t = &h.book.topics[topic];

        for(; page < t->page_count; page++, line = 0, after = 0)
            for(; line < t->pages[page].count; line++, after = 0)
            {
                help_render(&h.book, t->pages[page].first + line, shown, links);

                for(size_t at = (size_t)after; shown[at]; at++)
                    if(matches(shown, at, h.find))
                    {
                        if(topic != h.topic || page != h.page) remember();

                        show(topic, page, line);
                        h.found_line   = line;
                        h.found_column = (int)at;
                        h.found_width  = (int)strlen(h.find);
                        return;
                    }
            }

        topic = (topic + 1) % topics;
        page  = 0;
        line  = 0;
    }

    tui_message(&h.screen, "Find", "Match not found.", "OK", false);
}

static void find_dialog(void)
{
    char        text[64];
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Find &What:"},
        {.kind = TUI_FIELD, .row = 1, .column = 14, .width = 34, .text = text, .size = sizeof(text)},
        {.kind = TUI_CHECK, .row = 3, .column = 2, .label = "&Match Upper/Lowercase", .checked = h.find_case},
        {.kind = TUI_BUTTON, .row = 5, .column = 12, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 5, .column = 26, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {"Find", -1, -1, 9, 52, controls, sizeof(controls) / sizeof(controls[0]), 1, false};

    snprintf(text, sizeof(text), "%s", h.find);

    if(tui_dialog_run(&h.screen, &dialog) != 1 || !text[0]) return;

    snprintf(h.find, sizeof(h.find), "%s", text);
    h.find_case  = controls[2].checked;
    h.found_line = SIZE_MAX;
    find_next();
}

// ----- Printing

static void print_page(void)
{
    if(tui_message(&h.screen, "Print", "Print the page shown on PRN?", "OK|Cancel", false) != 0) return;

    FILE     *prn = fopen("PRN", "w");
    char      line[HELP_LINE_MAX];
    help_link links[HELP_LINKS];
    bool      ok = prn != NULL && fprintf(prn, "%s\r\n\r\n", current()->title) > 0;

    for(size_t i = 0; ok && i < current_page()->count; i++)
    {
        help_render(&h.book, current_page()->first + i, line, links);
        ok = fprintf(prn, "%s\r\n", line) >= 0;
    }

    if(prn) ok = fclose(prn) == 0 && ok;

    if(!ok) tui_message(&h.screen, "Print", "The printer is not ready.", "OK", true);
}

// ----- Events

/** The link at a cell of the screen, or -1. */
static int link_at(int row, int column)
{
    for(size_t i = 0; i < h.link_count; i++)
    {
        view_link *l = &h.links[i];
        int        r = l->line == SIZE_MAX ? 2 : text_top() + (int)(l->line - h.top);

        if(l->line != SIZE_MAX && (l->line < h.top || l->line >= h.top + (size_t)text_rows())) continue;

        if(r == row && column >= l->column && column < l->column + l->width) return (int)i;
    }

    return -1;
}

static void next_topic(int step)
{
    remember();
    show((h.topic + h.book.topic_count + (size_t)(int64_t)step) % h.book.topic_count, 0, 0);
}

/** Handles a key: false to end HELP. */
static bool key(const tui_event *e)
{
    size_t rows = (size_t)text_rows();

    if(e->modifiers & TUI_MOD_ALT) switch(e->key)
        {
            case 'B':
                back();
                return true;
            case 'C':
                go("CONTENTS");
                return true;
            case 'N':
                next_topic(1);
                return true;
            case 'P':
                next_topic(-1);
                return true;
            default:
                return true;
        }

    switch(e->key)
    {
        case TUI_KEY_UP:
            h.top = h.top ? h.top - 1 : 0;
            break;
        case TUI_KEY_DOWN:
            h.top++;
            break;
        case TUI_KEY_PAGE_UP:
            h.top = h.top > rows ? h.top - rows : 0;
            break;
        case TUI_KEY_PAGE_DOWN:
            h.top += rows;
            break;
        case TUI_KEY_HOME:
            h.top = 0;
            break;
        case TUI_KEY_END:
            h.top = current_page()->count;
            break;
        case '\t':
            choose(1);
            break;
        case TUI_KEY_BACKTAB:
            choose(-1);
            break;
        case '\r':
            follow(h.selected);
            break;
        case '\b':
            back();
            break;
        case TUI_KEY_F1:
            go("HELP");
            break;
        case TUI_KEY_F1 + 2:
            find_next();
            break;
        case 27:
            // Esc lets go of the chosen link, or ends HELP.
            if(h.selected < 0) return false;

            h.selected = -1;
            break;
        default:
            break;
    }

    clamp_top();
    return true;
}

static int run(void)
{
    tui_event e;

    for(;;)
    {
        draw();

        if(!tui_event_next(&h.screen, &e, true)) continue;

        if(e.kind == TUI_EVENT_KEY && tui_menu_opens(&menu_bar, &e))
        {
            switch(tui_menu_run(&h.screen, &menu_bar, &e))
            {
                case CMD_PRINT:
                    print_page();
                    break;
                case CMD_EXIT:
                    return 0;
                case CMD_FIND:
                    find_dialog();
                    break;
                case CMD_AGAIN:
                    find_next();
                    break;
                default:
                    break;
            }

            continue;
        }

        if(e.kind == TUI_EVENT_KEY && !key(&e)) return 0;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            if(e.wheel)
            {
                h.top = e.wheel < 0 ? (h.top > 3 ? h.top - 3 : 0) : h.top + 3;
                clamp_top();
            }
            else if(e.pressed & TUI_MOUSE_LEFT)
            {
                int link = link_at(e.row, e.column);

                if(link >= 0)
                    follow(link);
                else if(e.column == (int)h.screen.columns - 1 && e.row >= text_top())
                {
                    size_t rows = (size_t)text_rows();

                    h.top = e.row < text_top() + text_rows() / 2 ? (h.top > rows ? h.top - rows : 0) : h.top + rows;
                    clamp_top();
                }
                else if(e.row == (int)h.screen.rows - 1)
                {
                    // The status bar's keys, by where they are written.
                    if(e.column < 19)
                        go("CONTENTS");
                    else if(e.column < 33)
                        next_topic(1);
                    else if(e.column < 47)
                        back();
                    else
                        go("HELP");
                }
            }
        }
    }
}

int main(int argc, char **argv)
{
    const char *name = NULL;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(a[0] == '/')
        {
            if(!dos64_stricmp(a, "/B") || !dos64_stricmp(a, "/NOHI"))
                h.mono = true;
            else if(dos64_stricmp(a, "/G") && dos64_stricmp(a, "/H"))
            {
                printf("Invalid switch - %s\n", a);
                return 1;
            }

            continue;
        }

        if(name)
        {
            printf("Too many parameters - %s\n", a);
            return 1;
        }

        name = a;
    }

    if(!load()) return 1;

    const help_topic *start = name ? topic_named(name) : help_find(&h.book, "CONTENTS");

    // Written as text when the output is not the screen.
    if(!dos64_is_console(1))
    {
        if(!start)
        {
            printf("No help is available for %s\n", name);
            return 1;
        }

        write_topic(start);
        return 0;
    }

    if(!start) start = help_find(&h.book, "CONTENTS");

    if(!start) start = &h.book.topics[0];

    if(!tui_dos64_open(&h.screen, h.mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("Insufficient memory\n");
        return 1;
    }

    show(help_index(&h.book, start), 0, 0);

    if(name && !topic_named(name))
    {
        char text[96];

        snprintf(text, sizeof(text), "No help is available for %s.", name);
        draw();
        tui_message(&h.screen, "Help", text, "OK", false);
    }

    int code = run();

    tui_dos64_close(&h.screen);
    help_free(&h.book);
    free(h.links);
    return code;
}
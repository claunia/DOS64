// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file control.c
 * @brief Sapphire's controls: trees of objects, menus, dialogs, alerts (D344, D402, D404).
 *
 * Grown from MAXVIEW's ui.c. The components live in SAPPHIRE.EXE, the host. Everything the host draws for a
 * program — a menu bar, a pull-down, a dialog, an alert — is a tree of sap_object's, and the host walks the tree
 * to draw it, to find what the pointer is over, and to edit what the keys type. The program builds the tree in its
 * own memory; the host reads it there (D403), and nothing is copied through the pipe.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "sap_control.h"

/* Text metrics derive from the font (D269): the line height is the font's, so the same code serves the 8-pixel
 * TrueType system font and the 16-pixel BIOS bitmap fallback. Horizontal gutters stay fixed pixels. */

/** The menu bar's height: the line height and a pixel above and below. */
static int menu_height(const sap_font *font)
{
    /* The bar keeps room below the text for the mnemonic underline, which sits a row under the baseline
     *  (D427), a clear row under it, and the border. */
    return font->height + 5;
}

/* The tick of a checked pull-down item (D468): where it starts in the item's left margin, and its size. The
 *  text starts 11 pixels in, so the tick and a pixel either side of it fit before it. */
#define SAP_MENU_TICK_X 2
#define SAP_MENU_TICK_W 7
#define SAP_MENU_TICK_H 6

/* A pull-down item's height: its own when set, else the line height plus two rows so the mnemonic
 *  underline under the baseline (D427) fits inside the item with a clear row below the letters. */
static int menu_item_height(const sap_font *font, const sap_object *item)
{
    return item->h > 0 ? item->h : font->height + 2;
}

/* ----- Labels. */

size_t sap_label(const char *label, char *out, size_t size, int *underline)
{
    size_t n = 0;

    if(underline) *underline = -1;

    for(const char *p = label; *p && n + 1 < size; p++)
    {
        if(*p == '&' && p[1] && p[1] != '&')
        {
            if(underline) *underline = (int)n;
            continue;
        }

        /* && is one &; a lone & at the end marks nothing, so it shows as itself. */
        if(*p == '&' && p[1] == '&') p++;

        out[n++] = *p;
    }

    out[n] = '\0';
    return n;
}

char sap_mnemonic(const char *label)
{
    char text[128];
    int  underline;

    sap_label(label, text, sizeof(text), &underline);

    if(underline < 0) return 0;

    char c = text[underline];

    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

int sap_label_width(const sap_font *font, const char *label)
{
    char text[128];
    int  underline;
    int  w = 0;

    sap_label(label, text, sizeof(text), &underline);
    sap_font_measure(font, text, strlen(text), &w, NULL);

    return w;
}

/* ----- Alt+letter. */

static const char alt_letters[] = "QWERTYUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0ZXCVBNM";

char sap_alt_letter(uint16_t key, unsigned shift)
{
    uint8_t scan = key >> 8;

    if((key & 0xFF) && !(shift & SAP_MOD_ALT)) return 0;

    if(scan >= 0x10 && scan < 0x10 + sizeof(alt_letters) - 1) return alt_letters[scan - 0x10];

    /* The digit row: 1 to 9 and 0, as the keys give them (02h to 0Bh) or as the BIOS gives them with Alt (78h to
     * 81h), for the labels that underline a digit. */
    static const char digits[] = "1234567890";

    if(scan >= 0x02 && scan <= 0x0B) return digits[scan - 0x02];
    if(scan >= 0x78 && scan <= 0x81) return digits[scan - 0x78];

    return 0;
}

/* ----- Text fields. */

void sap_field_set(sap_field *f, const char *text, int max)
{
    f->max = max > 79 ? 79 : max;
    strncpy(f->text, text, (size_t)f->max);
    f->text[f->max] = 0;
    f->length = (int)strlen(f->text);
    f->cursor = f->length;
}

bool sap_field_key(sap_field *f, uint16_t key, unsigned shift)
{
    if(!f) return false;

    /* The key arrives as the keyboard gives it: the character in the low byte, the scan code in the
     * high one, so 'A' comes as 0x1E41 and Backspace as 0x0E08 (D402). */
    unsigned ch = key & 0xFF;

    if(ch >= 32 && ch < 127 && f->length < f->max)
    {
        /* Inserts at the cursor, moving the rest of the text right. */
        memmove(f->text + f->cursor + 1, f->text + f->cursor, (size_t)(f->length - f->cursor + 1));
        f->text[f->cursor] = (char)ch;
        f->cursor++;
        f->length++;
        return true;
    }

    /* Ctrl+Backspace empties the field (D418); the word may carry 08h or 7Fh as its character. */
    if((key >> 8) == 0x0E && (shift & SAP_MOD_CTRL))
    {
        f->text[0] = 0;
        f->length  = 0;
        f->cursor  = 0;
        return true;
    }

    switch(key)
    {
        case 0x0E08: /* Backspace: deletes the character before the cursor. */
            if(f->cursor > 0)
            {
                memmove(f->text + f->cursor - 1, f->text + f->cursor, (size_t)(f->length - f->cursor + 1));
                f->cursor--;
                f->length--;
            }
            return true;

        case 0x5300: /* Delete: deletes the character at the cursor. */
            if(f->cursor < f->length)
            {
                memmove(f->text + f->cursor, f->text + f->cursor + 1, (size_t)(f->length - f->cursor));
                f->length--;
            }
            return true;

        case 0x4B00: /* Left. */
            if(f->cursor > 0) f->cursor--;
            return true;

        case 0x4D00: /* Right. */
            if(f->cursor < f->length) f->cursor++;
            return true;

        case 0x4700: /* Home. */
            f->cursor = 0;
            return true;

        case 0x4F00: /* End. */
            f->cursor = f->length;
            return true;
    }

    return false;
}

/* ----- Combo boxes (D490). */

const char *sap_combo_line(const char *text, int index, size_t *length)
{
    if(length) *length = 0;

    if(!text || index < 0) return NULL;

    const char *p = text;

    for(int line = 0;; line++)
    {
        const char *nl = p;

        while(*nl && *nl != '\n') nl++;

        if(line == index)
        {
            if(length) *length = (size_t)(nl - p);
            return p;
        }

        if(!*nl) return NULL;

        p = nl + 1;
    }
}

int sap_combo_find(const char *text, const char *line)
{
    if(!text || !line) return -1;

    size_t      want = strlen(line), n;
    const char *p;

    for(int i = 0; (p = sap_combo_line(text, i, &n)) != NULL; i++)
        if(n == want && memcmp(p, line, n) == 0) return i;

    return -1;
}

bool sap_combo_select(sap_combo *c, const char *text, int index, bool editable)
{
    size_t      n;
    const char *line = sap_combo_line(text, index, &n);

    if(!c || !line) return false;

    bool changed = c->selected != index;

    c->selected = index;

    if(editable)
    {
        /* The field takes what fits of the line, as sap_field_set() does. */
        int max = c->field.max > 0 && c->field.max < (int)sizeof(c->field.text) ? c->field.max
                                                                                : (int)sizeof(c->field.text) - 1;

        if(n > (size_t)max) n = (size_t)max;

        if((size_t)c->field.length != n || memcmp(c->field.text, line, n) != 0) changed = true;

        memcpy(c->field.text, line, n);
        c->field.text[n] = 0;
        c->field.max     = max;
        c->field.length  = (int)n;
        c->field.cursor  = (int)n;
    }

    return changed;
}

/* A letter without its case, for the letters of ASCII. */
static unsigned combo_fold(unsigned ch) { return ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch; }

bool sap_combo_key(sap_combo *c, const char *text, bool editable, uint16_t key, unsigned shift)
{
    if(!c) return false;

    int lines = sap_list_line_count(text);

    switch(key)
    {
        case 0x4800: /* Up. */
            if(c->selected > 0) sap_combo_select(c, text, c->selected - 1, editable);
            return true;

        case 0x5000: /* Down: from no line, the first. */
            if(c->selected < lines - 1) sap_combo_select(c, text, c->selected < 0 ? 0 : c->selected + 1, editable);
            return true;
    }

    if(editable)
    {
        /* The field has the rest, Home and End among them; the chosen line is the one its text is. */
        if(c->field.max <= 0 || c->field.max >= (int)sizeof(c->field.text))
            c->field.max = (int)sizeof(c->field.text) - 1;

        if(!sap_field_key(&c->field, key, shift)) return false;

        c->selected = sap_combo_find(text, c->field.text);
        return true;
    }

    switch(key)
    {
        case 0x4700: /* Home. */
            if(lines > 0) sap_combo_select(c, text, 0, false);
            return true;

        case 0x4F00: /* End. */
            if(lines > 0) sap_combo_select(c, text, lines - 1, false);
            return true;
    }

    /* A letter goes to the next line that starts with it, round from the chosen one. */
    unsigned ch = key & 0xFF;

    if(ch > 32 && ch < 127 && lines > 0)
    {
        for(int i = 1; i <= lines; i++)
        {
            int         at = ((c->selected < 0 ? -1 : c->selected) + i) % lines;
            size_t      n;
            const char *line = sap_combo_line(text, at, &n);

            if(line && n > 0 && combo_fold((unsigned char)line[0]) == combo_fold(ch))
            {
                sap_combo_select(c, text, at, false);
                break;
            }
        }

        return true;
    }

    return false;
}

int sap_combo_visible(const sap_combo *c, int lines)
{
    int rows = c && c->rows > 0 ? c->rows : SAP_COMBO_ROWS;

    if(lines < rows) rows = lines;

    return rows < 1 ? 1 : rows;
}

sap_rect sap_combo_drop_rect(sap_rect control, int visible, int line_h, int screen_h)
{
    int h = visible * (line_h > 0 ? line_h : 1) + 4;

    /* Under the control, their outlines one over the other; above it when the screen ends first and
     * there is the room. */
    int y = control.y + control.h - 1;

    if(y + h > screen_h && control.y + 1 - h >= 0) y = control.y + 1 - h;

    return (sap_rect){control.x, y, control.w, h};
}

sap_rect sap_combo_drop_bar(sap_rect r, int lines, int line_h)
{
    int visible = (r.h - 4) / (line_h > 0 ? line_h : 1);

    if(lines <= visible) return (sap_rect){0, 0, 0, 0};

    return (sap_rect){r.x + r.w - 1 - SAP_LIST_SCROLL_W, r.y + 1, SAP_LIST_SCROLL_W, r.h - 2};
}

void sap_combo_drop_draw(sap_surface *s, const sap_font *font, const sap_theme *theme, sap_rect r,
                         const char *text, int top, int highlighted)
{
    int      line_h  = font->height > 0 ? font->height : 1;
    int      lines   = sap_list_line_count(text);
    int      visible = (r.h - 4) / line_h;
    sap_rect bar     = sap_combo_drop_bar(r, lines, line_h);
    int      text_w  = r.w - 4 - bar.w;

    sap_draw_fill(s, r, theme->paper);
    sap_draw_frame(s, r, 1, theme->text);

    if(highlighted >= top && highlighted < top + visible)
        sap_draw_pattern_fill(s, (sap_rect){r.x + 2, r.y + 2 + (highlighted - top) * line_h, text_w, line_h},
                              &theme->title_pattern, theme->title_fg, theme->title_bg);

    sap_rect save = s->clip;

    sap_surface_clip(s, sap_rect_intersect((sap_rect){r.x + 2, r.y + 2, text_w, r.h - 4}, save));

    for(int i = 0; i < visible; i++)
    {
        size_t      n;
        const char *line = sap_combo_line(text, top + i, &n);

        if(!line) break;

        sap_draw_text(s, font, r.x + 4, r.y + 2 + i * line_h, line, n, theme->text, (sap_colour){0, 0, 0, 0});
    }

    s->clip = save;

    if(bar.w > 0) sap_draw_vscrollbar(s, bar, theme, (sap_scroll){lines, visible, top});
}

int sap_combo_drop_at(sap_rect r, int lines, int top, int line_h, int x, int y)
{
    if(line_h <= 0) line_h = 1;

    sap_rect bar = sap_combo_drop_bar(r, lines, line_h);

    if(x < r.x + 1 || x >= r.x + r.w - 1 - bar.w || y < r.y + 2 || y >= r.y + r.h - 2) return -1;

    int line = top + (y - r.y - 2) / line_h;

    return line < lines ? line : -1;
}

/* ----- Tree walking: draw. */

/** A dotted rectangle, as ViewMAX 2 draws around the focused control's label (D424). */
static void focus_rect(sap_surface *s, int x, int y, int w, int h, sap_colour colour)
{
    sap_draw_dotted_hline(s, x, y, w, colour);
    sap_draw_dotted_hline(s, x, y + h - 1, w, colour);
    sap_draw_dotted_vline(s, x, y, h, colour);
    sap_draw_dotted_vline(s, x + w - 1, y, h, colour);
}

/** A tab (D438): a box open at the bottom, its top corners rounded, light inside its top and left edges and
 *  dark inside its right one. The open tab is as high as its object and filled with the paper, so that it
 *  runs into the page under it; the others start two pixels lower, have the face and close with a line. */
static void tab_draw(sap_surface *s, sap_rect r, const sap_theme *theme, bool open)
{
    if(!open)
    {
        r.y += 2;
        r.h -= 2;
    }

    if(r.w < 4 || r.h < 4) return;

    sap_rect inner = {r.x + 1, r.y + 1, r.w - 2, r.h - 1};

    if(open)
        sap_draw_fill(s, inner, theme->paper);
    else
        sap_draw_pattern_fill(s, inner, &theme->face_pattern, theme->face_fg, theme->face_bg);

    sap_draw_hline(s, r.x + 1, r.y, r.w - 2, theme->text);
    sap_draw_vline(s, r.x, r.y + 1, r.h - 1, theme->text);
    sap_draw_vline(s, r.x + r.w - 1, r.y + 1, r.h - 1, theme->text);

    sap_draw_hline(s, r.x + 1, r.y + 1, r.w - 3, theme->highlight);
    sap_draw_vline(s, r.x + 1, r.y + 1, r.h - 1, theme->highlight);
    sap_draw_vline(s, r.x + r.w - 2, r.y + 1, r.h - 1, theme->shadow);

    if(!open) sap_draw_hline(s, r.x, r.y + r.h - 1, r.w, theme->text);
}

/** A radio button's well (D438): a circle of radius @p r in the text colour, and inside it a ring that is
 *  dark on its upper left half and light on its lower right one, around the paper. */
static void radio_draw(sap_surface *s, int cx, int cy, int r, const sap_theme *theme)
{
    sap_draw_disc(s, cx, cy, r, theme->paper);

    int inner = r - 1;

    for(int dy = -inner; dy <= inner; dy++)
        for(int dx = -inner; dx <= inner; dx++)
        {
            int d = 4 * (dx * dx + dy * dy);

            if(d > (2 * inner + 1) * (2 * inner + 1) || d <= (2 * inner - 1) * (2 * inner - 1)) continue;

            sap_draw_pixel(s, cx + dx, cy + dy, dx + dy < 0 ? theme->shadow : theme->highlight);
        }

    sap_draw_circle(s, cx, cy, r, theme->text);
}

/** Draws one object and its children, at the absolute position @p x, @p y. */
static void object_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                        const sap_object *obj, int x, int y)
{
    if(obj->flags & SAP_OBJ_FLAG_HIDDEN) return;

    int ax = x + obj->x;
    int ay = y + obj->y;

    /* Text centers vertically within its object, so a tree built for one font size stays right with another
     * (D269). A check box or radio button's side derives from the line height, with a minimum so the control
     * stays visible with a small font. */
    int ty = ay + (obj->h - font->height) / 2;
    if(ty < ay) ty = ay;

    int box = font->height - 4;
    if(box < 11) box = 11; /* an outline, a bezel and a mark of five pixels at least (D438) */

    switch(obj->kind)
    {
        case SAP_OBJ_BOX:
            if(obj->flags & SAP_OBJ_FLAG_SEPARATOR)
            {
                sap_draw_dotted_hline(s, ax, ay + obj->h / 2, obj->w, theme->text);
            }
            else
            {
                sap_draw_fill(s, (sap_rect){ax, ay, obj->w, obj->h}, theme->paper);
                sap_draw_frame(s, (sap_rect){ax, ay, obj->w, obj->h}, 1, theme->text);
            }
            break;

        case SAP_OBJ_TEXT:
        case SAP_OBJ_BUTTON:
        {
            sap_colour fg = (obj->state & SAP_OBJ_STATE_DISABLED) ? theme->shadow : theme->text;
            bool       tab = obj->kind == SAP_OBJ_BUTTON && (obj->flags & SAP_OBJ_FLAG_TAB);

            /* A push button is a raised box under its label, with rounded corners, a bezel of one pixel, or
             * of two when it is the default, and its edges changing places while it is held down; a tab is a
             * box open at the bottom, and the open one's label is never dimmed (D438). */
            if(tab)
            {
                bool open = (obj->state & SAP_OBJ_STATE_CHECKED) != 0;

                tab_draw(s, (sap_rect){ax, ay, obj->w, obj->h}, theme, open);

                if(open)
                    fg = theme->text;
                else
                    ty++;
            }
            else if(obj->kind == SAP_OBJ_BUTTON)
                sap_draw_box3d(s, (sap_rect){ax, ay, obj->w, obj->h}, theme,
                               (obj->flags & SAP_OBJ_FLAG_DEFAULT) ? 2 : 1,
                               SAP_BOX_ROUND | ((obj->state & SAP_OBJ_STATE_SELECTED) ? SAP_BOX_PRESSED : 0));

            if(obj->text)
            {
                char   text[256];
                int    underline;
                size_t n = sap_label(obj->text, text, sizeof(text), &underline);

                if(obj->kind == SAP_OBJ_BUTTON)
                {
                    /* A button's label stays one centered line. */
                    int tw = 0, tx = ax;
                    sap_font_measure(font, text, n, &tw, NULL);
                    tx = ax + (obj->w - tw) / 2;
                    if(tx < ax) tx = ax;

                    sap_draw_text(s, font, tx, ty, text, n, fg, (sap_colour){0, 0, 0, 0});

                    if(underline >= 0)
                    {
                        int ux = 0, uw = 0;
                        sap_font_measure(font, text, (size_t)underline, &ux, NULL);
                        sap_font_measure(font, text + underline, 1, &uw, NULL);
                        sap_draw_fill(s, (sap_rect){tx + ux, ty + sap_font_underline_row(font), uw, 1},
                                      theme->mnemonic);
                    }

                    /* The focus shows as a dotted rectangle around the label (D424). */
                    if(obj->state & SAP_OBJ_STATE_FOCUSED)
                        focus_rect(s, tx - 2, ty - 1, tw + 4, font->height + 2, theme->text);
                }
                else
                {
                    /* A text label word-wraps to its object's width and continues on the next line
                     * (D420), the block centered vertically as one line was, clipped to the object so it
                     * never draws past the container's edge. */
                    /* A label without a width, as a resource's TEXT with 0 for it, is one line as long as
                     * its text: it neither wraps nor is cut at its own right edge (D437). */
                    bool sized = obj->w > 0;
                    int  width = sized ? obj->w : 0; /* 0 does not wrap */

                    int    lines = 0;
                    size_t pos = 0, off, len;

                    while(sap_text_wrap_next(text, font, width, &pos, &off, &len)) lines++;

                    if(lines < 1) lines = 1;

                    int ty0 = ay + (obj->h - lines * font->height) / 2;

                    if(ty0 < ay) ty0 = ay;

                    sap_rect save = s->clip;
                    if(sized) s->clip = sap_rect_intersect((sap_rect){ax, ay, obj->w, obj->h}, save);

                    pos   = 0;
                    int i = 0;

                    while(sap_text_wrap_next(text, font, width, &pos, &off, &len))
                    {
                        int ly = ty0 + i * font->height;

                        sap_draw_text(s, font, ax, ly, text + off, len, fg, (sap_colour){0, 0, 0, 0});

                        if(underline >= 0 && (size_t)underline >= off && (size_t)underline < off + len)
                        {
                            int ux = 0, uw = 0;
                            sap_font_measure(font, text + off, (size_t)underline - off, &ux, NULL);
                            sap_font_measure(font, text + underline, 1, &uw, NULL);
                            sap_draw_fill(s, (sap_rect){ax + ux, ly + sap_font_underline_row(font), uw, 1},
                                          theme->mnemonic);
                        }

                        i++;
                    }

                    s->clip = save;
                }
            }

            /* A chosen label inverts; a held push button shows it with its bezel, a tab not at all. */
            if((obj->state & SAP_OBJ_STATE_SELECTED) && obj->kind != SAP_OBJ_BUTTON)
                sap_draw_invert(s, (sap_rect){ax, ay, obj->w, obj->h});
            break;
        }

        case SAP_OBJ_CHECK:
        {
            /* A check box: a small box centered in the object and its label. */
            int by = ay + (obj->h - box) / 2;
            if(by < ay) by = ay;

            /* A well in the paper, and in it, when checked, the cross ViewMAX 2 draws, two pixels thick
             * (D438). */
            sap_draw_box3d(s, (sap_rect){ax, by, box, box}, theme, 1, SAP_BOX_SUNKEN | SAP_BOX_PAPER);

            if(obj->state & SAP_OBJ_STATE_CHECKED)
            {
                int n = box - 6;

                for(int i = 0; i < n; i++)
                {
                    sap_draw_hline(s, ax + 3 + i, by + 3 + i, i + 1 < n ? 2 : 1, theme->text);
                    sap_draw_hline(s, ax + 3 + n - 1 - i - (i + 1 < n ? 1 : 0), by + 3 + i, i + 1 < n ? 2 : 1,
                                   theme->text);
                }
            }
            if(obj->text)
            {
                char text[256];
                int  underline;
                sap_label(obj->text, text, sizeof(text), &underline);
                sap_draw_text(s, font, ax + box + 6, ty, text, strlen(text), theme->text, (sap_colour){0, 0, 0, 0});

                if(obj->state & SAP_OBJ_STATE_FOCUSED)
                {
                    int tw = 0;
                    sap_font_measure(font, text, strlen(text), &tw, NULL);
                    focus_rect(s, ax + box + 4, ty - 1, tw + 4, font->height + 2, theme->text);
                }
            }
            break;
        }

        case SAP_OBJ_RADIO:
        {
            /* A radio button: a small circle centered in the object and its label. */
            int cx = ax + box / 2, cy = ay + obj->h / 2, r = box / 2;
            radio_draw(s, cx, cy, r, theme);
            if(obj->state & SAP_OBJ_STATE_CHECKED)
            {
                int dr = r - 3;
                if(dr < 1) dr = 1;
                sap_draw_disc(s, cx, cy, dr, theme->text);
            }
            if(obj->text)
            {
                char text[256];
                int  underline;
                sap_label(obj->text, text, sizeof(text), &underline);
                sap_draw_text(s, font, ax + box + 6, ty, text, strlen(text), theme->text, (sap_colour){0, 0, 0, 0});

                if(obj->state & SAP_OBJ_STATE_FOCUSED)
                {
                    int tw = 0;
                    sap_font_measure(font, text, strlen(text), &tw, NULL);
                    focus_rect(s, ax + box + 4, ty - 1, tw + 4, font->height + 2, theme->text);
                }
            }
            break;
        }

        case SAP_OBJ_FIELD:
        {
            /* A well in the paper (D438). */
            sap_draw_box3d(s, (sap_rect){ax, ay, obj->w, obj->h}, theme, 1, SAP_BOX_SUNKEN | SAP_BOX_PAPER);
            /* The field's text is in its value as a pointer to a sap_field. */
            if(obj->value)
            {
                const sap_field *f = (const sap_field *)obj->value;
                int ty = ay + (obj->h - font->height) / 2;
                if(ty < ay + 1) ty = ay + 1;

                /* A secret field shows a star per character, as CONFIGURE does, and never its text (D431). */
                char         stars[sizeof(f->text)];
                const char  *shown = f->text;
                int          shown_len = f->length;

                if(obj->flags & SAP_OBJ_FLAG_SECRET)
                {
                    int n = f->length < (int)sizeof(stars) ? f->length : (int)sizeof(stars);
                    memset(stars, '*', (size_t)n);
                    shown     = stars;
                    shown_len = n;
                }

                sap_draw_text(s, font, ax + 3, ty, shown, (size_t)shown_len, theme->text,
                              (sap_colour){0, 0, 0, 0});

                /* The cursor, when the field has the focus: a bar after the characters before it. */
                if(obj->state & SAP_OBJ_STATE_FOCUSED)
                {
                    int cx = 0;
                    int cursor = f->cursor < shown_len ? f->cursor : shown_len;
                    sap_font_measure(font, shown, (size_t)cursor, &cx, NULL);
                    sap_draw_vline(s, ax + 3 + cx, ty, font->height, theme->text);
                }
            }
            break;
        }

        case SAP_OBJ_LIST:
        {
            /* A list box: a sunken frame, the visible lines, and the selected line highlighted.
             * The lines are in obj->text, separated by \n. The state (top, selected) is in a sap_list at
             * obj->value. When the sap_list has a paint callback, the host calls it for each visible line
             * instead; this function only draws the frame and the selection highlight. When the lines
             * overflow what is visible, a vertical scroll bar takes the right edge, as a window's bar
             * does (D430). */
            sap_draw_box3d(s, (sap_rect){ax, ay, obj->w, obj->h}, theme, 1, SAP_BOX_SUNKEN | SAP_BOX_PAPER);

            int top = 0, selected = -1, line_h = font->height > 0 ? font->height : 1;
            bool has_paint = false;
            if(obj->value)
            {
                const sap_list *l = (const sap_list *)obj->value;
                top       = l->top;
                selected  = l->selected;
                has_paint = l->paint != NULL;
                line_h    = sap_list_line_h(l, font->height);
            }

            int lines   = sap_list_line_count(obj->text);
            int visible = sap_list_visible(obj->h, line_h);
            int sb_w    = sap_list_scroll_w(lines, visible);
            int text_w  = obj->w - 4 - sb_w;

            /* Draw the selection highlight even when a paint callback draws the lines. */
            if(selected >= top && selected < top + visible)
            {
                int ly = ay + 2 + (selected - top) * line_h;
                sap_draw_pattern_fill(s, (sap_rect){ax + 2, ly, text_w, line_h}, &theme->title_pattern,
                                      theme->title_fg, theme->title_bg);
            }

            /* Draw the text lines only when there is no custom painter; the host calls the painter instead.
             * The lines are clipped to the text area, so a long line never runs under the scroll bar. */
            if(!has_paint && obj->text)
            {
                sap_rect save = s->clip;
                sap_surface_clip(s, sap_rect_intersect((sap_rect){ax + 2, ay + 2, text_w, obj->h - 4}, save));

                const char *p   = obj->text;
                int         line = 0;

                while(*p && line < top + visible)
                {
                    const char *nl = p;
                    while(*nl && *nl != '\n') nl++;

                    if(line >= top)
                    {
                        int ly = ay + 2 + (line - top) * line_h;
                        sap_draw_text(s, font, ax + 4, ly, p, (size_t)(nl - p), theme->text,
                                      (sap_colour){0, 0, 0, 0});
                    }

                    line++;
                    p = *nl ? nl + 1 : nl;
                }

                s->clip = save;
            }

            /* The scroll bar, when the lines overflow: the same bar a window draws (D430). */
            if(sb_w > 0)
            {
                sap_rect bar = {ax + obj->w - 2 - sb_w, ay + 2, sb_w, obj->h - 4};

                sap_draw_vscrollbar(s, bar, theme, (sap_scroll){lines, visible, top});
            }
            break;
        }

        case SAP_OBJ_COMBO:
        {
            /* A combo box (D490): a well with the chosen line, or the text typed in an editable one, and at
             * its right a button with an arrow that drops the list. The well and the button share the
             * column of outline between them. */
            int      bw   = obj->w > SAP_COMBO_BUTTON_W * 2 ? SAP_COMBO_BUTTON_W : obj->w / 2;
            sap_rect well = {ax, ay, obj->w - bw + 1, obj->h};
            sap_rect btn  = {ax + obj->w - bw, ay, bw, obj->h};

            bool       dimmed = (obj->state & SAP_OBJ_STATE_DISABLED) != 0;
            sap_colour ink    = dimmed ? theme->shadow : theme->text;

            sap_draw_box3d(s, well, theme, 1, SAP_BOX_SUNKEN | SAP_BOX_PAPER);
            sap_draw_box3d(s, btn, theme, 1, 0);

            /* The arrow: four rows, seven pixels to one, pointing down. */
            for(int i = 0; i < 4; i++)
                sap_draw_hline(s, btn.x + (btn.w - 7) / 2 + i, btn.y + (btn.h - 4) / 2 + i, 7 - 2 * i, ink);

            if(obj->value)
            {
                const sap_combo *c = (const sap_combo *)obj->value;

                const char *shown;
                size_t      n;

                if(obj->flags & SAP_OBJ_FLAG_EDITABLE)
                {
                    shown = c->field.text;
                    n     = (size_t)c->field.length;
                }
                else
                    shown = sap_combo_line(obj->text, c->selected, &n);

                int cy = ay + (obj->h - font->height) / 2;
                if(cy < ay + 1) cy = ay + 1;

                sap_rect save = s->clip;

                sap_surface_clip(s, sap_rect_intersect((sap_rect){well.x + 2, well.y + 2, well.w - 4, well.h - 4},
                                                       save));

                if(shown) sap_draw_text(s, font, ax + 3, cy, shown, n, ink, (sap_colour){0, 0, 0, 0});

                /* The focus: an editable one's cursor, as a field's; another's dotted ring, as a check
                 * box's label has (D424). */
                if((obj->state & SAP_OBJ_STATE_FOCUSED) && (obj->flags & SAP_OBJ_FLAG_EDITABLE))
                {
                    int cx     = 0;
                    int cursor = c->field.cursor < (int)n ? c->field.cursor : (int)n;

                    sap_font_measure(font, shown, (size_t)cursor, &cx, NULL);
                    sap_draw_vline(s, ax + 3 + cx, cy, font->height, theme->text);
                }

                s->clip = save;
            }

            if((obj->state & SAP_OBJ_STATE_FOCUSED) && !(obj->flags & SAP_OBJ_FLAG_EDITABLE))
                focus_rect(s, well.x + 2, well.y + 2, well.w - 4, well.h - 4, theme->text);
            break;
        }

        case SAP_OBJ_FRAME:
        {
            sap_draw_frame(s, (sap_rect){ax, ay, obj->w, obj->h}, 1, theme->shadow);
            if(obj->text)
            {
                char text[256];
                int  underline;
                sap_label(obj->text, text, sizeof(text), &underline);

                /* The label breaks the top border, as ViewMAX's group boxes do (D421): a paper gap is
                 * cleared in the border behind the text and the text drawn over it. The text's own
                 * background cannot clear the line — the TrueType face leaves uncovered pixels
                 * untouched — so the gap is cleared explicitly. */
                int tw = 0;
                sap_font_measure(font, text, strlen(text), &tw, NULL);
                int lx = ax + 8, ly = ay - font->height / 2;

                sap_draw_fill(s, (sap_rect){lx - 2, ay, tw + 4, 1}, theme->paper);
                sap_draw_text(s, font, lx, ly, text, strlen(text), theme->text, (sap_colour){0, 0, 0, 0});
            }
            break;
        }

        default:
            break;
    }

    /* Draw the children, relative to this object's origin. */
    for(const sap_object *c = obj->child; c; c = c->next)
        object_draw(s, font, theme, c, ax, ay);
}

void sap_tree_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                   const sap_object *obj, int x, int y)
{
    if(obj) object_draw(s, font, theme, obj, x, y);
}

/* ----- Tree walking: hit-test. */

/** Finds the innermost selectable object at (@p x, @p y), searching from @p obj at absolute (@p ox, @p oy). */
static sap_object *object_find(sap_object *obj, int ox, int oy, int x, int y)
{
    if(obj->flags & SAP_OBJ_FLAG_HIDDEN) return NULL;

    int ax = ox + obj->x;
    int ay = oy + obj->y;

    /* Check the children first: the innermost object wins. */
    for(sap_object *c = obj->child; c; c = c->next)
    {
        sap_object *found = object_find(c, ax, ay, x, y);
        if(found) return found;
    }

    /* Then this object itself. */
    if((obj->flags & SAP_OBJ_FLAG_SELECTABLE) &&
       x >= ax && y >= ay && x < ax + obj->w && y < ay + obj->h)
        return obj;

    return NULL;
}

sap_object *sap_tree_find(sap_object *obj, int ox, int oy, int x, int y)
{
    return obj ? object_find(obj, ox, oy, x, y) : NULL;
}

/* ----- Tree walking: absolute position. */

/** Finds @p obj's absolute position by walking the tree from @p root. */
static bool object_offset(const sap_object *root, const sap_object *obj, int rx, int ry, int *x, int *y)
{
    if(root == obj)
    {
        *x = rx + root->x;
        *y = ry + root->y;
        return true;
    }

    int ax = rx + root->x;
    int ay = ry + root->y;

    for(const sap_object *c = root->child; c; c = c->next)
        if(object_offset(c, obj, ax, ay, x, y)) return true;

    return false;
}

void sap_tree_offset(const sap_object *root, const sap_object *obj, int root_x, int root_y, int *x, int *y)
{
    if(!object_offset(root, obj, root_x, root_y, x, y))
    {
        *x = 0;
        *y = 0;
    }
}

void sap_radio_select(sap_object *parent, sap_object *selected)
{
    sap_object *first = parent->child;

    /* The group starts at the last flagged radio up to the selected one, itself included. */
    for(sap_object *c = parent->child; c; c = c->next)
    {
        if(c->kind == SAP_OBJ_RADIO && (c->flags & SAP_OBJ_FLAG_RADIO_GROUP)) first = c;
        if(c == selected) break;
    }

    for(sap_object *c = first; c; c = c->next)
    {
        if(c != first && c->kind == SAP_OBJ_RADIO && (c->flags & SAP_OBJ_FLAG_RADIO_GROUP)) break;
        if(c->kind == SAP_OBJ_RADIO && c != selected) c->state &= ~SAP_OBJ_STATE_CHECKED;
    }

    selected->state |= SAP_OBJ_STATE_CHECKED;
}

/* ----- Menu bar: a tree whose root is a box, its children the titles, each title's child its pull-down. */

int sap_menu_bar_count(const sap_object *bar)
{
    int n = 0;
    for(const sap_object *c = bar ? bar->child : NULL; c; c = c->next) n++;
    return n;
}

sap_object *sap_menu_bar_title(sap_object *bar, int index)
{
    sap_object *c = bar ? bar->child : NULL;
    while(c && index-- > 0) c = c->next;
    return c;
}

sap_object *sap_menu_bar_pulldown(sap_object *bar, int index)
{
    sap_object *title = sap_menu_bar_title(bar, index);
    return title ? title->child : NULL;
}

/** The width of a menu title's text, with its padding. */
static int title_width(const sap_font *font, const sap_object *title)
{
    return title->text ? sap_label_width(font, title->text) + 16 : 32;
}

sap_rect sap_menu_title_rect(const sap_font *font, sap_object *bar, int index, int width)
{
    /* Two groups (D415): the titles without SAP_OBJ_APP_MENU lay out from the left edge as ever; the
     * flagged ones — a bar's application-name menu — anchor to the right edge, kept at least 8 pixels
     * clear of the left group. */
    int left_end = 4, right_w = 0;

    for(sap_object *c = bar ? bar->child : NULL; c; c = c->next)
    {
        if(c->flags & SAP_OBJ_APP_MENU)
            right_w += title_width(font, c);
        else
            left_end += title_width(font, c);
    }

    int right_x = width - 4 - right_w;

    if(right_x < left_end + 8)
        right_x = left_end + 8;

    int lx = 4, rx = right_x;
    sap_object *c = bar ? bar->child : NULL;
    int i = 0;

    while(c && i < index)
    {
        if(c->flags & SAP_OBJ_APP_MENU)
            rx += title_width(font, c);
        else
            lx += title_width(font, c);

        c = c->next;
        i++;
    }

    if(!c) return (sap_rect){0, 0, 0, 0};

    int x = (c->flags & SAP_OBJ_APP_MENU) ? rx : lx;

    return (sap_rect){x, 0, title_width(font, c), menu_height(font) - 1};
}

int sap_menu_bar_at(const sap_font *font, sap_object *bar, int x, int y, int width)
{
    int n = sap_menu_bar_count(bar);

    for(int i = 0; i < n; i++)
        if(sap_rect_contains(sap_menu_title_rect(font, bar, i, width), x, y)) return i;

    return -1;
}

void sap_menu_bar_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                       sap_object *bar, int width, int open)
{
    int mh = menu_height(font);

    sap_draw_fill(s, (sap_rect){0, 0, width, mh - 1}, theme->paper);
    sap_draw_hline(s, 0, mh - 1, width, theme->text);

    int n = sap_menu_bar_count(bar);

    for(int i = 0; i < n; i++)
    {
        sap_object *title = sap_menu_bar_title(bar, i);
        sap_rect   r     = sap_menu_title_rect(font, bar, i, width);

        if(title->text)
        {
            char   text[128];
            int    underline;
            size_t len = sap_label(title->text, text, sizeof(text), &underline);

            int ty = (mh - font->height) / 2;

            sap_draw_text(s, font, r.x + 4, ty, text, len, theme->text, (sap_colour){0, 0, 0, 0});

            if(underline >= 0)
            {
                int ux = 0, uw = 0;
                sap_font_measure(font, text, (size_t)underline, &ux, NULL);
                sap_font_measure(font, text + underline, 1, &uw, NULL);
                sap_draw_fill(s, (sap_rect){r.x + 4 + ux, ty + sap_font_underline_row(font), uw, 1},
                              theme->mnemonic);
            }
        }

        if(i == open) sap_draw_invert(s, r);
    }
}

/** The rectangle an open pull-down covers, in Sapphire pixels: under its title, as wide as its widest
 *  item, as tall as its items. Empty when the title has no pull-down. */
sap_rect sap_menu_pulldown_rect(const sap_font *font, sap_object *bar, int index, int width)
{
    sap_object *title = sap_menu_bar_title(bar, index);

    if(!title || !title->child) return (sap_rect){0, 0, 0, 0};

    sap_rect    title_r  = sap_menu_title_rect(font, bar, index, width);
    sap_object *pulldown = title->child;

    /* The pull-down box: as wide as its widest item, as tall as its items. */
    int w = 0, h = 4;

    for(sap_object *item = pulldown->child; item; item = item->next)
    {
        int iw = item->text ? sap_label_width(font, item->text) + 24 : 0;
        if(iw > w) w = iw;
        h += menu_item_height(font, item);
    }

    if(w < 64) w = 64;

    int x = title_r.x;
    if(x + w > width) x = width - w;

    return (sap_rect){x, menu_height(font) - 1, w, h};
}

int sap_menu_pulldown_at(const sap_font *font, sap_object *bar, int index, int width, int x, int y)
{
    sap_rect    r        = sap_menu_pulldown_rect(font, bar, index, width);
    sap_object *pulldown = sap_menu_bar_pulldown(bar, index);

    if(!pulldown || x < r.x + 1 || x >= r.x + r.w - 1) return -1;

    int iy = r.y + 2, i = 0;

    for(sap_object *item = pulldown->child; item; item = item->next, i++)
    {
        int ih = menu_item_height(font, item);

        if(y >= iy && y < iy + ih)
            return item->text && !(item->flags & SAP_OBJ_FLAG_SEPARATOR) && !(item->state & SAP_OBJ_STATE_DISABLED)
                       ? i
                       : -1;

        iy += ih;
    }

    return -1;
}

void sap_menu_pulldown_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                            sap_object *bar, int index, int width, int selected)
{
    sap_object *title = sap_menu_bar_title(bar, index);
    if(!title || !title->child) return;

    sap_rect    r        = sap_menu_pulldown_rect(font, bar, index, width);
    sap_object *pulldown = title->child;
    int         x = r.x, y = r.y, w = r.w;

    sap_draw_fill(s, (sap_rect){x, y, w, r.h}, theme->paper);
    sap_draw_frame(s, (sap_rect){x, y, w, r.h}, 1, theme->text);

    int iy = y + 2;
    int i = 0;

    for(sap_object *item = pulldown->child; item; item = item->next, i++)
    {
        int ih = menu_item_height(font, item);

        if(item->flags & SAP_OBJ_FLAG_SEPARATOR)
        {
            sap_draw_dotted_hline(s, x + 1, iy + ih / 2, w - 2, theme->text);
        }
        else if(item->text)
        {
            char   text[256];
            int    underline;
            size_t n = sap_label(item->text, text, sizeof(text), &underline);

            sap_colour fg = (item->state & SAP_OBJ_STATE_DISABLED) ? theme->shadow : theme->text;

            int ty = iy + (ih - font->height) / 2;

            /* A checked item's tick, in the margin left of the text (D468): seven columns by six rows, two
             * pixels thick, its short stroke going down and its long one up. */
            if(item->state & SAP_OBJ_STATE_CHECKED)
            {
                int cy = iy + (ih - SAP_MENU_TICK_H) / 2;

                for(int c = 0; c < SAP_MENU_TICK_W; c++)
                    sap_draw_fill(s, (sap_rect){x + SAP_MENU_TICK_X + c, cy + (c < 3 ? c + 2 : 6 - c), 1, 2}, fg);
            }

            sap_draw_text(s, font, x + 11, ty, text, n, fg, (sap_colour){0, 0, 0, 0});

            if(underline >= 0)
            {
                int ux = 0, uw = 0;
                sap_font_measure(font, text, (size_t)underline, &ux, NULL);
                sap_font_measure(font, text + underline, 1, &uw, NULL);
                sap_draw_fill(s, (sap_rect){x + 11 + ux, ty + sap_font_underline_row(font), uw, 1},
                              theme->mnemonic);
            }

            if(i == selected) sap_draw_invert(s, (sap_rect){x + 1, iy, w - 2, ih});
        }

        iy += ih;
    }
}

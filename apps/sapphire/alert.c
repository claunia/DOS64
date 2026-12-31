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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file alert.c
 * @brief The host's alert layout: word wrap, measurement and the icon (D402).
 *
 * The host's alerts (host_dialog_alert) wrap their text to the screen and size their box to it, so no
 * line runs off the box or the screen, and draw their icon at the left. The layout is pure logic here,
 * with the measurement through a function pointer, so the host unit tests exercise it.
 */

#include <string.h>

#include "alert.h"
#include "alert_draw.h"

int alert_wrap(const char *text, alert_measure_fn measure, void *ctx, int max_width, int max_lines,
               alert_line *lines)
{
    int         count = 0;
    const char *pos   = text;
    int         left  = 0;

    if(!text || !measure || max_width <= 0 || max_lines <= 0 || !lines) return 0;

    while(*pos && count < max_lines)
    {
        /* The segment up to the next explicit newline, its trailing spaces left out. */
        const char *nl  = strchr(pos, '\n');
        const char *end = nl ? nl : pos + strlen(pos);

        while(end > pos && end[-1] == ' ') end--;

        if(measure(ctx, pos, (size_t)(end - pos)) <= max_width)
        {
            /* The whole segment fits on one line (an empty segment is a blank line). */
            lines[count].off  = (size_t)(pos - text);
            lines[count].len  = (size_t)(end - pos);
            lines[count].more = 0;
            count++;
            pos = nl ? nl + 1 : end;
            continue;
        }

        /* The segment is too wide: break it at the last space that fits, hard-breaking a word that
         * alone is too long. */
        const char *start = pos;

        while(start < end && count < max_lines)
        {
            if(measure(ctx, start, (size_t)(end - start)) <= max_width)
            {
                /* The rest of the segment fits: emit it whole. */
                lines[count].off  = (size_t)(start - text);
                lines[count].len  = (size_t)(end - start);
                lines[count].more = 0;
                count++;
                start = end;
                break;
            }

            /* The longest prefix that fits (binary search; the measure grows with the length). */
            size_t lo = 1, hi = (size_t)(end - start), best = 0;

            while(lo <= hi)
            {
                size_t mid = lo + (hi - lo) / 2;

                if(measure(ctx, start, mid) <= max_width)
                {
                    best = mid;
                    lo   = mid + 1;
                }
                else hi = mid - 1;
            }

            if(best == 0) best = 1; /* Not even one character fits: emit one, to make progress. */

            /* Prefer the last space within the fitting prefix, or the one just after it when its words fit whole. */
            size_t brk = best;

            if(start[best] != ' ')
            {
                for(size_t i = best; i > 1; i--)
                    if(start[i - 1] == ' ')
                    {
                        brk = i - 1;
                        break;
                    }
            }

            size_t len = brk;

            while(len > 0 && start[len - 1] == ' ') len--;

            lines[count].off  = (size_t)(start - text);
            lines[count].len  = len;
            lines[count].more = 0;
            count++;

            start += brk;

            while(start < end && *start == ' ') start++;
        }

        if(start < end) left = 1; /* The segment had more lines than the maximum allowed. */

        pos = nl ? nl + 1 : end;

        if(left) break;
    }

    /* Text left over after the last line: mark it, so the host draws "...". */
    if((left || *pos) && count > 0) lines[count - 1].more = 1;

    return count;
}

int alert_longest(const alert_line *lines, int count, const char *text, alert_measure_fn measure, void *ctx)
{
    int widest = 0;

    if(!lines || !text || !measure) return 0;

    for(int i = 0; i < count; i++)
    {
        int w = measure(ctx, text + lines[i].off, lines[i].len);

        if(lines[i].more) w += measure(ctx, "...", 3);

        if(w > widest) widest = w;
    }

    return widest;
}

int alert_measure_font(void *ctx, const char *text, size_t len)
{
    int w = 0;

    sap_font_measure((const sap_font *)ctx, text, len, &w, NULL);

    return w;
}

void alert_draw_icon(sap_surface *s, const sap_font *font, int icon, int x, int y, int size)
{
    const char *glyph = NULL;
    sap_colour  box   = {0, 0, 0, 0};

    switch(icon)
    {
    case ALERT_ICON_NOTE: glyph = "i"; box = SAP_BLUE; break;
    case ALERT_ICON_READ: glyph = "?"; box = SAP_BLUE; break;
    case ALERT_ICON_STOP: glyph = "X"; box = SAP_RED; break;
    default: return;
    }

    if(!s || !font || size <= 0) return;

    sap_draw_fill(s, (sap_rect){x, y, size, size}, box);

    int gw = 0, gh = 0;

    sap_font_measure(font, glyph, 1, &gw, &gh);

    if(gh <= 0) gh = font->height;

    sap_draw_text(s, font, x + (size - gw) / 2, y + (size - gh) / 2, glyph, 1, SAP_WHITE,
                  (sap_colour){0, 0, 0, 0});
}

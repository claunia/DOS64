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
 * @file main.c
 * @brief CPANEL.APP's main window: an icon for each settings category (D409).
 *
 * The host draws the desktop and the window frame; the program draws the category grid on redraw events.
 * A press selects a category and a double-click opens its dialog. The host reports button transitions, so
 * double-clicks are detected here from their time and position, as MAXVIEW does. The arrows and Tab move
 * the selection between the icons and Enter opens the selected category's dialog (D445).
 */

#include "cpanel.h"

#include <dos64.h>

#include <string.h>

#define CP_CELL_W      140
#define CP_CELL_H      78
#define CP_ICON_SIZE   48
#define CP_DOUBLE_MS   400
#define CP_DOUBLE_NEAR 4
#define CP_OPEN_W      (4 * CP_CELL_W + 32)  ///< The window's size as it opens: four icons across and four down.
#define CP_OPEN_H      (4 * CP_CELL_H + 48)

typedef struct
{
    int columns;
    int rows;
    int visible;  ///< The rows the content area shows whole, at least one.
    int x;
    int y;
} cp_grid;

/** The first row shown, when the window is too small for all of them: the vertical scroll bar's place. */
static int top_row;

static const char *icon_data[CP_CATEGORY_COUNT];
static int         icon_size[CP_CATEGORY_COUNT];

static sap_rect content_rect(sap_handle *h, sap_window *win, sap_rect wr)
{
    sap_rect c       = sap_window_content(h, win);
    sap_rect content = {wr.x + c.x, wr.y + c.y, c.w, c.h};
    return content;
}

static cp_grid grid_for(sap_rect content)
{
    cp_grid grid;

    grid.columns = content.w / CP_CELL_W;

    if(grid.columns < 1) grid.columns = 1;

    if(grid.columns > CP_CATEGORY_COUNT) grid.columns = CP_CATEGORY_COUNT;

    grid.rows    = (CP_CATEGORY_COUNT + grid.columns - 1) / grid.columns;
    grid.visible = content.h / CP_CELL_H;

    if(grid.visible < 1) grid.visible = 1;

    /* A window narrower than an icon's cell shows the cell from its left edge. */
    grid.x = content.x + (content.w - grid.columns * CP_CELL_W) / 2;

    if(grid.x < content.x) grid.x = content.x;

    /* The rows are centred when they all fit, and scrolled from the top row when they do not. */
    if(grid.rows <= grid.visible)
        grid.y = content.y + (content.h - grid.rows * CP_CELL_H) / 2;
    else
        grid.y = content.y - top_row * CP_CELL_H;

    return grid;
}

static sap_rect cell_rect(cp_grid grid, int index)
{
    sap_rect cell = {grid.x + (index % grid.columns) * CP_CELL_W, grid.y + (index / grid.columns) * CP_CELL_H,
                     CP_CELL_W, CP_CELL_H};
    return cell;
}

static void load_icons(sap_handle *h)
{
    for(int i = 0; i < CP_CATEGORY_COUNT; i++)
    {
        size_t size = 0;

        if(cpanel_categories[i].icon_res)
        {
            icon_data[i] = sap_resource_data(h, SAP_RESTYPE_DATA, cpanel_categories[i].icon_res, &size);
            icon_size[i] = (int)size;
        }
    }
}

/** Gives the window its vertical scroll bar for the size it has now, keeping the top row within the rows: the bar
 *  shows when the icons' rows do not all fit, as when the window is made smaller than it opens. The bar takes its
 *  room from the content, which may leave fewer icons across, so the grid is worked out again after it. */
static void settle_scroll(sap_handle *h, sap_window *win, sap_rect wr)
{
    for(int pass = 0; pass < 2; pass++)
    {
        cp_grid grid = grid_for(content_rect(h, win, wr));
        int     last = grid.rows > grid.visible ? grid.rows - grid.visible : 0;

        if(top_row > last) top_row = last;
        if(top_row < 0) top_row = 0;

        /* No bar while every row shows: the window opens without one. */
        sap_window_set_vscroll(h, win, last ? (sap_scroll){grid.rows, grid.visible, top_row} : (sap_scroll){0, 0, 0});
    }
}

/** Scrolls so that the row of category @p index is among those shown. */
static void show_category(sap_handle *h, sap_window *win, sap_rect wr, int index)
{
    if(index < 0) return;

    cp_grid grid = grid_for(content_rect(h, win, wr));
    int     row  = index / grid.columns;

    if(row < top_row) top_row = row;
    if(row >= top_row + grid.visible) top_row = row - grid.visible + 1;
}

/** Whether a SAP_EVENT_SCROLLED part belongs to the vertical bar. */
static bool part_vertical(int part)
{
    return part == SAP_PART_UP || part == SAP_PART_DOWN || part == SAP_PART_PAGE_UP || part == SAP_PART_PAGE_DOWN ||
           part == SAP_PART_VSLIDER;
}

/** Draws the window's content in desktop coordinates, clipped to the content area by the host. */
static void draw_content(sap_handle *h, sap_window *win, sap_rect wr, int selected)
{
    sap_surface     *s       = sap_draw_screen(h);
    const sap_theme *theme   = sap_theme_get(h);
    sap_rect         content = content_rect(h, win, wr);

    if(!s || !theme || content.w <= 0 || content.h <= 0) return;

    sap_draw_set_window(h, win);
    sap_draw_fill(h, s, content, theme->paper);

    cp_grid grid = grid_for(content);

    for(int i = 0; i < CP_CATEGORY_COUNT; i++)
    {
        sap_rect cell = cell_rect(grid, i);
        int      ix   = cell.x + (cell.w - CP_ICON_SIZE) / 2;
        int      iy   = cell.y + 4;

        if(icon_data[i] && icon_size[i] > 0)
            sap_draw_svg(h, s, icon_data[i], icon_size[i], ix, iy, CP_ICON_SIZE, CP_ICON_SIZE);
        else
        {
            sap_rect frame = {ix, iy, CP_ICON_SIZE, CP_ICON_SIZE};
            sap_draw_frame(h, s, frame, 1, theme->text);
        }

        const char *label = CP_STR(cpanel_categories[i].name_id);
        int         tw = 0, th = 0;
        sap_draw_text_measure(h, NULL, label, strlen(label), &tw, &th);

        int lx = cell.x + (cell.w - tw) / 2;
        int ly = cell.y + 56;

        if(i == selected)
        {
            sap_rect back = {cell.x + 2, ly - 2, cell.w - 4, th + 4};
            sap_draw_fill(h, s, back, theme->text);
            sap_draw_text(h, s, NULL, lx, ly, label, strlen(label), theme->paper, theme->text);
        }
        else
            sap_draw_text(h, s, NULL, lx, ly, label, strlen(label), theme->text, theme->paper);
    }

    sap_draw_flush(h, content);
    sap_draw_clear_window(h);
}

/** The category whose cell contains the desktop point, or -1 for empty space. */
static int hit_test(sap_handle *h, sap_window *win, sap_rect wr, int x, int y)
{
    cp_grid grid = grid_for(content_rect(h, win, wr));

    for(int i = 0; i < CP_CATEGORY_COUNT; i++)
        if(sap_rect_contains(cell_rect(grid, i), x, y)) return i;

    return -1;
}

/* ----- The menu bar: File/Exit and the application-name menu at the right end (D416). */

enum { CMD_EXIT = 1, CMD_INFO = 2 };

static sap_object menu_root, menu_file_title, menu_file_box, menu_file_exit;
static sap_object menu_app_title, menu_app_box, menu_app_info;

static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev) prev->next = obj;
    else parent->child = obj;

    parent->last = obj;
}

/** Builds the bar's tree once, its texts from the string table. The application-name title carries
 *  SAP_OBJ_APP_MENU, so the host lays it out at the bar's right end, separated from File (D415). */
static void build_menu(sap_handle *h)
{
    sap_rect desktop = sap_desktop_rect(h);

    memset(&menu_root, 0, sizeof(menu_root));
    menu_root.kind = SAP_OBJ_BOX;
    menu_root.w    = desktop.x + desktop.w;
    menu_root.h    = 18;

    memset(&menu_file_title, 0, sizeof(menu_file_title));
    menu_file_title.kind  = SAP_OBJ_BOX;
    menu_file_title.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_file_title.text  = CP_STR(CP_STR_MENU_FILE);
    menu_file_title.w     = 64;
    menu_file_title.h     = 17;
    menu_file_title.child = &menu_file_box;
    menu_file_title.last  = &menu_file_box;

    memset(&menu_file_box, 0, sizeof(menu_file_box));
    menu_file_box.kind = SAP_OBJ_BOX;

    memset(&menu_file_exit, 0, sizeof(menu_file_exit));
    menu_file_exit.kind  = SAP_OBJ_TEXT;
    menu_file_exit.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_file_exit.text  = CP_STR(CP_STR_MENU_EXIT);
    menu_file_exit.value = CMD_EXIT;

    link_child(&menu_file_box, &menu_file_exit, NULL);
    link_child(&menu_root, &menu_file_title, NULL);

    memset(&menu_app_title, 0, sizeof(menu_app_title));
    menu_app_title.kind  = SAP_OBJ_BOX;
    menu_app_title.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_APP_MENU;
    menu_app_title.text  = CP_STR(CP_STR_MENU_APP);
    menu_app_title.w     = 64;
    menu_app_title.h     = 17;
    menu_app_title.child = &menu_app_box;
    menu_app_title.last  = &menu_app_box;

    memset(&menu_app_box, 0, sizeof(menu_app_box));
    menu_app_box.kind = SAP_OBJ_BOX;

    memset(&menu_app_info, 0, sizeof(menu_app_info));
    menu_app_info.kind  = SAP_OBJ_TEXT;
    menu_app_info.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_app_info.text  = CP_STR(CP_STR_MENU_INFO);
    menu_app_info.value = CMD_INFO;

    link_child(&menu_app_box, &menu_app_info, NULL);
    link_child(&menu_root, &menu_app_title, &menu_file_title);
}

/** The .APP's entry point, which sapcrt1.cpp's dos64_sap_start calls with the host's function table. */
int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    cp_strings_load(h);
    load_icons(h);
    build_menu(h);
    sap_menu_bar_set(h, &menu_root);

    sap_rect desktop = sap_desktop_rect(h);

    if(desktop.w <= 0 || desktop.h <= 0) desktop = (sap_rect){0, 0, 640, 480};

    int w   = CP_OPEN_W;
    int hgt = CP_OPEN_H;

    if(w > desktop.w) w = desktop.w;

    if(hgt > desktop.h) hgt = desktop.h;

    sap_rect wr = {desktop.x + (desktop.w - w) / 2, desktop.y + (desktop.h - hgt) / 2, w, hgt};

    sap_window *win = sap_window_create(h, wr, CP_STR(CP_STR_TITLE));

    if(!win)
    {
        sap_exit(h);
        return 1;
    }

    sap_window_show(h, win, true);

    int     selected   = -1;
    bool    running    = true;
    bool    redraw     = true;
    bool    mouse_down = false;
    int64_t last_press = 0;
    int     press_x = 0, press_y = 0, press_index = -1;

    while(running)
    {
        if(redraw)
        {
            settle_scroll(h, win, wr);
            draw_content(h, win, wr, selected);
            redraw = false;
        }

        sap_event e;
        sap_event_wait(h, &e, 100);

        switch(e.kind)
        {
            case SAP_EVENT_MOUSE:
            {
                bool down = (e.buttons & SAP_MOUSE_LEFT) != 0;

                if(e.window == win && down && !mouse_down)
                {
                    int64_t now = dos64_ticks();
                    int     hit = hit_test(h, win, wr, e.x, e.y);
                    bool dbl = hit >= 0 && hit == press_index && last_press > 0 && now - last_press <= CP_DOUBLE_MS &&
                               e.x - press_x <= CP_DOUBLE_NEAR && press_x - e.x <= CP_DOUBLE_NEAR &&
                               e.y - press_y <= CP_DOUBLE_NEAR && press_y - e.y <= CP_DOUBLE_NEAR;

                    if(dbl)
                    {
                        cpanel_run_category(h, &cpanel_categories[hit]);
                        last_press  = -100000;
                        press_index = -1;
                        redraw      = true;
                    }
                    else
                    {
                        selected    = hit;
                        press_index = hit;
                        last_press  = hit >= 0 ? now : 0;
                        press_x     = e.x;
                        press_y     = e.y;
                        redraw      = true;
                    }
                }

                mouse_down = down;
                break;
            }

            case SAP_EVENT_KEY:
            {
                /* Keyboard navigation of the icon grid (D445): the arrows move the selection from icon to
                 * icon, Tab and Shift+Tab cycle through them, Enter opens the selected category's dialog
                 * as a double-click does, and Escape clears the selection. Key events carry no window
                 * (D402): the host routes them to this program while its window is the top one, and to
                 * the open dialog's own loop while one runs. */
                int count   = CP_CATEGORY_COUNT;
                int columns = grid_for(content_rect(h, win, wr)).columns;
                int next    = selected;

                if(e.key == 0x011B)  /* Escape: clear the selection. */
                    next = -1;
                else if(e.key == 0x1C0D || e.key == 0xE00D)  /* Enter: open the selected category. */
                {
                    if(selected >= 0)
                    {
                        cpanel_run_category(h, &cpanel_categories[selected]);
                        redraw = true;
                    }

                    break;
                }
                else if(selected < 0)
                {
                    /* No selection yet: the forward keys select the first icon, the backward ones the
                     * last. */
                    if(e.key == 0x4D00 || e.key == 0x5000 || e.key == 0x0F09) next = 0;
                    else if(e.key == 0x4B00 || e.key == 0x4800 || e.key == 0x0F00) next = count - 1;
                }
                else if(e.key == 0x4D00)  /* Right. */
                    next = selected + 1 < count ? selected + 1 : selected;
                else if(e.key == 0x4B00)  /* Left. */
                    next = selected > 0 ? selected - 1 : selected;
                else if(e.key == 0x5000)  /* Down. */
                    next = selected + columns < count ? selected + columns : selected;
                else if(e.key == 0x4800)  /* Up. */
                    next = selected - columns >= 0 ? selected - columns : selected;
                else if(e.key == 0x0F09)  /* Tab: cycle forwards. */
                    next = (selected + 1) % count;
                else if(e.key == 0x0F00)  /* Shift+Tab: cycle backwards. */
                    next = (selected + count - 1) % count;

                if(next != selected)
                {
                    selected = next;
                    show_category(h, win, wr, selected);
                    redraw = true;
                }

                break;
            }

            case SAP_EVENT_SIZED:
                /* The window takes whatever size it is given (D458): the icons flow into the columns that fit,
                 *  and the scroll bar reaches the rows that do not. */
                if(e.window == win && e.rect.w > 0 && e.rect.h > 0) wr = e.rect;

                redraw = true;
                break;

            case SAP_EVENT_SCROLLED:
                /* The host moved the bar itself and names the part and the new first row. */
                if(e.window == win && part_vertical(e.rect.x))
                {
                    top_row = e.rect.y;
                    redraw  = true;
                }

                break;

            case SAP_EVENT_MOVED:
            case SAP_EVENT_TOPPED:
                if(e.window == win && e.rect.w > 0 && e.rect.h > 0) wr = e.rect;

                redraw = true;
                break;

            case SAP_EVENT_REDRAW:
                redraw = true;
                break;

            case SAP_EVENT_CLOSED:
                if(e.window == win) running = false;
                break;

            case SAP_EVENT_MENU:
                if(e.command == CMD_EXIT)
                    running = false;
                else if(e.command == CMD_INFO)
                    sap_dialog_alert(h, SAP_ICON_NOTE, CP_STR(CP_STR_ABOUT), CP_STR(CP_STR_BTN_OK), 0);
                break;

            default:
                break;
        }
    }

    sap_window_destroy(h, win);
    sap_exit(h);
    return 0;
}
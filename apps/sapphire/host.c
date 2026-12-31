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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file host.c
 * @brief SAPPHIRE's host: owns the screen, the menu bar, the event queue, and carries out the program's calls with
 * the components of lib/sapphire (D343, D402, D404).
 *
 * The host runs each .APP on its own coroutine (D253): it loads the image, fills the sap_host_api table with the
 * functions declared in host.h, and starts a thread at the entry point. Each function here carries one call out
 * with the components of lib/sapphire, on the coroutine that called. The program's object trees are read in its
 * own memory (D403).
 *
 * The host tracks the menu bar and open pull-down menus, runs dialogs modally, and polls the keyboard and mouse
 * through input.c. Events wait in a queue until the program's sap_event_wait() takes them (D404).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "sap_draw.h"
#include "sap_window.h"
#include "sap_control.h"
#include "sap_font.h"
#include "sap_ttf.h"
#include "sap_resource.h"

#include "menu_save.h"
#include "alert.h"
#include "alert_draw.h"
#include "accessories.h"
#include "selector.h"
#include "route.h"
#include "wobble.h"
#include "zorder.h"
#include "bitmap.h"
#include "fonts.h"

#include "host.h"
#include "theme_ini.h"
#include "input.h"
#include "svg.h"

/** A saved rectangle's pixels, for pop-up menus and dialogs. */
struct host_save
{
    uint8_t *pixels;
    int      w, h;
    int      bytes_per_pixel;
    struct host_save *next;
};

/** A font loaded from a resource (D344); the handle is the sap_font's address. */
struct host_rfont
{
    sap_font       font;         /* The handle: a TrueType-kind sap_font wrapping ttf below. */
    sap_ttf_font  *ttf;
    struct host_rfont *next;
};

/** The host's state for one program (D404). */
struct host_program
{
    sap_surface screen;
    void       *screen_pixels;
    int         screen_width, screen_height, screen_pitch;
    sap_pixel_format format;
    sap_theme   theme;
    sap_bitmap_font font;
    uint8_t    *font_data;  /* 256 * 16 bytes, on the heap: the stack is too small for it. */
    sap_ttf_font *ttf_font;  /* The default TrueType font, NULL when unavailable (D269). */
    uint8_t    *ttf_data;    /* The font file's bytes, kept while ttf_font uses them. */
    sap_font    default_font; /* What a NULL font handle means: the TrueType font, or the BIOS bitmap (D269). */
    float       default_font_em; /* The default font's em size in pixels; resource fonts load at it (D344). */

    /* The directory Sapphire's programs and accessories are in, from SAPPHIRE.INI (D343). */
    char        sapphire_dir[512];

    /* The registered menu tree, read in the program's own memory (D403). */
    const sap_object *menu_tree;
    bool              menu_bar_set;

    /* Menu tracking: which menu is open, which item is selected. */
    int          open_menu;
    bool         menu_owed;      ///< Drawn at the program's next wait, after its menu opened (D528).
    bool         menu_announced; ///< Given SAP_EVENT_MENU_OPEN, so it may have synced its items (D528).
    int          menu_selected;
    bool         menu_pressed;
    bool         menu_was_down;
    void        *menu_save;      ///< What the open pull-down covered, to put back when it moves or closes.
    sap_rect     menu_save_rect; ///< The pull-down's rectangle, in Sapphire pixels.

    /* Window drag tracking (D402): moving or sizing a window by its title or size box. */
    sap_window  *drag_window;
    bool         win_was_down;  ///< The left button at the last mouse event window_event saw (D253).
    int          drag_part;       ///< The sap_window_part being dragged.
    int          drag_start_x, drag_start_y;  ///< Where the drag started, in desktop coordinates.
    int          drag_orig_x, drag_orig_y;    ///< The window's original position.
    int          drag_orig_w, drag_orig_h;    ///< The window's original size.
    int          drag_first;      ///< The first line a scroll bar's drag last moved the bar to.
    bool redraw_given;  ///< The last event the program was given asked for a redraw.
    bool redraw_owed;   ///< It may not have drawn what it was asked for yet (D450).

    /* Draw target (D402): when set, drawing is clipped to this window's content area. */
    sap_window  *draw_window;

    /* Inter-program message queue (D402): messages sent to the program's windows, waiting for delivery; those
     * delivered, waiting in its event queue; and the one its last event carries, kept until it waits again. */
    struct host_message
    {
        sap_window *target;
        void       *data;
        int         size;
        struct host_message *next;
    } *messages, *delivered, *message_held;

    /* Timers (D404): the program's active timers, each firing SAP_EVENT_TIMER. */
    struct host_timer
    {
        int      id;
        unsigned interval_ms;
        int64_t  next_fire;  /* dos64_ticks() when it next fires. */
        struct host_timer *next;
    } *timers;

    /* Mouse enter/leave tracking (D404): the window the pointer was last over, and its position. */
    sap_window *mouse_window;
    int         mouse_x, mouse_y;  /* Last pointer position, in desktop coordinates. */

    /* Events for the program: keys, mouse, menu picks, redraws (D404). */
    sap_event_queue *program_events;

    /* The hardware event queue, fed by host_input_poll. */
    sap_event_queue *hw_events;

    /* Scratch buffer a dialog's background is saved into, grown to the dialog's size, on the heap. */
    uint8_t *saved;
    size_t   saved_capacity;

    /* Alert decoration (D402): dialog_draw calls this after the tree, to draw an alert's icon. */
    void (*dialog_decor)(host_program *p, sap_rect origin, void *ctx);
    void *dialog_decor_ctx;

    /* The program's fonts (fonts.h): the cells it uploaded and the font files it had loaded (D463). */
    host_font *fonts;

    /* Save buffers the program created. */
    struct host_save *saves;

    /* The program's loaded image, whose .rsrc and .icon sections the resource handlers read (D344). */
    const void *image_base;

    /* The program's bitmaps (bitmap.h): those the resource handlers decoded (D344), those of one colour it
     * uploaded (D402) and those off the screen it made (D460). */
    host_bitmap *bitmaps;

    /* The bitmap off the screen the drawing call under way draws into (D460), NULL for the screen. The bindings
     * set it around one call, so the host's own drawing, menus and dialogs, never meets it. */
    host_bitmap *target;

    /* Fonts the resource handlers loaded for the program (D344). */
    struct host_rfont *resource_fonts;

    /* The accessories (D417): the .ACC files SAPPHIRE found as it started are items of the program's
     * application-name menu — the bar title carrying SAP_OBJ_APP_MENU — as GEM's desk menu holds the
     * desk accessories. The objects live in the host's memory; one address space (D403) lets the lib's
     * menu walkers read them like the program's own. A bar without an application-name title offers
     * no accessories. */
    sap_object  acc_own_box;      ///< Host-owned pull-down, attached when the app menu title has none.
    sap_object  acc_items[ACCESSORIES_MAX];
    bool        acc_built;        ///< The items are initialized.
    bool        acc_chained;      ///< The items are linked into the application menu now.
    sap_object *acc_title;        ///< The application-menu title the items hang under.
    sap_object *acc_box;          ///< The pull-down box the items are linked into.
    sap_object *acc_box_last;     ///< acc_box's ->last before the items were linked.
    sap_object *acc_prev;         ///< The item the host's first item follows, NULL when it is first.
    sap_object *acc_prev_next;    ///< What acc_prev->next (or acc_box's ->child) was before.
    sap_object *acc_title_child;  ///< acc_title's ->child before acc_own_box was attached.
    sap_object *acc_title_last;   ///< acc_title's ->last before acc_own_box was attached.

    /* The coroutine the program runs on (D253), and its end state, read by the other coroutines. */
    thrd_t           thread;
    int              exit_code;
    volatile bool    finished;
    bool             join_waited;   ///< Another coroutine joins the thread; the reaper leaves it to them.
    host_program    *waiting_for;   ///< The program this one is blocked joining; events route past it (D253).
    host_program    *next;          ///< The registry of the programs running, the eldest first.

    /* Modal dialogs running on this coroutine (D253): while above zero, it captures every event. */
    int              modal_depth;
};

/* ----- Helpers to convert between host.h's primitive types and lib/sapphire's types. */

static sap_colour to_colour(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return (sap_colour){r, g, b, a};
}

static sap_rect to_rect(int x, int y, int w, int h)
{
    return (sap_rect){x, y, w, h};
}

/** Converts a rectangle in Sapphire pixels to display pixels, by the surface's scale (D269). */
static sap_rect to_display_rect(const host_program *p, sap_rect r)
{
    int scale = p->screen.scale > 1 ? p->screen.scale : 1;
    return (sap_rect){r.x * scale, r.y * scale, r.w * scale, r.h * scale};
}

/* The pointer's and the dragged window's side of drawing, defined with the pointer below (D447, D450). */
static sap_surface *canvas(host_program *p);
static void         uncover(host_program *p);
static bool         drag_discards(const host_program *p);

/** Whether the menus drop down as the pointer passes over their titles (D457): one setting for every program's menu
 *  bar, which the desktop sets from its preferences. Until it does, a title is clicked. */
static bool menus_hover;
static void         drag_settle(void);
static void         drag_drop(void);
static void         present(host_program *p, const dos64_rect *area);
static void         menu_repaint_covered(sap_rect flushed);

/* ----- Lifecycle. */

/** The default TrueType font's file name, in the Sapphire directory's FONTS subdirectory (D269, D444). */
#define DEFAULT_FONT_FILE "ATASCIIC.TTF"

/** The subdirectory of the Sapphire directory every font lives in (D444): a font whose path is not
 *  given — a bare file name — is loaded from there. */
#define FONTS_SUBDIR "FONTS"

/** The default TrueType font's em size in pixels (D269): 8, Atascii Basic's native design size —
 *  the size the default render has always used, so MAXVIEW's layout is unchanged. */
#define DEFAULT_FONT_EM 8.0f

/** Loads the default TrueType font from @p dir/FONTS_SUBDIR/DEFAULT_FONT_FILE — a font whose path is
 *  not given is loaded from the Sapphire directory's FONTS subdirectory (D444) — rasterizing glyphs at
 *  a DEFAULT_FONT_EM-pixel em. Returns the font and keeps the file's bytes in @p data_out, which the
 *  caller frees after sap_ttf_free(); returns NULL, with @p data_out NULL, when the file is missing,
 *  unreadable or not a font, and the caller falls back to the BIOS bitmap font. */
static sap_ttf_font *load_default_font(const char *dir, uint8_t **data_out)
{
    char path[512];
    snprintf(path, sizeof(path), "%s\\%s\\%s", dir, FONTS_SUBDIR, DEFAULT_FONT_FILE);

    *data_out = NULL;

    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    if(fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }

    long size = ftell(f);

    if(size <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }

    uint8_t *data = malloc((size_t)size);

    if(!data) { fclose(f); return NULL; }

    if(fread(data, 1, (size_t)size, f) != (size_t)size)
    {
        free(data);
        fclose(f);
        return NULL;
    }

    fclose(f);

    sap_ttf_font *font = sap_ttf_init(data, (size_t)size, DEFAULT_FONT_EM);

    if(!font)
    {
        free(data);
        return NULL;
    }

    *data_out = data;
    return font;
}

/* ----- The system theme (D269). */

/** The programs running now, the eldest first (D253); declared here so the theme's live application (D408)
 *  can reach every one of them. */
static host_program *programs = NULL;

/** The theme the whole of DOS64 uses, and the selector name it was read or set under. */
static sap_theme system_theme;
static char      system_theme_name[32] = "Default";

/* Defined below, with the window manager; the theme's live application (D408) repaints through them. */
static void draw_desktop(host_program *p);
static void draw_region(host_program *p, sap_rect area);
static void active_changed(host_program *p, sap_window *old);
static void draw_bar_strip(host_program *from);
static sap_window *top_window(void);
static sap_rect window_reach(const sap_window *w);
/** The window being dragged by its title, drawn half translucent and wobbling over everything (D450). Its picture is
 *  kept in memory, as is the screen without it, so a movement asks no program for anything and shows no step of the
 *  drawing. The coordinates are the display's pixels. */
static struct
{
    host_program *p;         ///< The window's program, which runs the drag; NULL when nothing is dragged.
    sap_window   *w;
    sap_surface  *shot;      ///< The window's picture, its frame included.
    uint8_t      *under;     ///< The screen without the picture, row after row with no padding.
    uint8_t      *line;      ///< A row being composed.
    int          *rows;      ///< Which row of the picture each row from the window's top shows, -1 for none.
    int           row_count;
    bool          laid;      ///< The picture is on the screen.
    bool          held;      ///< The button is down; when it is not, the window is settling.
    bool          missed;    ///< The window's content has to be asked for when it settles.
    sap_rect      foot;      ///< What the picture covers on the screen.
    sap_rect      stale;     ///< Where the screen was drawn on since it was read into under.
    wobble        across, down;
    int64_t       stepped;   ///< When the wobble's last frame was.
} drag_image;

static void forget_min_icon(sap_window *w);
static void draw_window(host_program *p, sap_window *w, bool active);

void host_theme_load(void)
{
    theme_ini_load(SAPPHIRE_INI, &system_theme, system_theme_name, sizeof(system_theme_name));
}

const void *host_theme_get(void)
{
    return &system_theme;
}

const char *host_theme_name(void)
{
    return system_theme_name;
}

bool host_theme_set(host_program *p, const void *theme, const char *name)
{
    const sap_theme *t = theme;

    if(!t) return false;

    system_theme = *t;
    snprintf(system_theme_name, sizeof(system_theme_name), "%s", name && *name ? name : "Custom");

    /* Applies live to every program (D408), as the bindings promise: each program's copy, which the host
     *  draws its windows, menus and dialogs with, and a repaint of the whole desktop, which asks every
     *  program to redraw its own content with the new colours. Programs also read the theme through
     *  sap_theme_get()'s live pointer into system_theme (D403). */
    for(host_program *q = programs; q; q = q->next)
        q->theme = *t;

    bool saved = theme_ini_save(SAPPHIRE_INI, t, system_theme_name);

    if(p) draw_desktop(p);

    return saved;
}

int host_theme_preset_count(void)
{
    return sap_theme_preset_count();
}

const char *host_theme_preset_name(int index)
{
    return sap_theme_preset_name(index);
}

bool host_theme_preset(int index, void *theme)
{
    return sap_theme_preset(index, (sap_theme *)theme);
}

host_program *host_program_new(void *screen_pixels, int width, int height, int pitch, int format,
                               uint8_t red_shift, uint8_t green_shift, uint8_t blue_shift,
                               const char *sapphire_dir, int scale, const void *image_base)
{
    host_program *p = calloc(1, sizeof(host_program));

    if(!p) return NULL;

    p->image_base = image_base;

    p->font_data      = malloc(256 * 16);
    p->saved          = malloc(512 * 512 * 4);
    p->saved_capacity = 512 * 512 * 4;

    if(!p->font_data || !p->saved)
    {
        free(p->font_data);
        free(p->saved);
        free(p);
        return NULL;
    }

    p->screen_pixels  = screen_pixels;
    p->screen_width   = width;
    p->screen_height  = height;
    p->screen_pitch   = pitch;
    p->format         = format == 0 ? SAP_PIXEL_RGBA : SAP_PIXEL_INDEXED;
    p->open_menu      = -1;
    p->menu_selected  = -1;

    snprintf(p->sapphire_dir, sizeof(p->sapphire_dir), "%s", sapphire_dir ? sapphire_dir : "C:\\DOS64\\SAPPHIRE");

    sap_surface_init(&p->screen, screen_pixels, pitch, width, height, p->format);
    p->screen.red_shift   = red_shift;
    p->screen.green_shift = green_shift;
    p->screen.blue_shift  = blue_shift;
    p->screen.scale       = scale > 1 ? scale : 1;

    /* The system theme, re-read from SAPPHIRE.INI on every program start, so a change CONFIGURE made to the
     *  file applies to this program (D269). */
    host_theme_load();
    p->theme = system_theme;
    dos64_video_get_font(16, p->font_data);
    p->font = (sap_bitmap_font){16, p->font_data};

    /* The resources' language follows COUNTRY= (D344): the readers choose the copy that matches it. Set on every
     *  program start, which is idempotent. */
    dos64_country_info country_info;
    int64_t country = dos64_get_country(0, 0, &country_info);

    if(country > 0)
        sap_resource_set_language(sap_resource_country_langid((uint16_t)country));

    /* The default TrueType font, read from the Sapphire directory's FONTS subdirectory at run time,
     * never built into the host (D269, D444). Falls back to the BIOS bitmap font above when the file
     * is missing or not a font. */
    p->ttf_font = load_default_font(p->sapphire_dir, &p->ttf_data);

    p->default_font_em = DEFAULT_FONT_EM;

    if(p->ttf_font)
        p->default_font = (sap_font){SAP_FONT_TRUETYPE, sap_ttf_line_height(p->ttf_font), NULL, p->ttf_font};
    else
        p->default_font = (sap_font){SAP_FONT_BITMAP, p->font.height, &p->font, NULL};

    /* The desktop's rectangle is set once at start-up, below the menu bar strip (D402); every program
     *  start must not move it. */

    p->program_events = sap_event_queue_new();
    p->hw_events      = sap_event_queue_new();

    if(!p->program_events || !p->hw_events)
    {
        if(p->program_events) sap_event_queue_free(p->program_events);
        if(p->hw_events) sap_event_queue_free(p->hw_events);
        if(p->ttf_font) sap_ttf_free(p->ttf_font);
        free(p->ttf_data);
        free(p->font_data);
        free(p->saved);
        free(p);
        return NULL;
    }

    return p;
}

/** Frees the messages of the list at @p list, and empties it. */
static void messages_free(struct host_message **list)
{
    while(*list)
    {
        struct host_message *dead = *list;
        *list                     = dead->next;
        free(dead->data);
        free(dead);
    }
}

void host_program_free(host_program *p)
{
    if(!p) return;

    if(p->program_events) sap_event_queue_free(p->program_events);
    if(p->hw_events) sap_event_queue_free(p->hw_events);

    if(p->ttf_font) sap_ttf_free(p->ttf_font);
    free(p->ttf_data);

    while(p->fonts)
    {
        host_font *dead = p->fonts;
        p->fonts = dead->next;
        host_font_destroy(dead);
    }

    while(p->saves)
    {
        struct host_save *dead = p->saves;
        p->saves = dead->next;
        free(dead->pixels);
        free(dead);
    }

    while(p->bitmaps)
    {
        host_bitmap *dead = p->bitmaps;
        p->bitmaps = dead->next;
        host_bitmap_free(dead);
    }

    p->target = NULL;

    while(p->resource_fonts)
    {
        struct host_rfont *dead = p->resource_fonts;
        p->resource_fonts = dead->next;
        sap_ttf_free(dead->ttf);
        free(dead);
    }

    messages_free(&p->messages);
    messages_free(&p->delivered);
    messages_free(&p->message_held);

    while(p->timers)
    {
        struct host_timer *dead = p->timers;
        p->timers = dead->next;
        free(dead);
    }

    free(p->font_data);
    free(p->saved);
    free(p);
}

/* ----- Running programs (D253): each a coroutine, reaped when it ends. */

/** The first program started and its exit code, read when it is reaped. */
static host_program *first_program = NULL;
static int           first_exit_code = 0;

/** The program the mouse's button went down in, until it comes up: the mouse is its own meanwhile, wherever it goes. */
static host_program *mouse_held;

static void pointer_owner_gone(host_program *p);  /* Defined with the pointer itself, below. */

void host_program_finished(host_program *p, int exit_code)
{
    p->exit_code = exit_code;
    p->finished  = true;

    if(mouse_held == p) mouse_held = NULL;

    pointer_owner_gone(p);
}

host_program *app_start(const char *path, const char *sapphire_dir, int scale, const host_display *display)
{
    void *entry = NULL;
    void *base  = dos64_load_module(path, &entry);

    if(DOS64_FAILED(base) || !entry) return NULL;

    host_program *p = host_program_new(display->pixels, display->width, display->height, display->pitch,
                                       display->format, display->red_shift, display->green_shift,
                                       display->blue_shift, sapphire_dir, scale, base);

    if(!p)
    {
        dos64_unload_module(base);
        return NULL;
    }

    if(host_api_start(p, entry, &p->thread) != 0)
    {
        host_program_free(p);
        dos64_unload_module(base);
        return NULL;
    }

    /* Registers, the eldest first. The new coroutine runs from its next turn, once this one yields (D253). */
    host_program **link = &programs;

    while(*link) link = &(*link)->next;

    *link = p;

    if(!first_program) first_program = p;

    return p;
}

/** Cleans up one ended program: unregisters it, asks the rest to redraw what it covered (D402), frees it and
 *  unloads its image. Its thread must be joined already. */
static void app_reap_one(host_program *p)
{
    host_program **link = &programs;

    while(*link && *link != p) link = &(*link)->next;

    if(*link) *link = p->next;

    if(p == first_program)
    {
        first_exit_code = p->exit_code;
        first_program   = NULL;
    }

    const void *base = p->image_base;

    /* Forgets the windows the ended program tracked; they are destroyed next (D253). */
    p->mouse_window = NULL;
    p->drag_window = NULL;
    p->draw_window = NULL;

    if(drag_image.p == p) drag_drop();

    /* Closes the ended program's windows, and repaints what they covered (D253, D449). */
    sap_rect    gone[16];
    int         gone_count = 0;
    sap_window *active     = top_window();

    if(active && sap_window_owner(active) == p) active = NULL;

    for(sap_window *w = sap_window_first(); w; )
    {
        sap_window *next = sap_window_next(w);

        if(sap_window_owner(w) == p)
        {
            forget_min_icon(w);  /* Its icon goes with it (D407). */

            /* More than there is room for go in the last one's rectangle. */
            if(sap_window_is_visible(w))
            {
                if(gone_count < 16)
                    gone[gone_count++] = window_reach(w);
                else
                    gone[15] = sap_rect_union(gone[15], window_reach(w));
            }

            sap_window_destroy(w);
        }

        w = next;
    }

    if(programs)
    {
        for(int i = 0; i < gone_count; i++) draw_region(p, gone[i]);

        active_changed(p, active);
        draw_bar_strip(p);
    }

    host_program_free(p);
    dos64_unload_module((void *)base);
}

void app_reap(void)
{
    host_program *p = programs;

    while(p)
    {
        host_program *next = p->next;

        if(p->finished && !p->join_waited)
        {
            thrd_join(p->thread, NULL);
            app_reap_one(p);
        }

        p = next;
    }
}

int app_wait_all(void)
{
    const struct timespec pause = {0, 1000000};  /* 1 ms, letting the other coroutines run (D253). */

    while(programs)
    {
        app_reap();

        if(programs) thrd_sleep(&pause, NULL);
    }

    return first_exit_code;
}

/* ----- Input routing (D253): every event goes to the program it is for. */

static void draw_menu(host_program *p);

/** The pointer's last position, in Sapphire pixels, whatever coroutine saw it (D253). */
static int host_mouse_x, host_mouse_y;

/** The top window as the user sees it (D407): the first in the z-order that is visible and not iconified, so a
 *  hidden or minimized window keeps neither the keys, nor the menu bar, nor the active title. */
static sap_window *top_window(void)
{
    for(sap_window *w = sap_window_first(); w; w = sap_window_next(w))
        if(sap_window_is_visible(w) && !sap_window_is_iconified(w))
            return w;

    return NULL;
}

/** The program whose menu bar shows (D253): the newest modal dialog that has a bar, else the top window's
 *  owner when it has one, else the eldest program that has one. A dialog without a bar leaves the bar alone. */
static host_program *front_bar_program(void)
{
    host_program *front = NULL;

    for(host_program *p = programs; p; p = p->next)
        if(p->modal_depth > 0 && p->menu_bar_set) front = p;

    if(front) return front;

    sap_window *top = top_window();

    if(top && sap_window_owner(top))
    {
        host_program *owner = (host_program *)sap_window_owner(top);

        if(owner->menu_bar_set) return owner;
    }

    for(host_program *p = programs; p; p = p->next)
        if(p->menu_bar_set) return p;

    return NULL;
}

/** The program an event is for (D253): a modal dialog captures everything; an active drag or open menu keeps
 *  its program; a key goes to the top window's program, the mouse to the window under the pointer's, the menu
 *  bar strip to the bar's program, and the desktop to the eldest program. @p x and @p y are display pixels.
 *  The priority order is route_rule_for()'s, tested in the host unit tests. */
/** The desktop's program: the eldest one not blocked waiting for another, so an event reaches the
 *  accessory a joined program waits for rather than the blocked one, which cannot process events (D253). */
static host_program *route_desktop_program(void)
{
    bool waiting[32];
    int  count = 0;

    for(host_program *q = programs; q && count < 32; q = q->next)
        waiting[count++] = q->waiting_for != NULL;

    int pick = route_desktop_pick(waiting, count);

    if(pick < 0) pick = 0;

    host_program *target = programs;

    for(int i = 0; i < pick && target; i++) target = target->next;

    return target;
}

static host_program *route_target(host_program *from, int kind, int x, int y)
{
    host_program *modal = NULL, *capture = NULL;

    for(host_program *p = programs; p; p = p->next)
    {
        if(p->modal_depth > 0) modal = p;  /* the newest modal dialog */
        /* The newest capture: an active drag or open menu. A program blocked waiting for another cannot
         * process events, so its capture does not hold (D253). */
        if((p->drag_window || p->open_menu >= 0) && !p->waiting_for) capture = p;
    }

    if(!capture && kind != SAP_EVENT_KEY && mouse_held && !mouse_held->waiting_for) capture = mouse_held;

    int scale = from->screen.scale > 1 ? from->screen.scale : 1;
    int sx = x / scale, sy = y / scale;

    bool in_bar = kind != SAP_EVENT_KEY && sy < 18;  /* the menu bar strip, as draw_menu presents */

    host_program *bar = in_bar ? front_bar_program() : NULL;
    sap_window   *top = kind == SAP_EVENT_KEY ? top_window() : NULL;
    sap_window   *w   = (kind != SAP_EVENT_KEY && !in_bar) ? sap_window_at(sx, sy) : NULL;

    /* A blocked program cannot process events: the bar it shows and its windows do not capture either. */
    if(bar && bar->waiting_for) bar = NULL;

    host_program *top_owner = top ? (host_program *)sap_window_owner(top) : NULL;
    host_program *win_owner = w ? (host_program *)sap_window_owner(w) : NULL;

    if(top_owner && top_owner->waiting_for) top_owner = NULL;
    if(win_owner && win_owner->waiting_for) win_owner = NULL;

    switch(route_rule_for(kind == SAP_EVENT_KEY ? 0 : 1, modal != NULL, capture != NULL, in_bar, bar != NULL,
                          top_owner != NULL, win_owner != NULL))
    {
        case ROUTE_BY_MODAL:   return modal;
        case ROUTE_BY_CAPTURE: return capture;
        case ROUTE_BY_TOP:     return top_owner;
        case ROUTE_BY_BAR:     return bar;
        case ROUTE_BY_WINDOW:  return win_owner;
        default:               return route_desktop_program();
    }
}

/** Repaints the menu bar strip: the desktop's pattern, then the front bar program's bar (D253). The strip
 *  is the host's territory; the programs draw below it, so a desktop repaint must put the bar back. */
static void draw_bar_strip(host_program *from)
{
    host_program *front = front_bar_program();
    int scale = from->screen.scale > 1 ? from->screen.scale : 1;
    int sap_w = from->screen_width / scale;

    /* The bar strip is 18 Sapphire pixels high, as draw_menu presents. */
    sap_draw_pattern_fill(canvas(from), (sap_rect){0, 0, sap_w, 18}, &from->theme.desktop_pattern,
                          from->theme.desktop_fg, from->theme.desktop_bg);

    if(front) draw_menu(front);

    dos64_rect area = {0, 0, (uint16_t)(18 * scale - 1), (uint16_t)(from->screen_width - 1)};
    present(from, &area);
}

/** Repaints the menu bar strip when the bar's program changes (D253). */
static void note_front(host_program *from)
{
    static host_program *last_front = NULL;
    host_program        *front      = front_bar_program();

    if(front == last_front) return;

    last_front = front;

    draw_bar_strip(from);
}

/** Remembers the pointer's position, in Sapphire pixels (D253). */
static void note_mouse(host_program *from, int x, int y)
{
    int scale = from->screen.scale > 1 ? from->screen.scale : 1;

    host_mouse_x = x / scale;
    host_mouse_y = y / scale;
}

void host_route_key(host_program *from, uint16_t key, uint8_t modifiers)
{
    host_program *target = route_target(from, SAP_EVENT_KEY, 0, 0);

    if(target) sap_event_queue_key(target->hw_events, key, modifiers, 0, 0);

    note_front(from);
}

void host_route_press(host_program *from, int x, int y, uint8_t buttons, uint8_t modifiers, int64_t ticks)
{
    note_mouse(from, x, y);

    host_program *target = route_target(from, SAP_EVENT_MOUSE, x, y);

    if(target) sap_event_queue_press(target->hw_events, x, y, buttons, modifiers, ticks);

    if(!mouse_held) mouse_held = target;

    note_front(from);
}

void host_route_release(host_program *from, int x, int y, uint8_t buttons, uint8_t modifiers)
{
    note_mouse(from, x, y);

    host_program *target = route_target(from, SAP_EVENT_MOUSE, x, y);

    if(target) sap_event_queue_release(target->hw_events, x, y, buttons, modifiers);

    if(!buttons) mouse_held = NULL;

    note_front(from);
}

void host_route_move(host_program *from, int x, int y, uint8_t buttons, uint8_t modifiers)
{
    note_mouse(from, x, y);

    host_program *target = route_target(from, SAP_EVENT_MOUSE, x, y);

    if(target) sap_event_queue_move(target->hw_events, x, y, buttons, modifiers);

    note_front(from);
}

bool host_input_waiting(host_program *p)
{
    return !sap_event_queue_empty(p->hw_events);
}

/* ----- Screen. */

void *host_draw_screen(host_program *p)
{
    /* The screen surface stays in the host; the program sees an opaque handle (D402). */
    return &p->screen;
}

/* ----- Drawing. */

void host_draw_clip(host_program *p, int x, int y, int w, int h)
{
    if(p->target)
    {
        sap_surface_clip(p->target->surface, to_rect(x, y, w, h));
        return;
    }

    sap_surface_clip(&p->screen, drag_discards(p) ? (sap_rect){0, 0, 0, 0} : to_rect(x, y, w, h));
}

void host_draw_unclip(host_program *p)
{
    if(p->target)
    {
        sap_surface_unclip(p->target->surface);
        return;
    }

    if(!drag_discards(p)) sap_surface_unclip(&p->screen);
}

void host_draw_pixel(host_program *p, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_pixel(canvas(p), x, y, to_colour(r, g, b, a));
}

void host_draw_fill(host_program *p, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_fill(canvas(p), to_rect(x, y, w, h), to_colour(r, g, b, a));
}

void host_draw_hline(host_program *p, int x, int y, int w, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_hline(canvas(p), x, y, w, to_colour(r, g, b, a));
}

void host_draw_vline(host_program *p, int x, int y, int height, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_vline(canvas(p), x, y, height, to_colour(r, g, b, a));
}

void host_draw_frame(host_program *p, int x, int y, int w, int h, int thickness, uint8_t r, uint8_t g, uint8_t b,
                     uint8_t a)
{
    sap_draw_frame(canvas(p), to_rect(x, y, w, h), thickness, to_colour(r, g, b, a));
}

void host_draw_line(host_program *p, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_line(canvas(p), x0, y0, x1, y1, to_colour(r, g, b, a));
}

void host_draw_line_styled(host_program *p, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a,
                           int style, int width)
{
    /* A style the library does not know is a solid line; a width is 1 to HOST_LINE_WIDTH_MAX. */
    if(style < SAP_LINE_SOLID || style > SAP_LINE_DASHDOT) style = SAP_LINE_SOLID;
    if(width > HOST_LINE_WIDTH_MAX) width = HOST_LINE_WIDTH_MAX;

    sap_draw_line_styled(canvas(p), x0, y0, x1, y1, to_colour(r, g, b, a), (sap_line_style)style, width);
}

void host_draw_round_box(host_program *p, int x, int y, int w, int h, int radius, uint8_t r, uint8_t g, uint8_t b,
                         uint8_t a)
{
    sap_draw_round_box(canvas(p), to_rect(x, y, w, h), radius, to_colour(r, g, b, a));
}

void host_draw_disc(host_program *p, int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_disc(canvas(p), cx, cy, radius, to_colour(r, g, b, a));
}

void host_draw_circle(host_program *p, int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_circle(canvas(p), cx, cy, radius, to_colour(r, g, b, a));
}

void host_draw_ellipse(host_program *p, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_ellipse(canvas(p), to_rect(x, y, w, h), to_colour(r, g, b, a));
}

void host_draw_polygon(host_program *p, const int *points, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_polygon(canvas(p), (const sap_point *)points, count, to_colour(r, g, b, a));
}

void host_draw_polyline(host_program *p, const int *points, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_polyline(canvas(p), (const sap_point *)points, count, to_colour(r, g, b, a));
}

void host_draw_invert(host_program *p, int x, int y, int w, int h)
{
    sap_draw_invert(canvas(p), to_rect(x, y, w, h));
}

/** The most windows over the one drawn in that a flush looks at: MAXVIEW's 32, and as many programs'. */
#define FLUSH_WINDOWS 64

void host_draw_flush(host_program *p, int x, int y, int w, int h)
{
    /* A program draws clipped to its own window's content area, which the windows above it in the
     * z-order cover. What they covered is drawn back here, so the z-order holds whatever order the
     * coroutines draw in: the hit windows' frames at once, their content on a redraw to their owners
     * (D253). A program drawing to the whole screen, with no draw window, takes the screen over. */
    if(drag_discards(p)) return;

    if(p->draw_window && w > 0 && h > 0)
    {
        zorder_window windows[FLUSH_WINDOWS];
        sap_window   *ptrs[FLUSH_WINDOWS];
        int           count = 0;
        bool          found = false;

        for(sap_window *q = sap_window_first(); q && count < FLUSH_WINDOWS; q = sap_window_next(q))
        {
            if(q == p->draw_window)
            {
                found = true;
                break;
            }

            sap_rect qr = sap_window_rect(q);
            sap_rect c  = sap_window_content(q);

            ptrs[count]           = q;
            windows[count].rect    = window_reach(q);
            windows[count].content = (sap_rect){qr.x + c.x, qr.y + c.y, c.w, c.h};
            windows[count].visible = sap_window_is_visible(q) && q != drag_image.w;
            windows[count].owned   = sap_window_owner(q) != NULL;
            count++;
        }

        if(found && count > 0)
        {
            int  hits[FLUSH_WINDOWS];
            bool content_hit[FLUSH_WINDOWS];
            sap_rect flushed = {x, y, w, h};
            int n = zorder_cascade(windows, count, count, flushed, hits, content_hit, FLUSH_WINDOWS);

            /* The active window is the top one as the user sees it (D407). */
            sap_window *active = top_window();

            if(n > 0)
            {
                sap_rect saved = p->screen.clip;

                /* The lowest first, and only where the program drew: a frame drawn whole would cover the windows
                 * over it elsewhere. */
                sap_surface_clip(&p->screen, flushed);

                for(int i = n - 1; i >= 0; i--)
                {
                    sap_window *q = ptrs[hits[i]];

                    draw_window(p, q, q == active);

                    if(content_hit[i])
                    {
                        host_program *owner = (host_program *)sap_window_owner(q);
                        sap_rect      chit  = sap_rect_intersect(flushed, windows[hits[i]].content);

                        /* The owner redraws what this program's surface cannot show. When the owner is
                         * this program itself, its surface already carries its own windows' content,
                         * drawn in z-order, and asking it to redraw would answer this very flush (D253).
                         * The redraw names the damaged window, so the owner redraws only it: its flush
                         * then draws with that window as the draw window and can only damage windows
                         * above it, so repairs climb the z-order and end at the top instead of two
                         * programs' overlapping windows answering each other forever (D446). */
                        if(owner && owner != p) sap_event_queue_redraw(owner->program_events, chit, q);
                    }
                }

                p->screen.clip = saved;
            }
        }
    }

    /* What the flush put over an open pull-down is drawn again under it (D527). */
    menu_repaint_covered((sap_rect){x, y, w, h});

    /* The rectangle is in Sapphire pixels; the display's is the display pixels (D269). */
    int scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int dx = x * scale, dy = y * scale, dw = w * scale, dh = h * scale;

    if(dx < 0) { dw += dx; dx = 0; }
    if(dy < 0) { dh += dy; dy = 0; }
    if(dx + dw > p->screen_width)  dw = p->screen_width - dx;
    if(dy + dh > p->screen_height) dh = p->screen_height - dy;
    if(dw <= 0 || dh <= 0) return;

    dos64_rect area = {(uint16_t)dy, (uint16_t)dx, (uint16_t)(dy + dh - 1), (uint16_t)(dx + dw - 1)};
    present(p, &area);
}

void host_draw_get_pixel(host_program *p, int x, int y, uint8_t *r, uint8_t *g, uint8_t *b, uint8_t *a)
{
    *r = *g = *b = 0;
    *a = 0xFF;

    if(p->target)
    {
        sap_colour c = host_surface_pixel(p->target->surface, x, y);

        *r = c.r; *g = c.g; *b = c.b; *a = c.a;
        return;
    }

    /* The coordinates are in Sapphire pixels; reads the top-left display pixel of the block (D269). */
    int scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int dx = x * scale, dy = y * scale;

    if(dx < 0 || dx >= p->screen_width || dy < 0 || dy >= p->screen_height) return;

    uncover(p);

    uint8_t *row = (uint8_t *)p->screen_pixels + dy * p->screen_pitch;

    if(p->format == SAP_PIXEL_RGBA)
    {
        uint32_t *px = (uint32_t *)(row + dx * 4);
        *r = (*px >> p->screen.red_shift) & 0xFF;
        *g = (*px >> p->screen.green_shift) & 0xFF;
        *b = (*px >> p->screen.blue_shift) & 0xFF;
        *a = (*px >> 24) & 0xFF;
    }
    else
    {
        uint8_t idx = row[dx];
        if(p->screen.palette)
        {
            sap_colour c = p->screen.palette[idx];
            *r = c.r; *g = c.g; *b = c.b; *a = c.a;
        }
    }
}

void host_draw_pattern_fill(host_program *p, int x, int y, int w, int h, const uint8_t *pattern, uint8_t fr,
                            uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba)
{
    sap_pattern pat;
    memcpy(pat.rows, pattern, 8);
    sap_draw_pattern_fill(canvas(p), to_rect(x, y, w, h), &pat, to_colour(fr, fg, fb, fa), to_colour(br, bg, bb, ba));
}

void host_draw_pattern_fill_over(host_program *p, int x, int y, int w, int h, const uint8_t *pattern, uint8_t fr,
                                 uint8_t fg, uint8_t fb, uint8_t fa)
{
    sap_pattern pat;
    memcpy(pat.rows, pattern, 8);
    sap_draw_pattern_fill_over(canvas(p), to_rect(x, y, w, h), &pat, to_colour(fr, fg, fb, fa));
}

void host_draw_dotted_hline(host_program *p, int x, int y, int w, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    sap_draw_dotted_hline(canvas(p), x, y, w, to_colour(r, g, b, a));
}

/* ----- SVG rendering (D344). */

int host_draw_svg(host_program *p, const char *svg_data, int svg_size, int x, int y, int width, int height)
{
    if(!p || !svg_data || svg_size <= 0) return -1;

    return sap_svg_draw(canvas(p), svg_data, (size_t)svg_size, x, y, width, height) ? 0 : -1;
}

int host_draw_png(host_program *p, const unsigned char *png_data, int png_size, int x, int y, int width, int height)
{
    if(!p || !png_data || png_size <= 0) return -1;

    return sap_png_draw(canvas(p), png_data, (size_t)png_size, x, y, width, height) ? 0 : -1;
}

/* ----- Text. */

/** Finds a font of the program by its handle: one it uploaded or had loaded from a file (D463), or one of its
 *  resources (D344). The default font for NULL and for a handle that is none of the program's. */
static const sap_font *find_font(host_program *p, void *font)
{
    if(!font) return &p->default_font;

    for(host_font *f = p->fonts; f; f = f->next)
        if(&f->font == font) return &f->font;

    for(struct host_rfont *f = p->resource_fonts; f; f = f->next)
        if(&f->font == font) return &f->font;

    return &p->default_font;
}

int host_draw_text(host_program *p, void *font, int x, int y, const char *text, size_t length, uint8_t fr, uint8_t fg,
                   uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba)
{
    return sap_draw_text(canvas(p), find_font(p, font), x, y, text, length, to_colour(fr, fg, fb, fa),
                         to_colour(br, bg, bb, ba));
}

void host_draw_text_measure(host_program *p, void *font, const char *text, size_t length, int *w, int *height)
{
    sap_font_measure(find_font(p, font), text, length, w, height);
}

int host_draw_text_ex(host_program *p, void *font, int x, int y, const char *text, size_t length, uint8_t fr,
                      uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba,
                      const void *attr)
{
    /* The program's sap_text_attr, read in its memory (D403); it mirrors the host's own field for field. */
    return sap_draw_text_ex(canvas(p), find_font(p, font), x, y, text, length, to_colour(fr, fg, fb, fa),
                            to_colour(br, bg, bb, ba), (const sap_text_attr *)attr);
}

void host_draw_text_measure_ex(host_program *p, void *font, const char *text, size_t length, int *w, int *height,
                               const void *attr)
{
    sap_font_measure_ex(find_font(p, font), text, length, w, height, (const sap_text_attr *)attr);
}

/* ----- Bitmaps (bitmap.h). */

/** The program's bitmap of the handle @p b, NULL when it has none such: a handle is only ever compared. */
static host_bitmap *find_bitmap(host_program *p, const void *b)
{
    if(!p || !b) return NULL;

    for(host_bitmap *bm = p->bitmaps; bm; bm = bm->next)
        if(bm == b) return bm;

    return NULL;
}

/** Puts @p bm in the program's list and returns its handle; NULL for NULL. */
static void *keep_bitmap(host_program *p, host_bitmap *bm)
{
    if(!bm) return NULL;

    bm->next   = p->bitmaps;
    p->bitmaps = bm;

    return bm;
}

/** The program's bitmap off the screen whose surface is the handle @p surface; NULL for the screen's, for NULL
 *  and for a handle that is no surface of the program, which mean the screen as every surface did (D460). */
static host_bitmap *find_surface(host_program *p, const void *surface)
{
    if(!p || !surface || surface == &p->screen) return NULL;

    for(host_bitmap *bm = p->bitmaps; bm; bm = bm->next)
        if(bm->surface && bm->surface == surface) return bm;

    return NULL;
}

void *host_draw_bitmap_new(host_program *p, int w, int height)
{
    if(!p) return NULL;

    return keep_bitmap(p, host_bitmap_offscreen(w, height, &p->screen));
}

void host_draw_bitmap_free(host_program *p, void *b)
{
    if(!p || !b) return;

    for(host_bitmap **link = &p->bitmaps; *link; link = &(*link)->next)
        if(*link == b)
        {
            host_bitmap *dead = *link;

            *link = dead->next;

            if(p->target == dead) p->target = NULL;

            host_bitmap_free(dead);
            return;
        }
}

void *host_draw_bitmap_surface(host_program *p, void *b)
{
    host_bitmap *bm = find_bitmap(p, b);

    return bm ? bm->surface : NULL;
}

void host_draw_target(host_program *p, void *surface)
{
    if(p) p->target = find_surface(p, surface);
}

void host_draw_copy(host_program *p, int x, int y, int rx, int ry, int rw, int rh)
{
    host_draw_copy_between(p, NULL, x, y, NULL, rx, ry, rw, rh);
}

void host_draw_copy_between(host_program *p, void *to, int x, int y, void *from, int rx, int ry, int rw, int rh)
{
    if(!p) return;

    host_bitmap *to_bitmap = find_surface(p, to), *from_bitmap = find_surface(p, from);

    /* The screen is read and written with nothing of the host's over it (D447); a bitmap has nothing over it. */
    if(!to_bitmap || !from_bitmap) uncover(p);

    host_surface_copy(to_bitmap ? to_bitmap->surface : &p->screen, x, y,
                      from_bitmap ? from_bitmap->surface : &p->screen, to_rect(rx, ry, rw, rh));
}

void *host_draw_bitmap_upload(host_program *p, int width, int height, const uint8_t *mask, const uint8_t *image)
{
    if(!p) return NULL;

    return keep_bitmap(p, host_bitmap_mono(width, height, mask, image));
}

void host_draw_bitmap_draw(host_program *p, void *b, int x, int y, uint8_t fr, uint8_t fg, uint8_t fb, uint8_t fa,
                           uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba)
{
    host_bitmap *bm = find_bitmap(p, b);

    /* A bitmap is not drawn into itself. */
    if(!bm || bm == p->target) return;

    host_bitmap_draw(canvas(p), bm, x, y, to_colour(fr, fg, fb, fa), to_colour(br, bg, bb, ba));
}

/* ----- The mouse pointer (D066). In a native mode the kernel leaves the cursor to the program drawing the
 * display itself, so the host draws it over everything and puts back what it covered when it moves. Nothing is
 * drawn over or under the pointer while it shows (D447): every drawing call takes the screen from canvas(), which
 * takes the pointer off first when it is in the way, and present() puts it back over what was drawn. So what the
 * pointer covered is always what is saved, and putting it back leaves no trace. */

#define POINTER_ROWS 16      ///< The cursor masks are 16 rows of 16 bits.
#define POINTER_MAX_SCALE 4  ///< main.c clamps the scale to 1 to 4.

static struct
{
    bool     drawn;      ///< The pointer's ink is in the display now.
    bool     placed;     ///< The mouse's position is known, so the pointer has a place.
    int32_t  x, y;       ///< Its top left corner, in display pixels.
    int32_t  mx, my;     ///< The last mouse position refreshed, in display pixels.
    int      scale, bpp; ///< The display pixels a mask pixel covers, and the bytes a display pixel takes.
    int      shape;      ///< The standardized shape drawn, a POINTER_SHAPE_* id, when custom is false.
    bool     custom;     ///< The program's own cursor is drawn, from custom_masks below.
    uint16_t custom_masks[POINTER_ROWS * 2]; ///< The program's own cursor, copied from its memory (D403).
    int      custom_hot_x, custom_hot_y;     ///< Its hot spot, in mask pixels.
    host_program *owner; ///< The program that chose the cursor, to put the arrow back when it ends (D410).
    uint32_t saved[POINTER_ROWS * POINTER_MAX_SCALE * POINTER_ROWS * POINTER_MAX_SCALE]; ///< What was under the ink.
} pointer;

/** Reads the display pixel at @p x, @p y, raw, in the surface's format. */
static uint32_t pointer_read(const host_program *p, int x, int y)
{
    const uint8_t *at = (const uint8_t *)p->screen.pixels + (int64_t)y * p->screen.pitch + (int64_t)x * pointer.bpp;
    return pointer.bpp == 4 ? *(const uint32_t *)at : *at;
}

/** Writes the raw display pixel at @p x, @p y. */
static void pointer_write(host_program *p, int x, int y, uint32_t v)
{
    uint8_t *at = (uint8_t *)p->screen.pixels + (int64_t)y * p->screen.pitch + (int64_t)x * pointer.bpp;

    if(pointer.bpp == 4) *(uint32_t *)at = v;
    else *at = (uint8_t)v;
}

/** Takes the pointer off the display, putting back what it covered. */
static void pointer_erase(host_program *p)
{
    if(!pointer.drawn) return;

    int w = POINTER_ROWS * pointer.scale;

    for(int y = 0; y < w; y++)
    {
        int dy = pointer.y + y;

        if(dy < 0 || dy >= p->screen.height) continue;

        for(int x = 0; x < w; x++)
        {
            int dx = pointer.x + x;

            if(dx < 0 || dx >= p->screen.width) continue;

            pointer_write(p, dx, dy, pointer.saved[y * w + x]);
        }
    }

    pointer.drawn = false;
}

/** Whether two rectangles meet. */
static bool rects_meet(sap_rect a, sap_rect b)
{
    sap_rect i = sap_rect_intersect(a, b);

    return i.w > 0 && i.h > 0;
}

/** Bytes a pixel of the display takes. */
static int pixel_bytes(const host_program *p) { return p->screen.format == SAP_PIXEL_RGBA ? 4 : 1; }

/** Whether @p p is drawing in the window being dragged: it is drawn when it settles, from its program, and what is
 *  drawn until then would land under its picture (D450). */
static bool drag_discards(const host_program *p) { return drag_image.p && p->draw_window == drag_image.w; }

/** Copies @p r between the screen and drag_image's copy of it, to the screen when @p show. */
static void drag_copy(host_program *p, sap_rect r, bool show)
{
    int    bytes = pixel_bytes(p);
    size_t pitch = (size_t)p->screen_width * bytes;

    for(int y = r.y; y < r.y + r.h; y++)
    {
        uint8_t *screen = (uint8_t *)p->screen.pixels + (size_t)y * p->screen.pitch + (size_t)r.x * bytes;
        uint8_t *under  = drag_image.under + (size_t)y * pitch + (size_t)r.x * bytes;

        if(show)
            memcpy(screen, under, (size_t)r.w * bytes);
        else
            memcpy(under, screen, (size_t)r.w * bytes);
    }
}

/** Gets @p r, in display pixels, ready to be drawn on or read: the pointer is taken off the screen when it is there,
 *  and the picture of the window being dragged when it is. present() puts them back (D447, D450). */
static void uncover_area(host_program *p, sap_rect r)
{
    r = sap_rect_intersect(r, (sap_rect){0, 0, p->screen_width, p->screen_height});

    if(r.w <= 0 || r.h <= 0) return;

    if(drag_image.p)
    {
        drag_image.stale = drag_image.stale.w > 0 ? sap_rect_union(drag_image.stale, r) : r;
        r                = drag_image.stale;
    }

    int side = POINTER_ROWS * pointer.scale;

    if(pointer.drawn && (rects_meet(r, (sap_rect){pointer.x, pointer.y, side, side}) || drag_image.p)) pointer_erase(p);

    if(drag_image.laid && rects_meet(r, drag_image.foot))
    {
        drag_copy(p, drag_image.foot, true);
        drag_image.laid = false;
    }
}

/** uncover_area() for the whole screen. */
static void uncover(host_program *p) { uncover_area(p, (sap_rect){0, 0, p->screen_width, p->screen_height}); }

/** What @p p draws on, its clip set already: the bitmap off the screen the call under way names (D460), or the
 *  screen, with nothing over it inside the clip (D447). */
static sap_surface *canvas(host_program *p)
{
    /* A bitmap off the screen has no pointer and no dragged window over it (D460). */
    if(p->target) return p->target->surface;

    if(pointer.drawn || drag_image.p) uncover_area(p, to_display_rect(p, p->screen.clip));

    return &p->screen;
}

/** The arrow's masks, as ViewMAX's with the fill black and the outline white: 16 rows of the screen mask, then
 *  16 of the cursor mask. */
static const uint16_t arrow_masks[POINTER_ROWS * 2] = {
    0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
    0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC3F,
    0xC000, 0xA000, 0x9000, 0x8800, 0x8400, 0x8200, 0x8100, 0x8080,
    0x8040, 0x83E0, 0x9200, 0xA900, 0xC900, 0x0480, 0x0480, 0x03C0
};

/** The hand's masks, as ViewMAX's, already with the fill black and the outline white: a closed hand with the
 *  index finger pointing up, the shape a hyperlink and a drag show. */
static const uint16_t hand_masks[POINTER_ROWS * 2] = {
    0xF3FF, 0xE1FF, 0xE1FF, 0xE1FF, 0xE1FF, 0xE049, 0xE000, 0x8000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x8001, 0xC003, 0xE007,
    0x0C00, 0x1200, 0x1200, 0x1200, 0x1200, 0x13B6, 0x1249, 0x7249,
    0x9249, 0x9001, 0x9001, 0x8001, 0x4002, 0x2004, 0x1008, 0x0FF0
};

/** The forbidden signal's masks, drawn for Sapphire in the same style: a circle with a diagonal slash, black
 *  with a white outline, for a movement that cannot be done. */
static const uint16_t forbidden_masks[POINTER_ROWS * 2] = {
    0xFC3F, 0xF00F, 0xE007, 0xC3C3, 0xC1E3, 0x80E1, 0x8071, 0x8831,
    0x8C11, 0x8E01, 0x8701, 0xC783, 0xC3C3, 0xE007, 0xF00F, 0xFC3F,
    0x03C0, 0x0C30, 0x13C8, 0x2424, 0x2A14, 0x4912, 0x588A, 0x544A,
    0x522A, 0x511A, 0x4892, 0x2854, 0x2424, 0x13C8, 0x0C30, 0x03C0
};

/** The palm stop signal's masks, drawn for Sapphire in the same style: an open palm, black with a white
 *  outline, for stopping an action in progress. */
static const uint16_t stop_masks[POINTER_ROWS * 2] = {
    0xC001, 0xC001, 0xC001, 0xC001, 0xC001, 0xC001, 0xC001, 0xC001,
    0xC001, 0xC001, 0x0001, 0x0001, 0x0001, 0x8001, 0x8003, 0x8003,
    0x3FFE, 0x2492, 0x2492, 0x2492, 0x2492, 0x2492, 0x2492, 0x2002,
    0x2002, 0x2002, 0xE002, 0x9002, 0x9002, 0x5002, 0x4004, 0x7FFC
};

/** The masks of the two arrows joined by a line, pointing left and right, drawn for Sapphire in the same style: what
 *  is under the pointer can be dragged sideways, as the line between two panes. */
static const uint16_t size_h_masks[POINTER_ROWS * 2] = {
    0xFFFF, 0xFFFF, 0xFFFF, 0xE38F, 0xC387, 0x8383, 0x0001, 0x0001,
    0x0001, 0x8383, 0xC387, 0xE38F, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
    0x0000, 0x0000, 0x0000, 0x1C70, 0x3458, 0x644C, 0xC7C6, 0x8002,
    0xC7C6, 0x644C, 0x3458, 0x1C70, 0x0000, 0x0000, 0x0000, 0x0000
};

/** The pointer's standardized shapes, each with its hot spot in mask pixels: the arrow's at its top left
 *  corner, the hand's at its fingertip, the others' at their centres. The shapes are
 *  Sapphire's own: in a native mode the host draws the pointer itself (D066), and programs choose one through
 *  host_pointer_shape() or send their own through host_pointer_custom() (D410). */
static const struct
{
    const uint16_t *masks;
    int             hot_x, hot_y;
} pointer_shapes[] = {
    {arrow_masks, 0, 0},
    {hand_masks, 4, 0},
    {forbidden_masks, 7, 7},
    {stop_masks, 7, 9},
    {size_h_masks, 7, 7},
};

/** Draws the pointer at the last refreshed mouse position, with the chosen cursor — a standardized shape or the
 *  program's own — and the visibility the kernel's mouse state holds. Each mask pixel covers scale x scale
 *  display pixels, as every Sapphire pixel does, and the cursor's hot spot stays at the mouse's position. */
static void pointer_draw(host_program *p)
{
    dos64_mouse_cursor cur;

    if(dos64_mouse_get_cursor(&cur) < 0 || cur.shown < 0) return;

    const uint16_t *masks = pointer.custom ? pointer.custom_masks : pointer_shapes[pointer.shape].masks;
    int             hot_x = pointer.custom ? pointer.custom_hot_x : pointer_shapes[pointer.shape].hot_x;
    int             hot_y = pointer.custom ? pointer.custom_hot_y : pointer_shapes[pointer.shape].hot_y;
    int             s     = p->screen.scale > 1 ? p->screen.scale : 1;
    int             w     = POINTER_ROWS * s;

    pointer.x     = pointer.mx - hot_x * s;
    pointer.y     = pointer.my - hot_y * s;
    pointer.scale = s;
    pointer.bpp   = p->screen.format == SAP_PIXEL_RGBA ? 4 : 1;

    /* The ink's colours in the surface's format: the screen mask clears a pixel to black, the cursor mask
     *  inverts it, as the kernel's own cursor compositor does (D066). */
    bool     rgba  = p->screen.format == SAP_PIXEL_RGBA;
    uint32_t rgb   = rgba ? (0xFFu << p->screen.red_shift) | (0xFFu << p->screen.green_shift) |
                                (0xFFu << p->screen.blue_shift)
                          : 0x0F;
    uint32_t black = rgba ? 0xFF000000u : 0;
    uint32_t white = rgba ? rgb | 0xFF000000u : 0x0F;

    for(int r = 0; r < POINTER_ROWS; r++)
        for(int c = 0; c < POINTER_ROWS; c++)
        {
            uint16_t bit   = (uint16_t)(0x8000 >> c);
            bool     clear = (masks[r] & bit) == 0;
            bool     flip  = (masks[POINTER_ROWS + r] & bit) != 0;

            for(int yy = 0; yy < s; yy++)
                for(int xx = 0; xx < s; xx++)
                {
                    int dx = pointer.x + c * s + xx, dy = pointer.y + r * s + yy;

                    if(dx < 0 || dy < 0 || dx >= p->screen.width || dy >= p->screen.height) continue;

                    int      i    = (r * s + yy) * w + (c * s + xx);
                    uint32_t base = pointer_read(p, dx, dy);
                    uint32_t v    = clear ? black : base;

                    if(flip) v = clear ? white : v ^ rgb;

                    pointer.saved[i] = base;
                    pointer_write(p, dx, dy, v);
                }
        }

    pointer.drawn = true;
}

/** Lays the picture of the window being dragged where the window is now, half translucent over the copy of the screen
 *  and with its shadow, each row where the wobble has it, and takes it away from where it was (D450). A row is
 *  composed in memory and written once, so nothing flickers. Gives what changed, in display pixels. */
static sap_rect drag_lay(void)
{
    host_program *p      = drag_image.p;
    int           scale  = p->screen.scale > 1 ? p->screen.scale : 1;
    int           bytes  = pixel_bytes(p);
    int           width  = drag_image.shot->width, height = drag_image.shot->height;
    int           shadow = SAP_SHADOW * scale;
    sap_rect      at     = to_display_rect(p, sap_window_rect(drag_image.w));
    float         across = drag_image.across.lag * (float)scale, down = drag_image.down.lag * (float)scale;

    pointer_erase(p);

    /* What was drawn on the screen since goes to its copy. The picture is off the screen there. */
    if(drag_image.stale.w > 0) drag_copy(p, drag_image.stale, false);

    drag_image.stale = (sap_rect){0, 0, 0, 0};

    /* The rows: a stretched window repeats some and a squeezed one leaves some out, never a third of its height. */
    if(down > (float)(height / 4)) down = (float)(height / 4);
    if(down < -(float)(height / 4)) down = -(float)(height / 4);

    for(int i = 0; i < drag_image.row_count; i++) drag_image.rows[i] = -1;

    int last = height;

    for(int s = 0; s < height; s++)
    {
        int from = s + wobble_at(down, s, height);
        int to   = s + 1 < height ? s + 1 + wobble_at(down, s + 1, height) : from + 1;

        for(int d = from; d < to || d == from; d++)
            if(d >= 0 && d < drag_image.row_count) drag_image.rows[d] = s;

        last = from + 1;
    }

    /* The bar's strip stays over the window, as the host's own. */
    int      lag  = wobble_at(across, height - 1, height);
    sap_rect foot = {at.x + (lag < 0 ? lag : 0), at.y, width + (lag < 0 ? -lag : lag) + shadow, last + shadow};

    foot = sap_rect_intersect(foot, (sap_rect){0, 18 * scale, p->screen_width, p->screen_height - 18 * scale});

    sap_rect dirty = foot;

    if(drag_image.laid)
        dirty = foot.w > 0 && foot.h > 0 ? sap_rect_union(foot, drag_image.foot) : drag_image.foot;

    size_t pitch = (size_t)p->screen_width * bytes;

    for(int y = dirty.y; y < dirty.y + dirty.h && dirty.w > 0; y++)
    {
        memcpy(drag_image.line, drag_image.under + (size_t)y * pitch + (size_t)dirty.x * bytes, (size_t)dirty.w * bytes);

        /* The shadow first, the picture's outline as far away as the shadow falls, then the picture. */
        for(int pass = 0; pass < 2; pass++)
        {
            int d = y - at.y - (pass ? 0 : shadow);
            int s = d >= 0 && d < drag_image.row_count ? drag_image.rows[d] : -1;

            if(s < 0) continue;

            int x0   = at.x + wobble_at(across, s, height) + (pass ? 0 : shadow);
            int from = x0 > dirty.x ? x0 : dirty.x;
            int to   = x0 + width < dirty.x + dirty.w ? x0 + width : dirty.x + dirty.w;

            if(!pass)
            {
                uint8_t row = sap_half.rows[(y / scale) & 7];

                for(int x = from; x < to; x++)
                    if(row & (0x80 >> ((x / scale) & 7)))
                        memset(drag_image.line + (size_t)(x - dirty.x) * bytes, 0, (size_t)bytes);

                continue;
            }

            const uint8_t *shot = (const uint8_t *)drag_image.shot->pixels + (size_t)s * drag_image.shot->pitch;

            if(bytes == 4)
                for(int x = from; x < to; x++)
                {
                    uint32_t *out = (uint32_t *)drag_image.line + (x - dirty.x);
                    uint32_t  a, b;

                    /* Under the window its shadow does not show: the screen's copy does. */
                    memcpy(&a, drag_image.under + (size_t)y * pitch + (size_t)x * 4, 4);
                    memcpy(&b, shot + (size_t)(x - x0) * 4, 4);
                    *out = (a & b) + (((a ^ b) & 0xFEFEFEFEU) >> 1);
                }
            else
                /* No colours to mix: every other pixel is the window's. */
                for(int x = from; x < to; x++)
                    drag_image.line[x - dirty.x] =
                        (x / scale + y / scale) & 1 ? shot[x - x0] : drag_image.under[(size_t)y * pitch + (size_t)x];
        }

        memcpy((uint8_t *)p->screen.pixels + (size_t)y * p->screen.pitch + (size_t)dirty.x * bytes, drag_image.line,
               (size_t)dirty.w * bytes);
    }

    drag_image.foot = foot;
    drag_image.laid = foot.w > 0 && foot.h > 0;

    return dirty;
}

/** Shows @p area of what was drawn, in display pixels, with the window being dragged and the pointer over it again
 *  when drawing took them off. */
static void present(host_program *p, const dos64_rect *area)
{
    if(drag_image.p && drag_image.stale.w > 0) drag_lay();

    if(pointer.placed && !pointer.drawn) pointer_draw(p);

    dos64_video_present(area);
}

void host_pointer_refresh(host_program *p, int mx, int my)
{
    dos64_mouse_cursor cur;

    /* Still where it was drawn: nothing to do, as whatever drew over it took it off. */
    if(pointer.drawn && pointer.mx == mx && pointer.my == my && dos64_mouse_get_cursor(&cur) >= 0 && cur.shown >= 0)
        return;

    pointer_erase(p);

    pointer.mx     = mx;
    pointer.my     = my;
    pointer.placed = true;

    pointer_draw(p);
}

void host_menu_hover(host_program *p, bool on)
{
    (void)p;
    menus_hover = on;
}

void host_pointer_shape(host_program *p, int shape)
{
    if(shape < 0 || shape >= (int)(sizeof(pointer_shapes) / sizeof(pointer_shapes[0]))) return;

    pointer.custom = false;
    pointer.shape  = shape;
    pointer.owner  = p;

    pointer_erase(p);
    pointer_draw(p);
}

void host_pointer_custom(host_program *p, int hot_x, int hot_y, const uint16_t *masks)
{
    if(!masks || hot_x < 0 || hot_x >= POINTER_ROWS || hot_y < 0 || hot_y >= POINTER_ROWS) return;

    memcpy(pointer.custom_masks, masks, sizeof(pointer.custom_masks));
    pointer.custom_hot_x = hot_x;
    pointer.custom_hot_y = hot_y;
    pointer.custom       = true;
    pointer.owner        = p;

    pointer_erase(p);
    pointer_draw(p);
}

/** Puts the arrow back when the program that chose the current cursor ends, so a cursor never outlives its
 *  program (D410). Defined here, with the pointer itself; called from host_program_finished(). */
static void pointer_owner_gone(host_program *p)
{
    if(pointer.owner != p) return;

    pointer.custom = false;
    pointer.shape  = POINTER_SHAPE_ARROW;
    pointer.owner  = NULL;

    pointer_erase(p);
    pointer_draw(p);
}

/* ----- Save and restore. */

void *host_draw_save(host_program *p, int x, int y, int w, int h)
{
    sap_surface *from = p->target ? p->target->surface : &p->screen;

    if(!p->target) pointer_erase(p);  /* The save must not capture the pointer's own pixels. */

    struct host_save *s = calloc(1, sizeof(*s));

    if(!s) return NULL;

    /* The rectangle is in Sapphire pixels; the save buffer holds display pixels (D269). */
    sap_rect display = to_display_rect(p, to_rect(x, y, w, h));
    int      bpp     = p->format == SAP_PIXEL_RGBA ? 4 : 1;
    size_t   size    = sap_draw_save_size(display, bpp);

    s->pixels = malloc(size);

    if(!s->pixels)
    {
        free(s);
        return NULL;
    }

    s->w = display.w;
    s->h = display.h;
    s->bytes_per_pixel = bpp;

    if(!p->target) uncover(p);

    sap_draw_save(from, display, s->pixels, bpp);

    s->next = p->saves;
    p->saves = s;

    return s;
}

void host_draw_restore(host_program *p, void *save, int x, int y, int w, int h)
{
    struct host_save *s = save;

    if(!s) return;

    if(!p->target) uncover(p);

    sap_draw_restore(p->target ? p->target->surface : &p->screen, to_display_rect(p, to_rect(x, y, w, h)), s->pixels,
                     s->bytes_per_pixel);
}

void host_draw_save_free(host_program *p, void *save)
{
    struct host_save *s = save;
    struct host_save **link = &p->saves;

    while(*link)
    {
        if(*link == s)
        {
            *link = s->next;
            free(s->pixels);
            free(s);
            return;
        }
        link = &(*link)->next;
    }
}

/* ----- Fonts. */

/** Puts @p f in the program's list and returns its handle; NULL for NULL. */
static void *keep_font(host_program *p, host_font *f)
{
    if(!f) return NULL;

    f->next  = p->fonts;
    p->fonts = f;

    return &f->font;
}

void *host_font_upload(host_program *p, int height, const uint8_t *glyphs)
{
    if(!p) return NULL;

    return keep_font(p, host_font_cells(height, glyphs));
}

int host_font_enumerate(host_program *p, host_font_info *out, int max)
{
    return p ? host_fonts_scan(p->sapphire_dir, out, max) : 0;
}

void *host_font_load(host_program *p, const char *path, int em)
{
    char full[512];

    if(!p || !host_font_path(p->sapphire_dir, path, full, sizeof(full))) return NULL;

    size_t   size = 0;
    uint8_t *data = host_font_read(full, HOST_FONT_FILE_MAX, &size);

    if(!data) return NULL;

    return keep_font(p, host_font_from_file(data, size, em, p->default_font_em > 0 ? p->default_font_em
                                                                                     : DEFAULT_FONT_EM));
}

void host_font_free(host_program *p, void *font)
{
    if(!p || !font) return;

    for(host_font **link = &p->fonts; *link; link = &(*link)->next)
        if(&(*link)->font == font)
        {
            host_font *dead = *link;

            *link = dead->next;
            host_font_destroy(dead);
            return;
        }
}

bool host_font_render(host_program *p, void *font, const char *text, size_t length, const void *attr,
                      uint8_t *coverage, int width, int height)
{
    if(!p) return false;

    return host_text_render(find_font(p, font), text, length, (const sap_text_attr *)attr, coverage, width, height);
}

/* ----- Menu support (D404): the host reads the program's menu tree in its own memory (D403). */

/** Puts back what the open pull-down covered and forgets the save, so the desktop shows through where the
 *  pull-down was (D402). Called before the menu closes or moves to another title. */
static void menu_pulldown_restore(host_program *p)
{
    if(!p->menu_save) return;

    host_draw_restore(p, p->menu_save, p->menu_save_rect.x, p->menu_save_rect.y, p->menu_save_rect.w,
                      p->menu_save_rect.h);
    host_draw_save_free(p, p->menu_save);
    p->menu_save = NULL;
}

/** Draws the menu bar and any open menu, from the program's tree. */
static void draw_menu(host_program *p)
{
    if(!p->menu_bar_set || !p->menu_tree) return;

    /* Only the bar's program shows its bar, unless its own pull-down is open (D253). */
    if(p != front_bar_program() && p->open_menu < 0) return;

    int scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int sap_w = p->screen_width / scale;

    sap_menu_bar_draw(canvas(p), &p->default_font, &p->theme, (sap_object *)p->menu_tree, sap_w, p->open_menu);

    if(p->open_menu >= 0)
    {
        sap_rect r = sap_menu_pulldown_rect(&p->default_font, (sap_object *)p->menu_tree, p->open_menu, sap_w);

        /* Saves what the pull-down covers, to put back when it moves or closes. A save already there
         * belongs to this same open menu: a hover redraw must not save the pull-down's own pixels. */
        if(!p->menu_save && r.w > 0 && r.h > 0)
        {
            p->menu_save      = host_draw_save(p, r.x, r.y, r.w, r.h);
            p->menu_save_rect = r;
        }

        sap_menu_pulldown_draw(canvas(p), &p->default_font, &p->theme, (sap_object *)p->menu_tree, p->open_menu,
                               sap_w, p->menu_selected);
    }

    /* The menu bar is 18 Sapphire pixels high; presents the display pixels. */
    dos64_rect area = {0, 0, (uint16_t)(18 * scale - 1), (uint16_t)(p->screen_width - 1)};
    present(p, &area);
}

/** Opens a pull-down of @p p's at @p title (D528). The program is told first, with SAP_EVENT_MENU_OPEN and the title
 *  in its command, so it can bring its items up to date; the pull-down is drawn when it next waits. */
static void menu_open_announce(host_program *p, int title)
{
    sap_event e = {0};

    p->menu_owed = true;
    e.kind       = SAP_EVENT_MENU_OPEN;
    e.command    = title;
    sap_event_queue_push(p->program_events, &e);
}

/** Draws again the open pull-down of each program that a flush of @p flushed has drawn over: what the flush put on
 *  the screen under it is saved as the pull-down's new background, and the pull-down is drawn over it (D527). A
 *  pull-down still waiting to be drawn (D528) has nothing under it to save yet, so it is left alone. */
static void menu_repaint_covered(sap_rect flushed)
{
    for(host_program *q = programs; q; q = q->next)
    {
        if(q->open_menu < 0 || q->menu_owed || !q->menu_save || !rects_meet(flushed, q->menu_save_rect)) continue;

        struct host_save *old   = q->menu_save;
        sap_rect          area  = to_display_rect(q, q->menu_save_rect);
        sap_rect          drawn = to_display_rect(q, flushed);
        struct host_save *fresh = host_draw_save(q, q->menu_save_rect.x, q->menu_save_rect.y, q->menu_save_rect.w,
                                                 q->menu_save_rect.h);

        /* Under the pull-down the screen shows the repaint where it drew and the pull-down's own pixels elsewhere:
         * only the repaint's are the new background, the rest is the old one (D527). */
        if(!fresh) continue;

        if(fresh->w == old->w && fresh->h == old->h && fresh->bytes_per_pixel == old->bytes_per_pixel)
            menu_save_keep_old(fresh->pixels, old->pixels, area.x, area.y, old->w, old->h, old->bytes_per_pixel,
                               drawn.x, drawn.y, drawn.w, drawn.h);

        host_draw_save_free(q, old);
        q->menu_save = fresh;

        sap_rect clip = q->screen.clip;

        sap_surface_unclip(&q->screen);
        draw_menu(q);
        q->screen.clip = clip;
    }
}

/** Queues a menu pick for the program (D404). */
static void queue_menu_event(host_program *p, int command, int x, int y)
{
    sap_event e = {0};
    e.kind    = SAP_EVENT_MENU;
    e.command = command;
    e.x       = x;
    e.y       = y;
    sap_event_queue_push(p->program_events, &e);
}

/* ----- The accessories (D417). */

/** Initializes the host's accessory items, mirroring how a program builds its own: selectable texts
 *  named for the .ACC files SAPPHIRE found, whose value is the item's index. Done once per program. */
static void accessories_build(host_program *p)
{
    if(p->acc_built) return;

    memset(&p->acc_own_box, 0, sizeof(p->acc_own_box));
    p->acc_own_box.kind = SAP_OBJ_BOX;

    for(int i = 0; i < host_accessories.count; i++)
    {
        memset(&p->acc_items[i], 0, sizeof(p->acc_items[i]));

        p->acc_items[i].kind  = SAP_OBJ_TEXT;
        p->acc_items[i].flags = SAP_OBJ_FLAG_SELECTABLE;
        p->acc_items[i].text  = host_accessories.names[i];
        p->acc_items[i].value = (uintptr_t)i;

        if(i > 0)
            p->acc_items[i - 1].next = &p->acc_items[i];
    }

    p->acc_built = true;
}

/** Unlinks the host's accessory items from the program's application-name menu, restoring the links
 *  they replaced. */
static void accessories_unchain(host_program *p)
{
    if(!p->acc_chained) return;

    if(p->acc_box == &p->acc_own_box)
    {
        /* The host's box served as the application menu's pull-down: put the title's links back. */
        p->acc_title->child = p->acc_title_child;
        p->acc_title->last  = p->acc_title_last;
    }
    else
    {
        /* The items followed the application menu's own items: cut them off and restore the box. */
        if(p->acc_prev)
            p->acc_prev->next = p->acc_prev_next;
        else
            p->acc_box->child = p->acc_prev_next;

        p->acc_box->last = p->acc_box_last;
    }

    p->acc_chained = false;
}

/** Links the host's accessory items into the program's application-name menu — the bar title carrying
 *  SAP_OBJ_APP_MENU — when accessories were found at start-up, as GEM's desk menu holds the desk
 *  accessories (D417). The items follow the menu's own items, or the host's box becomes the pull-down
 *  when the title has none. The lib's menu walkers follow ->child/->next, so the items are drawn,
 *  hit-tested and keyboard-navigated like the program's own (D403: one address space). A bar without
 *  an application-name title offers no accessories. */
static void accessories_chain(host_program *p)
{
    accessories_unchain(p);

    if(!p->menu_tree || host_accessories.count <= 0) return;

    accessories_build(p);

    sap_object *bar   = (sap_object *)p->menu_tree;
    sap_object *title = NULL;

    for(sap_object *t = bar->child; t; t = t->next)
        if(t->flags & SAP_OBJ_APP_MENU)
        {
            title = t;
            break;
        }

    if(!title) return;

    p->acc_title = title;

    if(title->child)
    {
        /* The application menu has its own pull-down: the accessories follow its items. */
        sap_object *box  = title->child;
        sap_object *last = box->child;

        p->acc_box         = box;
        p->acc_box_last    = box->last;
        p->acc_title_child = NULL;
        p->acc_title_last  = NULL;

        if(!last)
        {
            p->acc_prev      = NULL;
            p->acc_prev_next = box->child;
            box->child       = &p->acc_items[0];
        }
        else
        {
            while(last->next) last = last->next;

            p->acc_prev      = last;
            p->acc_prev_next = last->next;
            last->next       = &p->acc_items[0];
        }

        box->last = &p->acc_items[host_accessories.count - 1];
    }
    else
    {
        /* The title has no pull-down: the host's box becomes the application menu's. */
        p->acc_box         = &p->acc_own_box;
        p->acc_box_last    = NULL;
        p->acc_prev        = NULL;
        p->acc_prev_next   = NULL;
        p->acc_title_child = title->child;
        p->acc_title_last  = title->last;

        title->child = &p->acc_own_box;
        title->last  = &p->acc_own_box;

        p->acc_own_box.child = &p->acc_items[0];
        p->acc_own_box.last  = &p->acc_items[host_accessories.count - 1];
    }

    p->acc_chained = true;
}

/** Dispatches a menu pick (D417): an accessory item of the application menu runs its .ACC file, any
 *  other item is queued to the program as its command. Closes the menu first, as the pick sites
 *  did. */
static void menu_pick(host_program *p, sap_object *item, int x, int y)
{
    menu_pulldown_restore(p);
    p->open_menu = -1;
    draw_menu(p);

    for(int i = 0; i < host_accessories.count; i++)
    {
        if(item == &p->acc_items[i])
        {
            char path[1024];
            snprintf(path, sizeof(path), "%s\\%s", p->sapphire_dir, host_accessories.names[i]);
            host_run_accessory(p, path);
            return;
        }
    }

    queue_menu_event(p, (int)item->value, x, y);
}

/* ----- Menu tracking (D404). */

static bool menu_event(host_program *p, const sap_event *e)
{
    /* Accessory shortcuts (D343): F11 runs CLOCK.ACC, F12 runs CALC.ACC, from the Sapphire directory. */
    if(e->kind == SAP_EVENT_KEY)
    {
        if(e->key == 0x8500)  /* F11 (BIOS key word, D343) */
        {
            char path[1024];
            snprintf(path, sizeof(path), "%s\\CLOCK.ACC", p->sapphire_dir);
            host_run_accessory(p, path);
            return true;
        }

        if(e->key == 0x8600)  /* F12 (BIOS key word, D343) */
        {
            char path[1024];
            snprintf(path, sizeof(path), "%s\\CALC.ACC", p->sapphire_dir);
            host_run_accessory(p, path);
            return true;
        }
    }

    if(!p->menu_bar_set || !p->menu_tree) return false;

    sap_object *tree = (sap_object *)p->menu_tree;
    int bar_count = sap_menu_bar_count(tree);

    if(e->kind == SAP_EVENT_KEY)
    {
        if(p->open_menu < 0)
        {
            /* Alt+letter drops down the menu of that letter, F1 the Help menu, F10 the application menu
             * (D418): the letter underlined in a title's name, as sap_mnemonic reads it. */
            char letter = sap_alt_letter(e->key, e->modifiers);
            int  want   = -1;

            if(letter)
            {
                for(int i = 0; i < bar_count; i++)
                {
                    sap_object *title = sap_menu_bar_title(tree, i);

                    if(title->text && sap_mnemonic(title->text) == letter)
                    {
                        want = i;
                        break;
                    }
                }
            }
            else if(e->key == 0x3B00)  /* F1: the Help menu. */
            {
                for(int i = 0; i < bar_count; i++)
                {
                    sap_object *title = sap_menu_bar_title(tree, i);

                    if(title->text && sap_mnemonic(title->text) == 'H')
                    {
                        want = i;
                        break;
                    }
                }
            }
            else if(e->key == 0x4400)  /* F10: the application menu. */
            {
                for(int i = 0; i < bar_count; i++)
                {
                    sap_object *title = sap_menu_bar_title(tree, i);

                    if(title->flags & SAP_OBJ_APP_MENU)
                    {
                        want = i;
                        break;
                    }
                }
            }

            /* A key a menu item has, as Escape is PAINT's Undo, chooses that item while it is enabled, as
             * choosing it from its pull-down would: the key the object's key member names. */
            if(want < 0 && !letter)
            {
                for(int i = 0; i < bar_count; i++)
                {
                    sap_object *pulldown = sap_menu_bar_pulldown(tree, i);

                    for(sap_object *item = pulldown ? pulldown->child : NULL; item; item = item->next)
                        if(item->key && item->key == e->key && item->text &&
                           !(item->flags & (SAP_OBJ_FLAG_SEPARATOR | SAP_OBJ_FLAG_HIDDEN)) &&
                           !(item->state & SAP_OBJ_STATE_DISABLED))
                        {
                            queue_menu_event(p, (int)item->value, e->x, e->y);
                            return true;
                        }
                }
            }

            if(want < 0) return false;

            p->open_menu     = want;
            p->menu_selected = -1;
            menu_open_announce(p, want);
            return true;
        }

        if(e->key == 0x011B)  /* Escape */
        {
            menu_pulldown_restore(p);
            p->open_menu = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4B00)  /* Left */
        {
            menu_pulldown_restore(p);
            p->open_menu = (p->open_menu + bar_count - 1) % bar_count;
            p->menu_selected = -1;
            menu_open_announce(p, p->open_menu);
            return true;
        }

        if(e->key == 0x4D00)  /* Right */
        {
            menu_pulldown_restore(p);
            p->open_menu = (p->open_menu + 1) % bar_count;
            p->menu_selected = -1;
            menu_open_announce(p, p->open_menu);
            return true;
        }

        if(e->key == 0x4800 || e->key == 0x5000)  /* Up / Down */
        {
            sap_object *pulldown = sap_menu_bar_pulldown(tree, p->open_menu);
            if(!pulldown) return true;

            int count = 0;
            for(sap_object *item = pulldown->child; item; item = item->next) count++;
            if(count == 0) return true;

            int step = e->key == 0x4800 ? -1 : 1;

            /* With nothing highlighted, Down starts at the first item and Up at the last. */
            int from = p->menu_selected >= 0 ? p->menu_selected : step < 0 ? count : -1;

            for(int i = 1; i <= count; i++)
            {
                int at = ((from + step * i) % count + count) % count;
                sap_object *item = pulldown->child;
                for(int j = 0; j < at && item; j++) item = item->next;

                if(item && !(item->flags & SAP_OBJ_FLAG_SEPARATOR) &&
                   !(item->state & SAP_OBJ_STATE_DISABLED) && item->text)
                {
                    p->menu_selected = at;
                    break;
                }
            }

            draw_menu(p);
            return true;
        }

        if((e->key == 0x1C0D || e->key == 0xE00D) && p->menu_selected >= 0)  /* Enter */
        {
            sap_object *pulldown = sap_menu_bar_pulldown(tree, p->open_menu);
            if(!pulldown) return true;

            sap_object *item = pulldown->child;
            for(int j = 0; j < p->menu_selected && item; j++) item = item->next;

            if(item)
            {
                menu_pick(p, item, e->x, e->y);
            }
            return true;
        }

        /* A letter chooses the item with that underlined letter (D418). */
        {
            char letter = sap_alt_letter(e->key, e->modifiers);
            unsigned ch = e->key & 0xFF;

            if(!letter && ch >= 'a' && ch <= 'z') letter = (char)(ch - 32);
            else if(!letter && ch >= 'A' && ch <= 'Z') letter = (char)ch;

            if(letter)
            {
                sap_object *pulldown = sap_menu_bar_pulldown(tree, p->open_menu);

                for(sap_object *item = pulldown ? pulldown->child : NULL; item; item = item->next)
                {
                    if(item->text && !(item->flags & SAP_OBJ_FLAG_SEPARATOR) &&
                       !(item->state & SAP_OBJ_STATE_DISABLED) && sap_mnemonic(item->text) == letter)
                    {
                        menu_pick(p, item, e->x, e->y);
                        break;
                    }
                }
            }

            return true;
        }
    }

    if(e->kind == SAP_EVENT_MOUSE)
    {
        int scale = p->screen.scale > 1 ? p->screen.scale : 1;
        int sap_w = p->screen_width / scale;

        int title = sap_menu_bar_at(&p->default_font, tree, e->x, e->y, sap_w);

        bool now_down   = (e->buttons & SAP_MOUSE_LEFT) != 0;
        bool is_press   = !p->menu_was_down && now_down;
        bool is_release = p->menu_was_down && !now_down;
        p->menu_was_down = now_down;

        /* With the menus dropping down by themselves (D457), the pointer over a title with no button down does
         *  what a press on it does. */
        bool hover = menus_hover && !now_down && !is_release;

        if(p->open_menu < 0)
        {
            if((is_press || hover) && title >= 0)
            {
                p->open_menu = title;
                p->menu_selected = -1;
                p->menu_pressed = is_press;
                menu_open_announce(p, title);
                return true;
            }

            return false;
        }

        sap_object *pulldown = sap_menu_bar_pulldown(tree, p->open_menu);
        if(!pulldown) return true;

        int item_index = sap_menu_pulldown_at(&p->default_font, tree, p->open_menu, sap_w, e->x, e->y);

        if(is_press) p->menu_pressed = true;

        if(title >= 0 && title != p->open_menu && (is_press || hover))
        {
            menu_pulldown_restore(p);
            p->open_menu = title;
            p->menu_selected = -1;
            menu_open_announce(p, title);
            return true;
        }

        if(is_release && item_index >= 0 && p->menu_pressed)
        {
            sap_object *item = pulldown->child;
            for(int j = 0; j < item_index && item; j++) item = item->next;

            if(item)
            {
                menu_pick(p, item, e->x, e->y);
            }
            return true;
        }

        if(is_press && item_index < 0 && title < 0)
        {
            menu_pulldown_restore(p);
            p->open_menu = -1;
            draw_menu(p);
            return true;
        }

        if(item_index != p->menu_selected && item_index >= 0)
        {
            p->menu_selected = item_index;
            draw_menu(p);
            return true;
        }

        return true;
    }

    return false;
}

/* ----- Window events and desktop compositing (D402). */

/** Queues a window event for the program (D402). */
static void queue_window_event(host_program *p, sap_event_kind kind, sap_window *w, sap_rect rect)
{
    sap_event e = {0};
    e.kind   = kind;
    e.window = w;

    /* The events that change or ask about the window carry its rectangle, so the program knows where it
     * is without a query (D253); the rest keep the caller's rectangle (SCROLLED encodes the part and the
     * first line in it). */
    if(w && (kind == SAP_EVENT_MOVED || kind == SAP_EVENT_SIZED || kind == SAP_EVENT_TOPPED ||
             kind == SAP_EVENT_CLOSED))
        rect = sap_window_rect(w);

    e.rect   = rect;

    /* The event is for the window's owner, not necessarily the program that caused it (D253). */
    host_program *target = (w && sap_window_owner(w)) ? (host_program *)sap_window_owner(w) : p;

    sap_event_queue_push(target->program_events, &e);
}

/* Forward declarations for functions defined later (D402). */
static void deliver_messages(host_program *p);

/* ----- Minimized windows' icons (D407). */

/** Decodes an icon of a program's .icon section (D344) into a fresh RGBA buffer the caller frees; defined
 *  below, with the resource handlers. */
static uint8_t *decode_icon_rgba(host_program *p, int icon_id, int width, int height, int *out_w, int *out_h);

/** A minimized window's icon: the window and its decoded picture, NULL when the program has no icon and the
 *  host draws a pictogram instead (D407). */
struct min_icon
{
    sap_window      *w;
    sap_image       *img;
    struct min_icon *next;
};

static struct min_icon *min_icons = NULL;

/** The icon's side, the space between icons and to the desktop's edges, in Sapphire pixels (D407). */
#define MIN_ICON_SIZE   32
#define MIN_ICON_GAP    4
#define MIN_ICON_MARGIN 4

/** Forgets a window's icon, freeing its picture (D407). */
static void forget_min_icon(sap_window *w)
{
    struct min_icon **link = &min_icons;

    while(*link)
    {
        if((*link)->w == w)
        {
            struct min_icon *dead = *link;
            *link = dead->next;

            if(dead->img) sap_image_free(dead->img);

            free(dead);
            return;
        }

        link = &(*link)->next;
    }
}

/** Remembers a window's icon, decoded from its owner's own icon (number 1 of its .icon section, D344); the
 *  picture stays NULL when the program has none (D407). */
static void remember_min_icon(sap_window *w)
{
    forget_min_icon(w);

    struct min_icon *mi = calloc(1, sizeof(*mi));

    if(!mi) return;

    mi->w = w;

    host_program *owner = (host_program *)sap_window_owner(w);
    int           iw = 0, ih = 0;
    uint8_t      *rgba = owner ? decode_icon_rgba(owner, 1, MIN_ICON_SIZE, MIN_ICON_SIZE, &iw, &ih) : NULL;

    if(rgba)
    {
        mi->img = sap_image_new(iw, ih, SAP_PIXEL_RGBA, rgba);
        free(rgba);
    }

    mi->next  = min_icons;
    min_icons = mi;
}

/** The rectangle of the first free corner slot for a new icon (D407): the lowest slot no iconified window
 *  already holds. */
static sap_rect free_min_icon_rect(void)
{
    sap_rect desk = sap_window_desktop();

    for(int slot = 0; slot < 1024; slot++)
    {
        sap_rect r     = sap_icon_slot_rect(desk, slot, MIN_ICON_SIZE, MIN_ICON_GAP, MIN_ICON_MARGIN);
        bool     taken = false;

        for(sap_window *w = sap_window_first(); w && !taken; w = sap_window_next(w))
            if(sap_window_is_iconified(w))
            {
                sap_rect wr = sap_window_rect(w);

                if(wr.x < r.x + r.w && r.x < wr.x + wr.w && wr.y < r.y + r.h && r.y < wr.y + wr.h)
                    taken = true;
            }

        if(!taken) return r;
    }

    /* A desktop full of icons: pile the next one on the last slot rather than loop forever. */
    return sap_icon_slot_rect(desk, 1023, MIN_ICON_SIZE, MIN_ICON_GAP, MIN_ICON_MARGIN);
}

/** Draws one window: its frame, or its icon when it is iconified (D407) — the owning program's own icon
 *  where it has one, a small window pictogram in the theme's colours where it has none. */
static void draw_window(host_program *p, sap_window *w, bool active)
{
    if(!sap_window_is_iconified(w))
    {
        /* The drop shadow first, over what is beneath (D435); plain windows are desktop icons, cast none. */
        if(!sap_window_is_plain(w))
            sap_draw_shadow(canvas(p), sap_window_rect(w), SAP_SHADOW, SAP_BLACK);

        sap_window_draw(canvas(p), w, &p->default_font, &p->theme, active);
        return;
    }

    sap_rect r = sap_window_rect(w);

    for(struct min_icon *mi = min_icons; mi; mi = mi->next)
        if(mi->w == w && mi->img)
        {
            sap_draw_image(canvas(p), mi->img, r.x, r.y);
            return;
        }

    /* No icon of its own: a small window pictogram, a frame with a title strip. */
    sap_draw_pattern_fill(canvas(p), r, &p->theme.face_pattern, p->theme.face_fg, p->theme.face_bg);
    sap_draw_frame(canvas(p), r, 1, p->theme.text);
    sap_draw_pattern_fill(canvas(p), (sap_rect){r.x + 1, r.y + 1, r.w - 2, 5}, &p->theme.title_pattern,
                          p->theme.title_fg, p->theme.title_bg);
    sap_draw_frame(canvas(p), (sap_rect){r.x + 1, r.y + 1, r.w - 2, 5}, 1, p->theme.text);
}

/** @p w's rectangle with the shadow it casts on the right and at the bottom (D435). */
static sap_rect window_reach(const sap_window *w)
{
    sap_rect r = sap_window_rect(w);

    if(!sap_window_is_plain(w) && !sap_window_is_iconified(w))
    {
        r.w += SAP_SHADOW;
        r.h += SAP_SHADOW;
    }

    return r;
}

/** @p w's title bar with the frame around it, where the active window differs from the others. */
static sap_rect window_title_area(const sap_window *w)
{
    sap_rect r = sap_window_rect(w);

    return (sap_rect){r.x, r.y, r.w, SAP_WIN_BORDER_TL + SAP_WIN_TITLE};
}

/** @p w's content area in desktop coordinates. */
static sap_rect window_content_area(const sap_window *w)
{
    sap_rect r = sap_window_rect(w), c = sap_window_content(w);

    return (sap_rect){r.x + c.x, r.y + c.y, c.w, c.h};
}

/** Whether @p outer holds all of @p inner. */
static bool rect_holds(sap_rect outer, sap_rect inner)
{
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w &&
           inner.y + inner.h <= outer.y + outer.h;
}

/** Paints @p area of the desktop, in Sapphire pixels, and shows it: the background pattern, then the frame or icon
 *  of every visible window there, from back to front, with paper where their contents go, and the menu bar's strip
 *  when it is reached. The window being dragged is left out (D450). The contents are their programs', which the
 *  callers ask. */
static void repaint(host_program *p, sap_rect area)
{
    int scale = p->screen.scale > 1 ? p->screen.scale : 1;

    area = sap_rect_intersect(area, (sap_rect){0, 0, p->screen_width / scale, p->screen_height / scale});

    if(area.w <= 0 || area.h <= 0) return;

    /* An open pull-down there gives back what it covered, and is drawn again over the new picture. */
    host_program *menu = NULL;

    for(host_program *q = programs; q; q = q->next)
        if(q->menu_save && rects_meet(q->menu_save_rect, area))
        {
            menu_pulldown_restore(q);
            menu = q;
        }

    sap_rect clip = p->screen.clip;
    sap_surface_clip(&p->screen, area);

    sap_rect desk = sap_window_desktop();

    if(desk.w <= 0 || desk.h <= 0) desk = area;

    sap_draw_pattern_fill(canvas(p), desk, &p->theme.desktop_pattern, p->theme.desktop_fg, p->theme.desktop_bg);

    int count = 0;

    for(sap_window *w = sap_window_first(); w; w = sap_window_next(w)) count++;

    /* The active window is the top one as the user sees it, skipping hidden and iconified ones (D407). */
    sap_window *active = top_window();

    /* Draws in reverse: the last in the list (the bottom) first. */
    for(int i = count - 1; i >= 0; i--)
    {
        sap_window *w = sap_window_first();

        for(int j = 0; j < i && w; j++) w = sap_window_next(w);

        if(!w || w == drag_image.w || !sap_window_is_visible(w) || !rects_meet(window_reach(w), area)) continue;

        if(!sap_window_is_plain(w)) sap_draw_fill(canvas(p), window_content_area(w), p->theme.paper);

        draw_window(p, w, w == active);
    }

    p->screen.clip = clip;

    dos64_rect shown = {(uint16_t)(area.y * scale), (uint16_t)(area.x * scale),
                        (uint16_t)((area.y + area.h) * scale - 1), (uint16_t)((area.x + area.w) * scale - 1)};
    present(p, &shown);

    /* The bar's strip is the host's territory: put the bar back. */
    if(area.y < 18) draw_bar_strip(p);

    if(menu) draw_menu(menu);
}

/** Repaints @p area of the desktop, in Sapphire pixels, and asks the programs for the contents of the windows that
 *  show there, and of no others (D449): each window by its name, the bottom one first, and none for a window whose
 *  part of the area another covers. */
static void draw_region(host_program *p, sap_rect area)
{
    repaint(p, area);

    int count = 0;

    for(sap_window *w = sap_window_first(); w; w = sap_window_next(w)) count++;

    for(int i = count - 1; i >= 0; i--)
    {
        sap_window *w = sap_window_first();

        for(int j = 0; j < i && w; j++) w = sap_window_next(w);

        host_program *owner = w ? (host_program *)sap_window_owner(w) : NULL;

        if(!owner || w == drag_image.w || !sap_window_is_visible(w)) continue;

        sap_rect part    = sap_rect_intersect(window_content_area(w), area);
        bool     covered = part.w <= 0 || part.h <= 0;

        for(sap_window *q = sap_window_first(); q && q != w && !covered; q = sap_window_next(q))
            covered = q != drag_image.w && sap_window_is_visible(q) && !sap_window_is_iconified(q) &&
                      !sap_window_is_plain(q) && rect_holds(sap_window_rect(q), part);

        if(!covered) sap_event_queue_redraw(owner->program_events, part, w);
    }
}

/** Repaints the whole desktop and asks every program for one redraw of all it shows (D253). */
static void draw_desktop(host_program *p)
{
    int      scale = p->screen.scale > 1 ? p->screen.scale : 1;
    sap_rect all   = {0, 0, p->screen_width / scale, p->screen_height / scale};

    repaint(p, all);

    for(host_program *q = programs; q; q = q->next)
        sap_event_queue_redraw(q->program_events, all, NULL);
}

/** After a change of the windows' order: paints the title bars that change when the active window is no longer
 *  @p old, which is NULL when it is gone. */
static void active_changed(host_program *p, sap_window *old)
{
    sap_window *now = top_window();

    if(now == old) return;

    if(old && !sap_window_is_plain(old) && sap_window_is_visible(old) && !sap_window_is_iconified(old))
        draw_region(p, window_title_area(old));
    if(now && !sap_window_is_plain(now)) draw_region(p, window_title_area(now));
}

/** Brings @p w to the top (D449): what changes is its frame and the title bar of the window that was active. Its
 *  program is asked for its contents only when something covered them. */
static void raise_window(host_program *p, sap_window *w)
{
    sap_window *old     = top_window();
    sap_rect    reach   = window_reach(w);
    bool        covered = false;

    for(sap_window *q = sap_window_first(); q && q != w; q = sap_window_next(q))
        if(sap_window_is_visible(q) && rects_meet(window_reach(q), reach)) covered = true;

    sap_window_top(w);

    if(old && old != w && !sap_window_is_plain(old)) draw_region(p, window_title_area(old));

    if(!sap_window_is_visible(w)) return;

    int      scale = p->screen.scale > 1 ? p->screen.scale : 1;
    sap_rect clip  = p->screen.clip;

    sap_surface_unclip(&p->screen);
    draw_window(p, w, w == top_window());
    p->screen.clip = clip;

    sap_rect   shown = sap_rect_intersect(reach, (sap_rect){0, 0, p->screen_width / scale, p->screen_height / scale});
    dos64_rect area  = {(uint16_t)(shown.y * scale), (uint16_t)(shown.x * scale),
                        (uint16_t)((shown.y + shown.h) * scale - 1), (uint16_t)((shown.x + shown.w) * scale - 1)};

    if(shown.w > 0 && shown.h > 0) present(p, &area);
    if(reach.y < 18) draw_bar_strip(p);

    host_program *owner = (host_program *)sap_window_owner(w);

    if(covered && owner) sap_event_queue_redraw(owner->program_events, window_content_area(w), w);
}

/** Repaints what a window's move or change of size shows and covers: @p before, its reach before it, and its reach
 *  now. */
static void window_changed(host_program *p, sap_window *w, sap_rect before)
{
    if(!sap_window_is_visible(w)) return;

    sap_rect now = window_reach(w);

    if(rects_meet(before, now))
        draw_region(p, sap_rect_union(before, now));
    else
    {
        draw_region(p, before);
        draw_region(p, now);
    }
}

/** Repaints what a window shows around its content, @p part of its frame, after its text or its scroll bars changed:
 *  the whole window when the change moved the content's edges, which were at @p before. */
static void window_frame_changed(host_program *p, sap_window *w, sap_rect before, sap_rect part)
{
    if(!sap_window_is_visible(w) || sap_window_is_iconified(w)) return;

    sap_rect now = window_content_area(w);

    if(now.x != before.x || now.y != before.y || now.w != before.w || now.h != before.h) part = sap_window_rect(w);

    draw_region(p, part);
}

/** The parts of @p w's frame its scroll bars are in: the right of the content, and what is below it. */
static sap_rect vbar_area(const sap_window *w)
{
    sap_rect r = sap_window_rect(w), c = window_content_area(w);

    return (sap_rect){c.x + c.w, c.y - 1, r.x + r.w - c.x - c.w, r.y + r.h - c.y + 1};
}

static sap_rect hbar_area(const sap_window *w)
{
    sap_rect r = sap_window_rect(w), c = window_content_area(w);

    return (sap_rect){r.x, c.y + c.h, r.w, r.y + r.h - c.y - c.h};
}

/** Forgets the picture of the window being dragged, taking it off the screen; the window is then drawn as any other,
 *  by the caller. */
static void drag_drop(void)
{
    if(!drag_image.p) return;

    if(drag_image.laid)
    {
        pointer_erase(drag_image.p);
        drag_copy(drag_image.p, drag_image.foot, true);
    }

    sap_surface_free(drag_image.shot);
    free(drag_image.under);
    free(drag_image.line);
    free(drag_image.rows);
    memset(&drag_image, 0, sizeof(drag_image));
}

/** Whether @p p still has to draw the content of @p w: its redraw waits, or was only just given to it (D450). */
static bool drag_must_wait(const host_program *p, const sap_window *w)
{
    return p->redraw_owed || sap_event_queue_redraw_waits(p->program_events, w);
}

/** Starts dragging the picture of @p w, @p p's top window (D450): takes the picture from the screen and has what is
 *  under the window painted. False when it cannot be done yet, as the window's content is still to be drawn, or
 *  there is no memory for it: the window is then moved as it is. */
static bool drag_lift(host_program *p, sap_window *w)
{
    if(drag_must_wait(p, w)) return false;

    int      scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int      bytes = pixel_bytes(p);
    sap_rect wr    = sap_window_rect(w), at = to_display_rect(p, wr);

    /* A window still settling, another program's among them, is put down first: dropping its picture would leave
     * it drawn nowhere. */
    drag_settle();

    drag_image.shot      = sap_surface_new(at.w, at.h, p->screen.format);
    drag_image.under     = malloc((size_t)p->screen_width * p->screen_height * bytes);
    drag_image.line      = malloc((size_t)p->screen_width * bytes);
    drag_image.row_count = at.h + at.h / 4 + 1;
    drag_image.rows      = malloc((size_t)drag_image.row_count * sizeof(int));

    if(!drag_image.shot || !drag_image.under || !drag_image.line || !drag_image.rows)
    {
        if(drag_image.shot) sap_surface_free(drag_image.shot);
        free(drag_image.under);
        free(drag_image.line);
        free(drag_image.rows);
        memset(&drag_image, 0, sizeof(drag_image));
        return false;
    }

    sap_surface *shot = drag_image.shot;

    shot->palette     = p->screen.palette;
    shot->red_shift   = p->screen.red_shift;
    shot->green_shift = p->screen.green_shift;
    shot->blue_shift  = p->screen.blue_shift;
    sap_surface_set_scale(shot, scale);

    /* The whole window, for what of it is off the screen, and over that what the screen shows of it. */
    sap_draw_fill(shot, (sap_rect){0, 0, wr.w, wr.h}, p->theme.paper);
    sap_window_move(w, 0, 0);
    sap_window_draw(shot, w, &p->default_font, &p->theme, true);
    sap_window_move(w, wr.x, wr.y);

    sap_rect seen = sap_rect_intersect(at, (sap_rect){0, 18 * scale, p->screen_width, p->screen_height - 18 * scale});

    pointer_erase(p);

    for(int y = seen.y; y < seen.y + seen.h && seen.w > 0; y++)
        memcpy((uint8_t *)shot->pixels + (size_t)(y - at.y) * shot->pitch + (size_t)(seen.x - at.x) * bytes,
               (const uint8_t *)p->screen.pixels + (size_t)y * p->screen.pitch + (size_t)seen.x * bytes,
               (size_t)seen.w * bytes);

    drag_image.missed  = seen.w != at.w || seen.h != at.h;
    drag_image.w       = w;
    drag_image.stepped = dos64_ticks();
    drag_image.held    = true;
    drag_image.stale   = (sap_rect){0, 0, p->screen_width, p->screen_height};
    drag_image.p       = p;

    /* What is under it, without it from now on. */
    draw_region(p, window_reach(w));

    return true;
}

/** Shows the window being dragged where it is now. */
static void drag_show(void)
{
    host_program *p     = drag_image.p;
    sap_rect      dirty = drag_lay();

    if(dirty.w <= 0 || dirty.h <= 0) return;

    dos64_rect area = {(uint16_t)dirty.y, (uint16_t)dirty.x, (uint16_t)(dirty.y + dirty.h - 1),
                       (uint16_t)(dirty.x + dirty.w - 1)};
    present(p, &area);
}

/** Puts the window that was dragged down where it is: its frame, and its content from the picture, so that its
 *  program is asked for it only when it drew in the meantime or when a part was off the screen (D450). */
static void drag_settle(void)
{
    if(!drag_image.p) return;

    host_program *p      = drag_image.p;
    sap_window   *w      = drag_image.w;
    sap_surface  *shot   = drag_image.shot;
    bool          missed = drag_image.missed;

    /* The picture outlives the drag for a moment. */
    drag_image.shot = NULL;
    drag_drop();

    int      scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int      bytes = pixel_bytes(p);
    sap_rect at    = to_display_rect(p, sap_window_rect(w));
    sap_rect c     = to_display_rect(p, window_content_area(w));
    sap_rect clip  = p->screen.clip;

    sap_surface_unclip(&p->screen);
    draw_window(p, w, w == top_window());

    /* The content is the picture's only as long as the window has the size it had. */
    if(at.w != shot->width || at.h != shot->height) missed = true;

    sap_rect seen = sap_rect_intersect(c, (sap_rect){0, 18 * scale, p->screen_width, p->screen_height - 18 * scale});

    seen = sap_rect_intersect(seen, (sap_rect){at.x, at.y, shot->width, shot->height});

    if(seen.w > 0 && seen.h > 0) uncover_area(p, seen);

    for(int y = seen.y; y < seen.y + seen.h && seen.w > 0; y++)
        memcpy((uint8_t *)p->screen.pixels + (size_t)y * p->screen.pitch + (size_t)seen.x * bytes,
               (const uint8_t *)shot->pixels + (size_t)(y - at.y) * shot->pitch + (size_t)(seen.x - at.x) * bytes,
               (size_t)seen.w * bytes);

    sap_surface_free(shot);

    /* A window that came over it meanwhile is drawn again over it, as after any drawing in it (D253). */
    sap_rect    reach = window_reach(w);
    sap_window *drawn = p->draw_window;

    p->draw_window = w;
    host_draw_flush(p, reach.x, reach.y, reach.w, reach.h);
    p->draw_window = drawn;
    p->screen.clip = clip;

    if(reach.y < 18) draw_bar_strip(p);

    if(missed) sap_event_queue_redraw(p->program_events, window_content_area(w), w);
}

/** Advances the wobble of the window @p p drags, and puts it down when the button is up and it has settled. */
static void drag_tick(host_program *p)
{
    if(drag_image.p != p) return;

    int64_t now   = dos64_ticks();
    bool    moves = false;

    if(now - drag_image.stepped < WOBBLE_FRAME_MS) return;

    /* Frames missed for more than a moment are not made up for. */
    if(now - drag_image.stepped > 8 * WOBBLE_FRAME_MS) drag_image.stepped = now - WOBBLE_FRAME_MS;

    bool still = drag_image.across.lag == 0.0F && drag_image.across.speed == 0.0F && drag_image.down.lag == 0.0F &&
                 drag_image.down.speed == 0.0F;

    for(; now - drag_image.stepped >= WOBBLE_FRAME_MS; drag_image.stepped += WOBBLE_FRAME_MS)
    {
        moves = wobble_step(&drag_image.across);
        moves = wobble_step(&drag_image.down) || moves;
    }

    if(!moves && !drag_image.held)
        drag_settle();
    else if(!still)
        drag_show();
}

/** Before @p w is changed by anything but its drag: puts it down first. */
static void drag_end(const sap_window *w)
{
    if(drag_image.p && drag_image.w == w) drag_settle();
}

#define WINDOW_MIN_W 64  ///< The least width a window is sized to, by the mouse or the keyboard.
#define WINDOW_MIN_H 48  ///< The least height.

/** Handles a mouse event for the window manager: hit-tests the window parts, starts drags, queues close and
 *  scroll events (D402). Returns true when the event was consumed by the window manager. */
static bool window_event(host_program *p, const sap_event *e)
{
    /* Keyboard window controls (D402): Alt+F4 closes, Alt+F5 zooms, Alt+arrows moves, Alt+Shift+arrows sizes. */
    if(e->kind == SAP_EVENT_KEY && (e->modifiers & SAP_MOD_ALT))
    {
        sap_window *top = top_window();

        /* Only the window's own program may close, zoom or move it from the keyboard: a key routed past
         * a blocked program to the accessory it waits for must not act on the blocked one's window (D253). */
        if(!top || sap_window_is_plain(top) || sap_window_owner(top) != p) return false;

        drag_end(top);

        switch(e->key)
        {
            case 0x6B00:  /* Alt+F4: close. */
                queue_window_event(p, SAP_EVENT_CLOSED, top, (sap_rect){0, 0, 0, 0});
                return true;

            case 0x6C00:  /* Alt+F5: zoom. */
            {
                sap_rect before = window_reach(top);

                sap_window_zoom(top);
                sap_window_rewrap(top, &p->default_font);
                queue_window_event(p, SAP_EVENT_SIZED, top, (sap_rect){0, 0, 0, 0});
                window_changed(p, top, before);
                return true;
            }

            case 0x9800:  /* Alt+Up: move up. */
            case 0xA000:  /* Alt+Down: move down. */
            case 0x9B00:  /* Alt+Left: move left. */
            case 0x9D00:  /* Alt+Right: move right. */
            {
                sap_rect r = sap_window_rect(top), before = window_reach(top);
                int step = (e->modifiers & SAP_MOD_SHIFT) ? 16 : 1;
                int dx = 0, dy = 0;

                if(e->key == 0x9800) dy = -step;
                if(e->key == 0xA000) dy = step;
                if(e->key == 0x9B00) dx = -step;
                if(e->key == 0x9D00) dx = step;

                if(e->modifiers & SAP_MOD_SHIFT)
                {
                    /* No smaller than the mouse makes it: sized further, the window was a line nobody could
                     *  find again. */
                    int nw = r.w + dx < WINDOW_MIN_W ? WINDOW_MIN_W : r.w + dx;
                    int nh = r.h + dy < WINDOW_MIN_H ? WINDOW_MIN_H : r.h + dy;

                    sap_window_size(top, nw, nh);
                    sap_window_rewrap(top, &p->default_font);
                }
                else
                    sap_window_move(top, r.x + dx, r.y + dy);

                queue_window_event(p, (e->modifiers & SAP_MOD_SHIFT) ? SAP_EVENT_SIZED : SAP_EVENT_MOVED,
                                   top, (sap_rect){0, 0, 0, 0});
                window_changed(p, top, before);
                return true;
            }
        }

        return false;
    }

    if(e->kind != SAP_EVENT_MOUSE) return false;

    /* The button transitions are tracked here, not with the menu's state: this runs first on every
     * mouse event, so a drag it consumes still ends on its release (D253). */
    bool now_down   = (e->buttons & SAP_MOUSE_LEFT) != 0;
    bool is_press   = !p->win_was_down && now_down;
    bool is_release = p->win_was_down && !now_down;

    p->win_was_down = now_down;

    /* A window still settling is put down before anything else is pressed. */
    if(is_press && drag_image.p == p) drag_settle();

    /* An open menu takes the mouse: the window under it is not pressed (D404). */
    if(p->open_menu >= 0) return false;

    /* Continues a drag in progress. */
    if(p->drag_window && now_down)
    {
        int dx = e->x - p->drag_start_x, dy = e->y - p->drag_start_y;

        if(p->drag_part == SAP_PART_TITLE)
        {
            sap_rect before = window_reach(p->drag_window), old = sap_window_rect(p->drag_window);
            int      nx = p->drag_orig_x + dx, ny = p->drag_orig_y + dy;

            /* A press alone moves nothing: the drag begins with the first movement (D449). */
            if(nx == old.x && ny == old.y) return true;

            bool lifted = drag_image.p == p || drag_lift(p, p->drag_window);

            /* The program has to draw the window's content first. */
            if(!lifted && drag_must_wait(p, p->drag_window)) return true;

            sap_window_move(p->drag_window, nx, ny);

            if(lifted)
            {
                wobble_pull(&drag_image.across, nx - old.x);
                wobble_pull(&drag_image.down, ny - old.y);
                drag_show();
            }
            else
                window_changed(p, p->drag_window, before);
        }
        else if(p->drag_part == SAP_PART_SIZE)
        {
            int nw = p->drag_orig_w + dx, nh = p->drag_orig_h + dy;
            if(nw < WINDOW_MIN_W) nw = WINDOW_MIN_W;
            if(nh < WINDOW_MIN_H) nh = WINDOW_MIN_H;

            sap_rect before = window_reach(p->drag_window), old = sap_window_rect(p->drag_window);

            if(nw != old.w || nh != old.h)
            {
                sap_window_size(p->drag_window, nw, nh);
                sap_window_rewrap(p->drag_window, &p->default_font);
                window_changed(p, p->drag_window, before);
            }
        }
        else if(p->drag_part == SAP_PART_VSLIDER || p->drag_part == SAP_PART_HSLIDER)
        {
            /* Scroll bar drag (D402): converts the pointer's movement to a new first line. */
            bool vertical = p->drag_part == SAP_PART_VSLIDER;
            sap_scroll sc;

            if(vertical ? sap_window_get_vscroll(p->drag_window, &sc)
                        : sap_window_get_hscroll(p->drag_window, &sc))
            {
                sap_rect c = sap_window_content(p->drag_window);
                int track = vertical ? c.h - 2 * SAP_WIN_BOX : c.w - 2 * SAP_WIN_BOX;
                int pos = vertical ? dy : dx;

                /* The slider's original position plus the pointer's movement. */
                int slider_start, slider_len;
                sap_window_slider(track, sc, &slider_start, &slider_len);

                int new_start = p->drag_orig_x + pos;
                int new_first = sap_window_slider_first(track, sc, new_start);

                /* The program hears of each new line once, and not of the movement inside a line. */
                if(new_first != p->drag_first)
                {
                    p->drag_first = new_first;

                    if(vertical)
                        sap_window_set_vscroll_pos(p->drag_window, new_first);
                    else
                        sap_window_set_hscroll_pos(p->drag_window, new_first);

                    queue_window_event(p, SAP_EVENT_SCROLLED, p->drag_window,
                                       (sap_rect){p->drag_part, new_first, 0, 0});
                    draw_region(p, vertical ? vbar_area(p->drag_window) : hbar_area(p->drag_window));
                }
            }
        }

        return true;
    }

    /* Ends a drag. */
    if(p->drag_window && is_release)
    {
        sap_window *w = p->drag_window;
        int part = p->drag_part;
        p->drag_window = NULL;
        p->drag_part = SAP_PART_NONE;

        sap_rect now = sap_window_rect(w);

        /* A press that never moved leaves the window as it is (D449). */
        if(part == SAP_PART_TITLE && now.x == p->drag_orig_x && now.y == p->drag_orig_y && drag_image.p != p &&
           e->x == p->drag_start_x && e->y == p->drag_start_y)
            return true;

        /* The window goes on wobbling, and is put down when it has settled. */
        if(drag_image.p == p) drag_image.held = false;

        /* Let go before it could be lifted, it goes to where the pointer went. */
        if(part == SAP_PART_TITLE && drag_image.p != p)
        {
            sap_rect before = window_reach(w);

            sap_window_move(w, p->drag_orig_x + e->x - p->drag_start_x, p->drag_orig_y + e->y - p->drag_start_y);
            window_changed(p, w, before);
        }

        if(part == SAP_PART_TITLE)
            queue_window_event(p, SAP_EVENT_MOVED, w, (sap_rect){0, 0, 0, 0});
        else if(part == SAP_PART_SIZE)
            queue_window_event(p, SAP_EVENT_SIZED, w, (sap_rect){0, 0, 0, 0});
        else if(part == SAP_PART_VSLIDER || part == SAP_PART_HSLIDER)
        {
            /* The line the drag left the bar at, for a program that answered a move with an older one. */
            if(part == SAP_PART_VSLIDER)
                sap_window_set_vscroll_pos(w, p->drag_first);
            else
                sap_window_set_hscroll_pos(w, p->drag_first);

            queue_window_event(p, SAP_EVENT_SCROLLED, w, (sap_rect){part, p->drag_first, 0, 0});
        }

        return true;
    }

    if(!is_press) return false;

    /* A press: hit-tests the window at the point. */
    sap_window *w = sap_window_at(e->x, e->y);

    if(!w) return false;  /* The desktop: not consumed. */

    /* Only the window's own program may work its frame: a press routed past a blocked program to the
     * accessory it waits for must not drag or close the blocked one's window (D253). */
    if(sap_window_owner(w) != p) return false;

    /* A plain window has no frame to work: the press goes to its program as it is, and the window is
     * never topped — a plain window under the others, as the desktop is, stays under them (D402). */
    if(sap_window_is_plain(w)) return false;

    /* Tops the window. An icon's restore below sends the event with the restored rectangle instead. */
    if(sap_window_first() != w)
    {
        if(!sap_window_is_iconified(w)) queue_window_event(p, SAP_EVENT_TOPPED, w, (sap_rect){0, 0, 0, 0});
        raise_window(p, w);
    }

    sap_window_part part = sap_window_part_at(w, e->x, e->y);

    switch(part)
    {
        case SAP_PART_CLOSE:
            queue_window_event(p, SAP_EVENT_CLOSED, w, (sap_rect){0, 0, 0, 0});
            return true;

        case SAP_PART_FULL:
            /* The maximize box (D407): what Alt+F5 does — over the whole desktop, and back. */
        {
            sap_rect before = window_reach(w);

            sap_window_zoom(w);
            sap_window_rewrap(w, &p->default_font);
            queue_window_event(p, SAP_EVENT_SIZED, w, (sap_rect){0, 0, 0, 0});
            window_changed(p, w, before);
            return true;
        }

        case SAP_PART_MINIMIZE:
        {
            sap_window *active = top_window();
            sap_rect    before = window_reach(w);

            if(sap_window_is_iconified(w))
            {
                /* A press on the icon brings the window back to its rectangle (D407). Tell the owner after
                 * the restore, so the event carries that rectangle and not the icon's (D253). */
                sap_window_restore(w);
                queue_window_event(p, SAP_EVENT_TOPPED, w, (sap_rect){0, 0, 0, 0});
                forget_min_icon(w);
            }
            else
            {
                /* The minimize box hides the window into its icon at the desktop's bottom-right corner. */
                sap_rect icon = free_min_icon_rect();
                sap_window_iconify(w, icon);
                remember_min_icon(w);
            }

            window_changed(p, w, before);
            active_changed(p, active);
            return true;
        }

        case SAP_PART_TITLE:
        case SAP_PART_SIZE:
        {
            p->drag_window = w;
            p->drag_part = part;
            p->drag_start_x = e->x;
            p->drag_start_y = e->y;

            sap_rect wr = sap_window_rect(w);
            p->drag_orig_x = wr.x;
            p->drag_orig_y = wr.y;
            p->drag_orig_w = wr.w;
            p->drag_orig_h = wr.h;
            return true;
        }

        case SAP_PART_UP:
        case SAP_PART_DOWN:
        case SAP_PART_PAGE_UP:
        case SAP_PART_PAGE_DOWN:
        case SAP_PART_LEFT:
        case SAP_PART_RIGHT:
        case SAP_PART_PAGE_LEFT:
        case SAP_PART_PAGE_RIGHT:
        {
            /* A scroll arrow or page click (D402): the host moves the bar itself, as a slider drag does,
             * and tells the program the new first line. */
            bool vertical = part == SAP_PART_UP || part == SAP_PART_DOWN || part == SAP_PART_PAGE_UP ||
                            part == SAP_PART_PAGE_DOWN;
            sap_scroll sc;

            if(vertical ? sap_window_get_vscroll(w, &sc) : sap_window_get_hscroll(w, &sc))
            {
                int new_first = sap_scroll_step(sc, part);

                if(vertical)
                    sap_window_set_vscroll_pos(w, new_first);
                else
                    sap_window_set_hscroll_pos(w, new_first);

                queue_window_event(p, SAP_EVENT_SCROLLED, w, (sap_rect){part, new_first, 0, 0});
                draw_region(p, vertical ? vbar_area(w) : hbar_area(w));
            }

            return true;
        }

        case SAP_PART_VSLIDER:
        case SAP_PART_HSLIDER:
        {
            /* Starts a scroll bar drag (D402). */
            p->drag_window = w;
            p->drag_part = part;
            p->drag_start_x = e->x;
            p->drag_start_y = e->y;

            /* Stores the slider's current start position as the drag origin. */
            sap_scroll sc;
            bool vertical = part == SAP_PART_VSLIDER;

            if(vertical ? sap_window_get_vscroll(w, &sc) : sap_window_get_hscroll(w, &sc))
            {
                sap_rect c = sap_window_content(w);
                int track = vertical ? c.h - 2 * SAP_WIN_BOX : c.w - 2 * SAP_WIN_BOX;
                int slider_start, slider_len;
                sap_window_slider(track, sc, &slider_start, &slider_len);
                p->drag_orig_x = slider_start;
                p->drag_first  = sc.first;
            }
            else
            {
                p->drag_orig_x = 0;
                p->drag_first  = 0;
            }

            return true;
        }

        default:
            return false;  /* Content and other parts go to the program. */
    }
}

static void collect_focusable(sap_object *obj, sap_object **out, int *count, int max)
{
    for(sap_object *c = obj->child; c && *count < max; c = c->next)
    {
        if((c->flags & SAP_OBJ_FLAG_SELECTABLE) && !(c->state & SAP_OBJ_STATE_DISABLED) &&
           !(c->flags & SAP_OBJ_FLAG_HIDDEN))
            out[(*count)++] = c;
        collect_focusable(c, out, count, max);
    }
}

/** Whether @p obj can be chosen from the keyboard: neither hidden nor disabled. A hidden object's children are
 *  hidden too, so the searches below do not go into it. */
static bool dialog_can_choose(const sap_object *obj)
{
    return !(obj->state & SAP_OBJ_STATE_DISABLED) && !(obj->flags & SAP_OBJ_FLAG_HIDDEN);
}

static sap_object *find_default_button(sap_object *obj)
{
    for(sap_object *c = obj->child; c; c = c->next)
    {
        if(c->flags & SAP_OBJ_FLAG_HIDDEN) continue;
        if(c->kind == SAP_OBJ_BUTTON && (c->flags & SAP_OBJ_FLAG_DEFAULT) && dialog_can_choose(c))
            return c;
        sap_object *found = find_default_button(c);
        if(found) return found;
    }
    return NULL;
}

static sap_object *dialog_hit_test(sap_object *obj, int ox, int oy, int x, int y)
{
    if(obj->flags & SAP_OBJ_FLAG_HIDDEN) return NULL;

    int ax = ox + obj->x;
    int ay = oy + obj->y;

    for(sap_object *c = obj->child; c; c = c->next)
    {
        sap_object *found = dialog_hit_test(c, ax, ay, x, y);
        if(found) return found;
    }

    if((obj->flags & SAP_OBJ_FLAG_SELECTABLE) && !(obj->state & SAP_OBJ_STATE_DISABLED) &&
       x >= ax && y >= ay && x < ax + obj->w && y < ay + obj->h)
        return obj;

    return NULL;
}

static sap_object *find_parent(sap_object *root, sap_object *obj)
{
    for(sap_object *c = root->child; c; c = c->next)
    {
        if(c == obj) return root;
        sap_object *found = find_parent(c, obj);
        if(found) return found;
    }
    return NULL;
}

/** The enabled, shown button, check box or radio button whose label's underlined letter is @p letter,
 *  depth-first. */
static sap_object *dialog_mnemonic(sap_object *tree, char letter)
{
    for(sap_object *c = tree->child; c; c = c->next)
    {
        if(c->flags & SAP_OBJ_FLAG_HIDDEN) continue;
        if(c->text && (c->kind == SAP_OBJ_BUTTON || c->kind == SAP_OBJ_CHECK || c->kind == SAP_OBJ_RADIO) &&
           dialog_can_choose(c) && sap_mnemonic(c->text) == letter)
            return c;

        sap_object *found = dialog_mnemonic(c, letter);
        if(found) return found;
    }

    return NULL;
}

/** The enabled, shown button, check box or radio button whose key member is @p key, depth-first. */
static sap_object *dialog_key_object(sap_object *tree, uint16_t key)
{
    for(sap_object *c = tree->child; c; c = c->next)
    {
        if(c->flags & SAP_OBJ_FLAG_HIDDEN) continue;
        if(c->key && c->key == key &&
           (c->kind == SAP_OBJ_BUTTON || c->kind == SAP_OBJ_CHECK || c->kind == SAP_OBJ_RADIO) && dialog_can_choose(c))
            return c;

        sap_object *found = dialog_key_object(c, key);
        if(found) return found;
    }

    return NULL;
}

/** The enabled, shown button marked as the dialog's help with SAP_OBJ_FLAG_HELP, depth-first (D433). */
static sap_object *dialog_help_button(sap_object *tree)
{
    for(sap_object *c = tree->child; c; c = c->next)
    {
        if(c->flags & SAP_OBJ_FLAG_HIDDEN) continue;
        if(c->kind == SAP_OBJ_BUTTON && (c->flags & SAP_OBJ_FLAG_HELP) && dialog_can_choose(c))
            return c;

        sap_object *found = dialog_help_button(c);
        if(found) return found;
    }

    return NULL;
}

static void run_paint_callbacks(host_program *p, sap_object *obj, int ox, int oy)
{
    if(obj->flags & SAP_OBJ_FLAG_HIDDEN) return;

    int ax = ox + obj->x;
    int ay = oy + obj->y;

    if(obj->kind == SAP_OBJ_LIST && obj->value)
    {
        sap_list *l = (sap_list *)obj->value;

        if(l->paint)
        {
            int line_h = sap_list_line_h(l, p->default_font.height);
            int lines   = sap_list_line_count(obj->text);
            int visible = sap_list_visible(obj->h, line_h);
            int sb_w    = sap_list_scroll_w(lines, visible);

            for(int i = 0; i < visible && l->top + i < lines; i++)
            {
                int line = l->top + i;
                int lx   = ax + 2;
                int ly   = ay + 2 + i * line_h;

                /* The width without the scroll bar, so a painted line never runs under it (D430). */
                l->paint(lx, ly, obj->w - 4 - sb_w, line_h, line, l->paint_data);
            }
        }
    }

    for(sap_object *c = obj->child; c; c = c->next)
        run_paint_callbacks(p, c, ax, ay);
}

/** The height the title strip takes above a dialog's content box, 0 when the dialog has no title. */
static int dialog_title_h(host_program *p, sap_object *tree)
{
    return tree->text ? p->default_font.height + 6 : 0;
}

/** Where a dialog's parts are, in Sapphire pixels (D441). The frame holds the title strip, and under it the
 *  face: the dithered background ViewMAX 2 gives a dialog, with the white panel of the controls inset in it
 *  and the row of buttons under the panel, on the face. */
typedef struct
{
    sap_rect frame;   /* The frame: its outline, the title strip, the face and the bezel. */
    sap_rect outer;   /* What the dialog covers: the frame and its shadow's reach on every side. */
    sap_rect strip;   /* The title strip, its outline included; empty when the dialog has no title. */
    sap_rect panel;   /* The white panel, its outline included. */
    int      ox, oy;  /* Where the children's coordinates start. */
    int      row_y;   /* The y, in the tree, of the bottom row of buttons, or -1 when the dialog has none. */
    int      row_dy;  /* How far down the row is drawn from where the tree has it, to clear the panel. */
    bool     shadow;  /* The panel casts its shadow on the face: there is room for it above the row. */
} dialog_layout;

/** Whether @p c is a push button, which a tab is not. */
static bool dialog_is_push_button(const sap_object *c)
{
    return c->kind == SAP_OBJ_BUTTON && !(c->flags & (SAP_OBJ_FLAG_TAB | SAP_OBJ_FLAG_HIDDEN));
}

/** Whether @p c, a child of the dialog's root, is in the bottom row of buttons of @p l. */
static bool dialog_in_row(const dialog_layout *l, const sap_object *c)
{
    return l->row_y >= 0 && dialog_is_push_button(c) && c->y == l->row_y;
}

/** Lays a dialog out (D441). The tree's w and h are the box the program laid its children out in, which draw
 *  from its origin + 8 across and + 4 down and end at SAP_DIALOG_RIGHT(w) and SAP_DIALOG_BOTTOM(h) at most.
 *  The bottom row of buttons is the push buttons lowest in the tree, when nothing else reaches down beside
 *  them: the panel ends above it, and the row is drawn as much lower as the panel's edge and shadow need,
 *  so a program's own layout need not leave the room. A dialog too high for the screen gives up some of
 *  its face and the panel's shadow, to fit. */
static dialog_layout dialog_lay_out(host_program *p, sap_object *tree)
{
    enum { PAD = 4, FACE = 8, GAP_SHADOW = SAP_SHADOW + 4, GAP_PLAIN = 4 };

    dialog_layout l;
    int           scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int           sap_w = p->screen_width / scale, sap_h = p->screen_height / scale;
    int           w = tree->w > 0 ? tree->w : 320;
    int           h = tree->h > 0 ? tree->h : 200;
    int           title_h = dialog_title_h(p, tree);

    /* The bottom row: the push buttons with the greatest y, unless another child reaches below their top. */
    int row_y = -1, row_h = 0, content_bottom = 0;

    for(const sap_object *c = tree->child; c; c = c->next)
        if(dialog_is_push_button(c) && c->y > row_y) row_y = c->y;

    for(const sap_object *c = tree->child; c; c = c->next)
    {
        if(c->flags & SAP_OBJ_FLAG_HIDDEN) continue;

        if(dialog_is_push_button(c) && c->y == row_y)
        {
            if(c->h > row_h) row_h = c->h;
            continue;
        }

        if(c->y + c->h > content_bottom) content_bottom = c->y + c->h;
    }

    if(row_y >= 0 && content_bottom > row_y) row_y = -1;

    l.row_y = row_y;

    /* The heights, from the top down: the frame's outline, the face over the title strip and the strip, when
     * the dialog has a title, the face, the panel around the content, and either the gap, the row and the
     * face under it, or the face under the panel. The strip is inset in the face, as ViewMAX 2's (D443). */
    enum { ABOVE = 4, SIDE = 3 };

    int above = title_h ? ABOVE : 0, top = FACE, gap = GAP_SHADOW, under = FACE;
    int content_h = row_y >= 0 ? content_bottom : SAP_DIALOG_BOTTOM(h);
    int panel_h   = 1 + PAD + content_h + PAD + 1;
    int fixed     = (title_h ? SAP_WIN_BORDER_TL + title_h : 0) + panel_h + (row_y >= 0 ? row_h : 0) +
                    SAP_WIN_BORDER_BR;
    int over      = fixed + above + top + (row_y >= 0 ? gap : 0) + under - sap_h;

    /* A dialog too high for the screen gives up, in this order and only as far as it must: the face between
     * the strip and the panel, down to 2 pixels, the face over the strip, down to 1, the panel's shadow,
     * and half the face under the buttons. */
    if(over > 0)
    {
        int cut = over < top - 2 ? over : top - 2;

        top  -= cut;
        over -= cut;
    }

    if(over > 0 && above > 1)
    {
        int cut = over < above - 1 ? over : above - 1;

        above -= cut;
        over  -= cut;
    }

    if(over > 0 && row_y >= 0)
    {
        over -= gap - GAP_PLAIN;
        gap   = GAP_PLAIN;
    }

    if(over > 0)
    {
        int cut = over < under / 2 ? over : under / 2;

        under -= cut;
    }

    int frame_h = fixed + above + top + (row_y >= 0 ? gap : 0) + under;
    int panel_w = 1 + PAD + SAP_DIALOG_RIGHT(w) + PAD + 1;
    int frame_w = SAP_WIN_BORDER_TL + FACE + panel_w + FACE + SAP_WIN_BORDER_BR;
    int head    = title_h ? SAP_WIN_BORDER_TL + above + title_h : 0;

    l.frame = (sap_rect){(sap_w - frame_w) / 2, (sap_h - frame_h) / 2, frame_w, frame_h};
    l.outer = (sap_rect){l.frame.x - 4, l.frame.y - 4, frame_w + 8, frame_h + 8};
    l.strip = title_h ? (sap_rect){l.frame.x + SAP_WIN_BORDER_TL + SIDE, l.frame.y + SAP_WIN_BORDER_TL + above,
                                   frame_w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR - 2 * SIDE, title_h}
                      : (sap_rect){0, 0, 0, 0};
    l.panel = (sap_rect){l.frame.x + SAP_WIN_BORDER_TL + FACE, l.frame.y + head + top, panel_w, panel_h};
    l.ox    = l.panel.x + 1 + PAD;
    l.oy    = l.panel.y + 1 + PAD;
    l.shadow = gap == GAP_SHADOW || row_y < 0;
    l.row_dy = row_y >= 0 ? content_bottom + PAD + 1 + gap - row_y : 0;

    return l;
}

/** The rectangle a dialog covers, in Sapphire pixels: its frame and its shadow's reach. */
static sap_rect dialog_rect(host_program *p, sap_object *tree)
{
    return dialog_lay_out(p, tree).outer;
}

/** Brings every list's first shown line within its lines: a program that set it from the selection alone left the
 *  lines above out of a list that showed them all, with no scroll bar to reach them. */
static void dialog_settle_lists(host_program *p, sap_object *obj)
{
    if(obj->kind == SAP_OBJ_LIST && obj->value)
    {
        sap_list *l       = (sap_list *)obj->value;
        int       line_h  = sap_list_line_h(l, p->default_font.height);
        int       lines   = sap_list_line_count(obj->text);
        int       visible = sap_list_visible(obj->h, line_h);
        int       last    = lines > visible ? lines - visible : 0;

        if(l->top > last) l->top = last;
        if(l->top < 0) l->top = 0;
    }

    for(sap_object *c = obj->child; c; c = c->next) dialog_settle_lists(p, c);
}

static sap_rect dialog_draw(host_program *p, sap_object *tree)
{
    dialog_settle_lists(p, tree);

    dialog_layout l             = dialog_lay_out(p, tree);
    sap_rect      outer         = l.outer;
    sap_rect      display_outer = to_display_rect(p, outer);
    sap_rect      frame         = l.frame;

    /* The drop shadow first, over what is beneath, then the face and the frame: a black outline all
     * around, with the dark bezel inside it on the bottom and right edges only — a light bezel on the top
     * and left read as a gap between the outline and the title strip, so those edges are just the outline
     * (D435). The save dialog_run took covers the shadow: its rect margins the frame by 4 pixels, exactly
     * SAP_SHADOW's reach. The face is the theme's, the dithered background ViewMAX 2 gives a dialog (D441). */
    sap_draw_shadow(canvas(p), frame, SAP_SHADOW, SAP_BLACK);
    sap_draw_pattern_fill(canvas(p), frame, &p->theme.face_pattern, p->theme.face_fg, p->theme.face_bg);
    sap_draw_frame(canvas(p), frame, 1, p->theme.text);
    sap_draw_fill(canvas(p),
                  (sap_rect){frame.x + 1, frame.y + frame.h - SAP_WIN_BORDER_BR, frame.w - 2,
                             SAP_WIN_BORDER_BR - 1},
                  p->theme.shadow);
    sap_draw_fill(canvas(p),
                  (sap_rect){frame.x + frame.w - SAP_WIN_BORDER_BR, frame.y + 1, SAP_WIN_BORDER_BR - 1,
                             frame.h - 2},
                  p->theme.shadow);

    if(tree->text)
    {
        char   text[128];
        int    underline;
        size_t n = sap_label(tree->text, text, sizeof(text), &underline);
        int    tw = 0;

        sap_font_measure(&p->default_font, text, n, &tw, NULL);
        int tx = frame.x + (frame.w - tw) / 2;

        /* The strip is inset in the face, as ViewMAX 2's: a box in a black outline, clear of the frame's
         * borders on every side, filled with the theme's title pattern. The title stands in a paper box as
         * high as the strip's inside, 8 pixels of paper each side of the text, in the theme's text colour:
         * black on white, as a window's title (D428, D443). */
        sap_rect inside = {l.strip.x + 1, l.strip.y + 1, l.strip.w - 2, l.strip.h - 2};
        int      box_w  = tw + 16;

        if(box_w > inside.w - 8) box_w = inside.w - 8;
        if(box_w < 0) box_w = 0;

        sap_draw_pattern_fill(canvas(p), inside, &p->theme.title_pattern, p->theme.title_fg, p->theme.title_bg);
        sap_draw_frame(canvas(p), l.strip, 1, p->theme.text);
        sap_draw_fill(canvas(p), (sap_rect){frame.x + (frame.w - box_w) / 2, inside.y, box_w, inside.h},
                      p->theme.paper);
        sap_draw_text(canvas(p), &p->default_font, tx, inside.y + (inside.h - p->default_font.height) / 2, text, n,
                      p->theme.text, (sap_colour){0, 0, 0, 0});
    }

    /* The white panel the controls stand in, inset in the face, in a black outline, casting its shadow on
     * the face when there is the room (D441). */
    if(l.shadow) sap_draw_shadow(canvas(p), l.panel, SAP_SHADOW, SAP_BLACK);

    sap_draw_fill(canvas(p), l.panel, p->theme.paper);
    sap_draw_frame(canvas(p), l.panel, 1, p->theme.text);

    /* The children draw from the layout's origin, the bottom row of buttons as much lower as the layout
     * says (D402, D441). */
    for(sap_object *c = tree->child; c; c = c->next)
        sap_tree_draw(canvas(p), &p->default_font, &p->theme, c, l.ox, l.oy + (dialog_in_row(&l, c) ? l.row_dy : 0));

    for(sap_object *c = tree->child; c; c = c->next)
        run_paint_callbacks(p, c, l.ox, l.oy + (dialog_in_row(&l, c) ? l.row_dy : 0));

    if(p->dialog_decor) p->dialog_decor(p, (sap_rect){l.ox, l.oy, 0, 0}, p->dialog_decor_ctx);

    dos64_rect area = {(uint16_t)display_outer.y, (uint16_t)display_outer.x,
                       (uint16_t)(display_outer.y + display_outer.h - 1),
                       (uint16_t)(display_outer.x + display_outer.w - 1)};
    present(p, &area);

    return outer;
}

static sap_object *dialog_next_focus(sap_object *tree, sap_object *from, int step)
{
    sap_object *controls[128];
    int         count = 0;

    collect_focusable(tree, controls, &count, 128);

    if(count == 0) return NULL;

    int idx = -1;
    for(int i = 0; i < count; i++)
        if(controls[i] == from) { idx = i; break; }

    for(int i = 1; i <= count; i++)
    {
        int at = ((idx + step * i) % count + count) % count;
        if(controls[at] != from) return controls[at];
    }

    return from;
}

/** The control a dialog starts on: the first selectable one flagged SAP_OBJ_FLAG_FOCUS_FIRST, else the first
 *  selectable one. */
static sap_object *dialog_first_focus(sap_object *tree)
{
    sap_object *controls[128];
    int         count = 0;

    collect_focusable(tree, controls, &count, 128);

    for(int i = 0; i < count; i++)
        if(controls[i]->flags & SAP_OBJ_FLAG_FOCUS_FIRST) return controls[i];

    return count ? controls[0] : NULL;
}

/** Where an arrow key takes the focus from @p focus: 1 to the next control for Down and Right, -1 to the one
 *  before for Up and Left, and 0 when the key is no arrow or the control has its own use for it: a field and a
 *  combo box that is typed in move their cursor with Left and Right, a list and a combo box go from line to
 *  line with Up and Down. */
static int dialog_arrow_step(const sap_object *focus, uint16_t key)
{
    bool across = key == 0x4B00 || key == 0x4D00;
    bool down   = key == 0x4800 || key == 0x5000;

    if(!across && !down) return 0;

    if(focus && focus->value)
    {
        bool typed = focus->kind == SAP_OBJ_FIELD ||
                     (focus->kind == SAP_OBJ_COMBO && (focus->flags & SAP_OBJ_FLAG_EDITABLE));
        bool lines = focus->kind == SAP_OBJ_LIST || focus->kind == SAP_OBJ_COMBO;

        if((across && typed) || (down && lines)) return 0;
    }

    return key == 0x5000 || key == 0x4D00 ? 1 : -1;
}

/** Where @p obj is in the dialog, in Sapphire pixels, as dialog_draw draws it: found from @p at, an object
 *  whose parent's origin is @p ox, @p oy. */
static bool dialog_object_origin(sap_object *at, const sap_object *obj, int ox, int oy, int *x, int *y)
{
    if(at == obj)
    {
        *x = ox + at->x;
        *y = oy + at->y;
        return true;
    }

    for(sap_object *c = at->child; c; c = c->next)
        if(dialog_object_origin(c, obj, ox + at->x, oy + at->y, x, y)) return true;

    return false;
}

/** The rectangle of @p obj, a control of the dialog @p tree, in Sapphire pixels; empty when it is not in it. */
static sap_rect dialog_object_rect(host_program *p, sap_object *tree, const sap_object *obj)
{
    dialog_layout lay = dialog_lay_out(p, tree);
    int           x, y;

    for(sap_object *c = tree->child; c; c = c->next)
        if(dialog_object_origin(c, obj, lay.ox, lay.oy + (dialog_in_row(&lay, c) ? lay.row_dy : 0), &x, &y))
            return (sap_rect){x, y, obj->w, obj->h};

    return (sap_rect){0, 0, 0, 0};
}

/** Whether a key drops a combo box's list (D490): F4, Alt+Down, and Space when the box is not typed in. */
static bool combo_drop_key(const sap_object *obj, const sap_event *e)
{
    if(e->key == 0x3E00) return true;
    if((e->modifiers & SAP_MOD_ALT) && (e->key == 0xA000 || e->key == 0x5000)) return true;

    return e->key == 0x3920 && !(obj->flags & SAP_OBJ_FLAG_EDITABLE);
}

/** Drops the list of the combo box @p obj, at @p control on the screen, and works it until a line is chosen
 *  or it is closed (D490). The list is the host's, over the dialog and whatever is around it: what it covers
 *  is saved and put back, as under a pull-down menu. The pointer marks the line it is over and chooses it
 *  when the button comes up there, so a press on the box, a drag and a release choose as two clicks do; a
 *  press outside the list closes it and is not the dialog's. Up, Down, Page Up, Page Down, Home and End move
 *  the mark, Enter chooses the marked line, and Esc, Tab, F4 and Alt+Up close the list with nothing chosen. */
static void dialog_combo_drop(host_program *p, sap_object *obj, sap_rect control)
{
    sap_combo *c = (sap_combo *)obj->value;

    if(!c || !obj->text || control.w <= 0) return;

    bool editable = (obj->flags & SAP_OBJ_FLAG_EDITABLE) != 0;
    int  scale    = p->screen.scale > 1 ? p->screen.scale : 1;
    int  line_h   = p->default_font.height > 0 ? p->default_font.height : 1;
    int  lines    = sap_list_line_count(obj->text);
    int  visible  = sap_combo_visible(c, lines);
    int  last     = lines > visible ? lines - visible : 0;

    sap_rect r   = sap_combo_drop_rect(control, visible, line_h, p->screen_height / scale);
    sap_rect bar = sap_combo_drop_bar(r, lines, line_h);

    /* Opens with the chosen line marked and in sight. */
    int mark = c->selected >= 0 && c->selected < lines ? c->selected : -1;
    int top  = mark >= visible ? mark - visible + 1 : 0;

    void *save = host_draw_save(p, r.x, r.y, r.w, r.h);

    sap_rect   display = to_display_rect(p, r);
    dos64_rect area    = {(uint16_t)display.y, (uint16_t)display.x, (uint16_t)(display.y + display.h - 1),
                          (uint16_t)(display.x + display.w - 1)};

    bool open     = true;
    bool redraw   = true;
    bool was_down = p->win_was_down;

    while(open)
    {
        if(redraw)
        {
            sap_combo_drop_draw(canvas(p), &p->default_font, &p->theme, r, obj->text, top, mark);
            present(p, &area);
            redraw = false;
        }

        host_input_poll(p, 100);

        sap_event e;

        while(open && !sap_event_queue_empty(p->hw_events))
        {
            sap_event_queue_next(p->hw_events, &e);

            if(e.kind == SAP_EVENT_KEY)
            {
                int to = mark;

                if(e.key == 0x1C0D || e.key == 0xE00D)  /* Enter chooses the marked line. */
                {
                    if(mark >= 0) sap_combo_select(c, obj->text, mark, editable);
                    open = false;
                }
                else if(e.key == 0x011B || e.key == 0x0F09 || e.key == 0x0F00 || e.key == 0x3E00 ||
                        ((e.modifiers & SAP_MOD_ALT) && (e.key == 0x9800 || e.key == 0x4800)))
                    open = false;  /* Esc, Tab, Shift+Tab, F4, Alt+Up. */
                else if(e.key == 0x4800) to = mark > 0 ? mark - 1 : 0;                   /* Up. */
                else if(e.key == 0x5000) to = mark < lines - 1 ? mark + 1 : lines - 1;   /* Down. */
                else if(e.key == 0x4900) to = mark > visible ? mark - visible : 0;       /* Page Up. */
                else if(e.key == 0x5100)                                                 /* Page Down. */
                    to = mark + visible < lines ? (mark < 0 ? 0 : mark) + visible : lines - 1;
                else if(e.key == 0x4700) to = 0;                                         /* Home. */
                else if(e.key == 0x4F00) to = lines - 1;                                 /* End. */

                if(open && to != mark)
                {
                    mark = to;
                    if(mark < top) top = mark;
                    if(mark >= top + visible) top = mark - visible + 1;
                    redraw = true;
                }
            }
            else if(e.kind == SAP_EVENT_MOUSE)
            {
                /* The hardware gives display pixels; the list is in Sapphire pixels (D269). */
                int  x = e.x / scale, y = e.y / scale;
                bool now_down = (e.buttons & SAP_MOUSE_LEFT) != 0;
                bool press    = !was_down && now_down;
                bool release  = was_down && !now_down;

                was_down        = now_down;
                p->win_was_down = now_down;

                int line = sap_combo_drop_at(r, lines, top, line_h, x, y);

                if(line >= 0 && line != mark)
                {
                    mark   = line;
                    redraw = true;
                }

                if(release && line >= 0)
                {
                    sap_combo_select(c, obj->text, line, editable);
                    open = false;
                }
                else if(press && bar.w > 0 && sap_rect_contains(bar, x, y))
                {
                    /* The scroll bar: the arrows step and the track pages, as a list's bar does (D430). */
                    sap_scroll scroll = {lines, visible, top};

                    top = sap_scroll_step(scroll, sap_vscrollbar_part_at(bar, scroll, y));
                    if(top > last) top = last;
                    if(top < 0) top = 0;
                    redraw = true;
                }
                else if(press && !sap_rect_contains(r, x, y))
                    open = false;
            }
        }
    }

    if(save)
    {
        host_draw_restore(p, save, r.x, r.y, r.w, r.h);
        host_draw_save_free(p, save);
    }

    present(p, &area);
}

static int dialog_run(host_program *p, sap_object *tree)
{
    /* A modal dialog captures every event while it runs (D253). */
    p->modal_depth++;

    /* It opens over the windows as they are, not over one still settling (D450). */
    drag_settle();

    /* Saves what the dialog covers once, before the first draw, into the scratch buffer grown to the
     * dialog's size, so closing puts back what was under it whatever the dialog's size (D402). */
    sap_rect outer         = dialog_rect(p, tree);
    sap_rect display_outer = to_display_rect(p, outer);
    int     bpp            = p->screen.format == SAP_PIXEL_RGBA ? 4 : 1;
    bool    saved          = false;

    if(display_outer.w > 0 && display_outer.h > 0)
    {
        size_t need = sap_draw_save_size(display_outer, bpp);

        if(need > p->saved_capacity)
        {
            uint8_t *bigger = realloc(p->saved, need);

            if(bigger)
            {
                p->saved          = bigger;
                p->saved_capacity = need;
            }
        }

        if(need <= p->saved_capacity)
        {
            uncover(p);
            sap_draw_save(&p->screen, display_outer, p->saved, bpp);
            saved = true;
        }
    }

    /* The first focus is set before the first draw, so its indicator (the field's cursor, a control's
     * dotted ring, D424) shows at once and not only after the first event. */
    sap_object *focus = dialog_first_focus(tree);

    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;

    dialog_draw(p, tree);

    int result = -2;
    /* Starts with the window manager's current state: a dialog opened by a button press must not treat the
     * still-held button as a new press in its first event loop (D253). */
    bool was_down = p->win_was_down;

    while(result == -2)
    {
        host_input_poll(p, 100);

        int scale = p->screen.scale > 1 ? p->screen.scale : 1;

        sap_event e;
        while(!sap_event_queue_empty(p->hw_events) && result == -2)
        {
            sap_event_queue_next(p->hw_events, &e);

            /* The hardware gives display pixels; dialogs work in Sapphire pixels (D269). */
            if(e.kind == SAP_EVENT_MOUSE && scale > 1)
            {
                e.x /= scale;
                e.y /= scale;
            }

            /* Keeps the window manager's button state true across the modal, which bypasses it (D253). */
            if(e.kind == SAP_EVENT_MOUSE) p->win_was_down = (e.buttons & SAP_MOUSE_LEFT) != 0;

            if(e.kind == SAP_EVENT_KEY)
            {
                if(e.key == 0x011B)  /* Escape */
                {
                    result = -1;
                }
                else if(e.key == 0x0F09)  /* Tab */
                {
                    if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                    focus = dialog_next_focus(tree, focus, 1);
                    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;
                    dialog_draw(p, tree);
                }
                else if(e.key == 0x0F00)  /* Shift+Tab */
                {
                    if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                    focus = dialog_next_focus(tree, focus, -1);
                    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;
                    dialog_draw(p, tree);
                }
                else if(dialog_arrow_step(focus, e.key) != 0)  /* An arrow the control has no use for */
                {
                    int step = dialog_arrow_step(focus, e.key);

                    if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                    focus = dialog_next_focus(tree, focus, step);
                    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;
                    dialog_draw(p, tree);
                }
                else if(e.key == 0x1C0D || e.key == 0xE00D)  /* Enter */
                {
                    sap_object *def    = find_default_button(tree);
                    sap_object *target = def ? def : focus;

                    if(target && target->kind == SAP_OBJ_BUTTON)
                        result = (int)target->value;
                    else if(target && (target->flags & SAP_OBJ_FLAG_EXIT))
                        result = (int)target->value;
                    else if(target && target->kind == SAP_OBJ_LIST && target->value)
                    {
                        sap_list *l = (sap_list *)target->value;
                        if(l->selected >= 0 && def) result = (int)def->value;
                    }
                }
                else if(e.key == 0x3920 && focus && (focus->kind == SAP_OBJ_BUTTON || focus->kind == SAP_OBJ_CHECK ||
                                                     focus->kind == SAP_OBJ_RADIO))  /* Space */
                {
                    if(focus->kind == SAP_OBJ_BUTTON)
                        result = (int)focus->value;
                    else if(focus->kind == SAP_OBJ_CHECK)
                        focus->state ^= SAP_OBJ_STATE_CHECKED;
                    else if(focus->kind == SAP_OBJ_RADIO)
                    {
                        sap_object *parent = find_parent(tree, focus);
                        if(parent)
                            sap_radio_select(parent, focus);
                        else
                            focus->state |= SAP_OBJ_STATE_CHECKED;
                    }

                    if(result == -2) dialog_draw(p, tree);
                }
                else if(dialog_key_object(tree, e.key) || sap_alt_letter(e.key, e.modifiers) ||
                        e.key == 0x3B00)  /* a control's key, Alt+letter, F1 */
                {
                    /* A control's own key works it; an Alt+letter works the control with that underlined
                     * letter; F1 works the button marked as the dialog's help (D433), or the one underlined H
                     * (D418). */
                    char        letter = sap_alt_letter(e.key, e.modifiers);
                    sap_object *target = dialog_key_object(tree, e.key);

                    if(!target) target = letter ? dialog_mnemonic(tree, letter) : dialog_help_button(tree);

                    if(!target && !letter) target = dialog_mnemonic(tree, 'H');

                    if(target)
                    {
                        if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                        focus = target;
                        focus->state |= SAP_OBJ_STATE_FOCUSED;

                        if(target->kind == SAP_OBJ_BUTTON)
                            result = (int)target->value;
                        else if(target->kind == SAP_OBJ_CHECK)
                            target->state ^= SAP_OBJ_STATE_CHECKED;
                        else if(target->kind == SAP_OBJ_RADIO)
                        {
                            sap_object *parent = find_parent(tree, target);
                            if(parent)
                                sap_radio_select(parent, target);
                            else
                                target->state |= SAP_OBJ_STATE_CHECKED;
                        }

                        if(result == -2) dialog_draw(p, tree);
                    }
                }
                else if(focus && focus->kind == SAP_OBJ_COMBO && focus->value)
                {
                    /* A combo box (D490): its keys drop the list, which the host works until it closes;
                     * the others choose a line or edit its text. */
                    if(combo_drop_key(focus, &e))
                    {
                        dialog_combo_drop(p, focus, dialog_object_rect(p, tree, focus));
                        was_down = p->win_was_down;
                        dialog_draw(p, tree);
                    }
                    else if(sap_combo_key((sap_combo *)focus->value, focus->text,
                                          (focus->flags & SAP_OBJ_FLAG_EDITABLE) != 0, e.key, e.modifiers))
                        dialog_draw(p, tree);
                }
                else if(focus && focus->kind == SAP_OBJ_FIELD && focus->value)
                {
                    sap_field *f = (sap_field *)focus->value;
                    if(sap_field_key(f, e.key, e.modifiers))
                        dialog_draw(p, tree);
                }
                else if(focus && focus->kind == SAP_OBJ_LIST && focus->value)
                {
                    sap_list *l     = (sap_list *)focus->value;
                    int       lines = sap_list_line_count(focus->text);
                    /* The list's lines are its own line_h apart when set, the font's height otherwise (D413). */
                    int       line_h = sap_list_line_h(l, p->default_font.height);
                    int       visible = sap_list_visible(focus->h, line_h);
                    bool      redraw  = false;

                    if(e.key == 0x4800 && l->selected > 0)
                    {
                        l->selected--;
                        if(l->selected < l->top) l->top = l->selected;
                        redraw = true;
                    }
                    else if(e.key == 0x5000 && l->selected < lines - 1)
                    {
                        l->selected++;
                        if(l->selected >= l->top + visible) l->top = l->selected - visible + 1;
                        redraw = true;
                    }

                    if(redraw) dialog_draw(p, tree);
                }
            }
            else if(e.kind == SAP_EVENT_MOUSE)
            {
                bool now_down = (e.buttons & SAP_MOUSE_LEFT) != 0;
                bool is_press = !was_down && now_down;
                was_down = now_down;

                if(is_press)
                {
                    /* The children are where dialog_draw draws them: from the layout's origin, the bottom
                     * row of buttons lower (D441). */
                    dialog_layout lay = dialog_lay_out(p, tree);
                    sap_object   *hit = NULL;
                    int           ox = lay.ox, oy = lay.oy;

                    for(sap_object *c = tree->child; c && !hit; c = c->next)
                        hit = dialog_hit_test(c, ox, oy + (dialog_in_row(&lay, c) ? lay.row_dy : 0), e.x, e.y);

                    if(hit)
                    {
                        if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                        focus = hit;
                        focus->state |= SAP_OBJ_STATE_FOCUSED;

                        if(hit->kind == SAP_OBJ_BUTTON)
                            result = (int)hit->value;
                        else if(hit->kind == SAP_OBJ_CHECK)
                            hit->state ^= SAP_OBJ_STATE_CHECKED;
                        else if(hit->kind == SAP_OBJ_RADIO)
                        {
                            sap_object *parent = find_parent(tree, hit);
                            if(parent)
                                sap_radio_select(parent, hit);
                            else
                                hit->state |= SAP_OBJ_STATE_CHECKED;
                        }
                        else if(hit->kind == SAP_OBJ_COMBO && hit->value)
                        {
                            /* A press on a combo box drops its list: anywhere on one that only chooses,
                             * on the button of one that is typed in, whose well takes the focus (D490). */
                            sap_rect control = dialog_object_rect(p, tree, hit);

                            if(!(hit->flags & SAP_OBJ_FLAG_EDITABLE) ||
                               e.x >= control.x + control.w - SAP_COMBO_BUTTON_W)
                            {
                                dialog_draw(p, tree);
                                dialog_combo_drop(p, hit, control);
                                was_down = p->win_was_down;
                            }
                        }
                        else if(hit->kind == SAP_OBJ_LIST && hit->value)
                        {
                            sap_list *l      = (sap_list *)hit->value;
                            int       rel_x  = e.x - (ox + hit->x);
                            int       rel_y  = e.y - (oy + hit->y);
                            int       line_h = sap_list_line_h(l, p->default_font.height);
                            int       lines   = sap_list_line_count(hit->text);
                            int       visible = sap_list_visible(hit->h, line_h);
                            int       sb_w    = sap_list_scroll_w(lines, visible);

                            if(sb_w > 0 && rel_x >= hit->w - 2 - sb_w && rel_y >= 2 && rel_y < hit->h - 2)
                            {
                                /* The scroll bar: the arrows step and the track pages, as a window's bar
                                 * does (D430); the slider itself does not drag on a click. */
                                sap_rect bar = {0, 2, sb_w, hit->h - 4};
                                sap_scroll scroll = {lines, visible, l->top};

                                l->top = sap_scroll_step(scroll, sap_vscrollbar_part_at(bar, scroll, rel_y));
                            }
                            else
                            {
                                int line = l->top + (rel_y - 2) / line_h;

                                /* Clamp the click to the visible rows: the frame and a partial row at the
                                 * bottom select the nearest visible line, never one scrolled out of view
                                 * (D413). */
                                if(line < l->top) line = l->top;
                                if(line >= l->top + visible) line = l->top + visible - 1;
                                if(line >= lines) line = lines - 1;

                                if(line >= 0 && line < lines)
                                    l->selected = line;
                            }
                        }

                        if(result == -2) dialog_draw(p, tree);
                    }
                }
            }
        }
    }

    if(saved)
    {
        uncover(p);
        sap_draw_restore(&p->screen, display_outer, p->saved, bpp);
    }

    dos64_rect area = {(uint16_t)display_outer.y, (uint16_t)display_outer.x,
                       (uint16_t)(display_outer.y + display_outer.h - 1),
                       (uint16_t)(display_outer.x + display_outer.w - 1)};
    present(p, &area);

    p->modal_depth--;

    return result;
}

/* ----- Events. */

void host_event_wait(host_program *p, int *kind, void **window, int *x, int *y, uint8_t *buttons, uint16_t *key,
                     uint8_t *modifiers, int *rx, int *ry, int *rw, int *rh, int *command, int *timer_id, void **data,
                     int *data_size, unsigned milliseconds)
{
    *kind      = SAP_EVENT_NONE;
    *data      = NULL;
    *data_size = 0;

    /* The data of the message the last event carried lasts until the program waits again (D402). */
    messages_free(&p->message_held);

    int64_t deadline = dos64_ticks() + milliseconds;

    /* What a redraw asked for is drawn once the program waits again after another event, or waits on: one that
     * draws only when no more redraws come takes them first with a wait of no length (D449). */
    if(!p->redraw_given) p->redraw_owed = false;

    p->redraw_given = false;

    for(bool first = true;; first = false)
    {
        if(!first) p->redraw_owed = false;

        /* Resets the draw clip: the program sets its own after this returns (D402). */
        if(p->draw_window) host_draw_clear_window(p);
        else sap_surface_unclip(&p->screen);

        /* The pull-down the program was told of is drawn now, from the items it has brought up to date (D528). */
        if(first && p->menu_announced)
        {
            p->menu_announced = false;

            if(p->menu_owed)
            {
                p->menu_owed = false;
                if(p->open_menu >= 0) draw_menu(p);
            }
        }

        /* Delivers queued inter-program messages (D402). */
        if(p->messages) deliver_messages(p);

        /* Advances the wobble of a window being dragged (D450). */
        drag_tick(p);

        /* Fires any timers whose time has come (D404). */
        {
            int64_t now = dos64_ticks();

            for(struct host_timer *t = p->timers; t; t = t->next)
            {
                if(now >= t->next_fire)
                {
                    sap_event te = {0};
                    te.kind     = SAP_EVENT_TIMER;
                    te.timer_id = t->id;
                    sap_event_queue_push(p->program_events, &te);
                    t->next_fire = now + t->interval_ms;
                }
            }
        }

        /* Polls the hardware; the router feeds each event to the program it is for (D253). */
        host_input_poll(p, 0);

        /* The pointer's position, whatever coroutine saw it last (D253). */
        p->mouse_x = host_mouse_x;
        p->mouse_y = host_mouse_y;

        int scale = p->screen.scale > 1 ? p->screen.scale : 1;

        sap_event e;
        while(!sap_event_queue_empty(p->hw_events))
        {
            sap_event_queue_next(p->hw_events, &e);

            /* The hardware gives display pixels; programs and menus work in Sapphire pixels (D269). */
            if(e.kind == SAP_EVENT_MOUSE && scale > 1)
            {
                e.x /= scale;
                e.y /= scale;
            }

            /* The window manager gets first pick: close boxes, title drags, scroll bars (D402). */
            if(!window_event(p, &e) && !menu_event(p, &e))
            {
                if(e.kind == SAP_EVENT_KEY)
                    sap_event_queue_key(p->program_events, e.key, e.modifiers, e.x, e.y);
                else if(e.kind == SAP_EVENT_MOUSE)
                    sap_event_queue_move(p->program_events, e.x, e.y, e.buttons, e.modifiers);
            }
        }

        /* Detects the pointer entering or leaving one of this program's windows (D404, D253). */
        {
            sap_window *under = sap_window_at(p->mouse_x, p->mouse_y);

            /* An icon is the host's chrome, not a window the program enters (D407). */
            if(under && (sap_window_owner(under) != p || sap_window_is_iconified(under))) under = NULL;

            if(under != p->mouse_window)
            {
                if(p->mouse_window && sap_window_owner(p->mouse_window) == p)
                {
                    sap_event le = {0};
                    le.kind   = SAP_EVENT_LEAVE;
                    le.window = p->mouse_window;
                    le.x      = p->mouse_x;
                    le.y      = p->mouse_y;
                    sap_event_queue_push(p->program_events, &le);
                }

                if(under)
                {
                    sap_event en = {0};
                    en.kind   = SAP_EVENT_ENTER;
                    en.window = under;
                    en.x      = p->mouse_x;
                    en.y      = p->mouse_y;
                    sap_event_queue_push(p->program_events, &en);
                }

                p->mouse_window = under;
            }
        }

        /* Take the next event for the program. */
        if(!sap_event_queue_empty(p->program_events))
        {
            sap_event_queue_next(p->program_events, &e);

            /* A mouse event names the window the pointer is over, when it is this program's, so the
             * program knows which of its windows the event is for (D253). */
            if(e.kind == SAP_EVENT_MOUSE)
            {
                sap_window *over = sap_window_at(e.x, e.y);

                e.window = (over && sap_window_owner(over) == p) ? over : NULL;
            }

            if(e.kind == SAP_EVENT_REDRAW) p->redraw_given = p->redraw_owed = true;
            if(e.kind == SAP_EVENT_MENU_OPEN) p->menu_announced = true;

            *kind      = e.kind;
            *window    = e.window;
            *x         = e.x;
            *y         = e.y;
            *buttons   = e.buttons;
            *key       = e.key;
            *modifiers = e.modifiers;
            *rx        = e.rect.x;
            *ry        = e.rect.y;
            *rw        = e.rect.w;
            *rh        = e.rect.h;
            *command   = e.command;
            *timer_id  = e.timer_id;

            /* A message's data is the host's until the program's next wait. */
            if(e.kind == SAP_EVENT_MESSAGE)
            {
                for(struct host_message **link = &p->delivered; *link; link = &(*link)->next)
                {
                    if((*link)->data != e.data) continue;

                    p->message_held       = *link;
                    *link                 = p->message_held->next;
                    p->message_held->next = NULL;
                    *data                 = e.data;
                    *data_size            = e.data_size;
                    break;
                }
            }

            return;
        }

        if(dos64_ticks() >= deadline) return;

        /* Sleeps a millisecond, letting the other programs' coroutines run (D253). */
        const struct timespec pause = {0, 1000000};
        thrd_sleep(&pause, NULL);
    }
}

void host_event_timer(host_program *p, int timer_id, unsigned milliseconds)
{
    /* Finds an existing timer with this id. */
    struct host_timer **link = &p->timers;

    while(*link && (*link)->id != timer_id) link = &(*link)->next;

    if(milliseconds == 0)
    {
        /* Stops the timer. */
        if(*link)
        {
            struct host_timer *t = *link;
            *link = t->next;
            free(t);
        }
        return;
    }

    if(*link)
    {
        /* Restarts an existing timer. */
        (*link)->interval_ms = milliseconds;
        (*link)->next_fire   = dos64_ticks() + milliseconds;
    }
    else
    {
        /* Creates a new timer. */
        struct host_timer *t = malloc(sizeof(struct host_timer));

        if(!t) return;

        t->id          = timer_id;
        t->interval_ms = milliseconds;
        t->next_fire   = dos64_ticks() + milliseconds;
        t->next        = p->timers;
        p->timers      = t;
    }
}

/* ----- Windows (D402). */

void *host_window_create(host_program *p, int x, int y, int w, int h, const char *title)
{
    sap_window *win = sap_window_create((sap_rect){x, y, w, h}, title);

    if(win)
    {
        sap_window_set_owner(win, p);  /* The program the window's events are for (D253). */
        sap_window_set_close(win, true);
        sap_window_set_size(win, true);
        sap_window_set_full(win, true);  /* The maximize and minimize boxes beside the close box (D407). */
        sap_window_set_min(win, true);
    }

    return win;
}

void host_window_set_plain(host_program *p, void *w, bool plain)
{
    (void)p;
    sap_window_set_plain((sap_window *)w, plain);
}

void host_window_lower(host_program *p, void *w)
{
    if(!w) return;

    sap_window *active = top_window();

    sap_window_bottom((sap_window *)w);

    if(!sap_window_is_visible((sap_window *)w)) return;

    draw_region(p, window_reach((sap_window *)w));
    active_changed(p, active);
}

void host_window_destroy(host_program *p, void *w)
{
    if(!w) return;

    /* Forgets the window where this program tracked it. */
    if(p->mouse_window == w) p->mouse_window = NULL;
    if(p->drag_window == w)  p->drag_window = NULL;
    if(p->draw_window == w)  p->draw_window = NULL;

    drag_end(w);

    forget_min_icon(w);  /* Its icon goes with it (D407). */

    bool        shown  = sap_window_is_visible((sap_window *)w);
    sap_rect    before = window_reach((sap_window *)w);
    sap_window *active = top_window();

    sap_window_destroy((sap_window *)w);

    if(!shown) return;

    /* Repaints what it covered, and the title bar of the window that is active now (D449). */
    draw_region(p, before);
    active_changed(p, active == w ? NULL : active);
}

void host_window_show(host_program *p, void *w, bool show)
{
    if(!w) return;

    if(sap_window_is_visible((sap_window *)w) == show) return;

    drag_end(w);

    sap_window *active = top_window();

    sap_window_show((sap_window *)w, show);

    /* Paints the frame, or what it covered (D449). */
    draw_region(p, window_reach((sap_window *)w));
    active_changed(p, active);
}

void host_window_top(host_program *p, void *w)
{
    if(!w || sap_window_first() == (sap_window *)w) return;

    /* Tells its owner, and paints the frames with the newly top one active (D253, D449). */
    queue_window_event(p, SAP_EVENT_TOPPED, (sap_window *)w, (sap_rect){0, 0, 0, 0});
    raise_window(p, (sap_window *)w);
}

void host_window_move(host_program *p, void *w, int x, int y)
{
    if(!w) return;

    drag_end(w);

    sap_rect before = window_reach((sap_window *)w);

    sap_window_move((sap_window *)w, x, y);
    window_changed(p, (sap_window *)w, before);
}

void host_window_size(host_program *p, void *w, int width, int height)
{
    if(!w) return;

    drag_end(w);

    sap_rect before = window_reach((sap_window *)w);

    sap_window_size((sap_window *)w, width, height);
    sap_window_rewrap((sap_window *)w, &p->default_font);
    window_changed(p, (sap_window *)w, before);
}

void host_window_set_title(host_program *p, void *w, const char *title)
{
    if(!w) return;

    /* Repaints only on a change: a program that syncs its title on every redraw must not loop (D253). */
    const char *old = sap_window_title((sap_window *)w);

    if((old == NULL) != (title == NULL) || (old && title && strcmp(old, title) != 0))
    {
        sap_window_set_title((sap_window *)w, title);
        window_frame_changed(p, w, window_content_area(w), window_title_area(w));
    }
}

void host_window_set_info(host_program *p, void *w, const char *info)
{
    if(!w) return;

    /* An empty line is no line, as the bindings promise (D253). */
    if(info && !*info) info = NULL;

    const char *old = sap_window_info((sap_window *)w);

    if((old == NULL) != (info == NULL) || (old && info && strcmp(old, info) != 0))
    {
        sap_rect before = window_content_area(w), r = sap_window_rect(w);

        sap_window_set_info((sap_window *)w, info);
        sap_window_rewrap((sap_window *)w, &p->default_font);
        window_frame_changed(p, w, before, (sap_rect){r.x, r.y, r.w, before.y - r.y});
    }
}

void host_window_set_vscroll(host_program *p, void *w, int total, int visible, int first)
{
    if(!w) return;

    sap_scroll old;

    /* A hidden bar reads as no bar, so setting one hidden again is no change: a program that syncs its
     * bars on every redraw must not loop (D253). */
    bool have = sap_window_get_vscroll((sap_window *)w, &old);
    bool changed = have ? (old.total != total || old.visible != visible || old.first != first) : total > 0;

    if(changed)
    {
        sap_rect before = window_content_area(w);

        sap_window_set_vscroll((sap_window *)w, (sap_scroll){total, visible, first});
        window_frame_changed(p, w, before, vbar_area(w));
    }
}

void host_window_set_hscroll(host_program *p, void *w, int total, int visible, int first)
{
    if(!w) return;

    sap_scroll old;

    bool have = sap_window_get_hscroll((sap_window *)w, &old);
    bool changed = have ? (old.total != total || old.visible != visible || old.first != first) : total > 0;

    if(changed)
    {
        sap_rect before = window_content_area(w);

        sap_window_set_hscroll((sap_window *)w, (sap_scroll){total, visible, first});
        window_frame_changed(p, w, before, hbar_area(w));
    }
}

void host_window_zoom(host_program *p, void *w)
{
    if(!w) return;

    drag_end(w);

    sap_rect before = window_reach((sap_window *)w);

    sap_window_zoom((sap_window *)w);
    sap_window_rewrap((sap_window *)w, &p->default_font);
    queue_window_event(p, SAP_EVENT_SIZED, (sap_window *)w, (sap_rect){0, 0, 0, 0});
    window_changed(p, (sap_window *)w, before);
}

void host_set_desktop(int x, int y, int w, int h)
{
    sap_window_set_desktop((sap_rect){x, y, w, h});
}

void host_desktop_rect(int *x, int *y, int *w, int *h)
{
    sap_rect d = sap_window_desktop();

    *x = d.x; *y = d.y; *w = d.w; *h = d.h;
}

void host_window_content(host_program *p, void *w, int *x, int *y, int *width, int *height)
{
    (void)p;

    if(!w)
    {
        *x = *y = *width = *height = 0;
        return;
    }

    sap_rect c = sap_window_content((sap_window *)w);

    *x = c.x; *y = c.y; *width = c.w; *height = c.h;
}

/* ----- Draw target (D402). */

void host_draw_set_window(host_program *p, void *w)
{
    p->draw_window = (sap_window *)w;

    if(drag_discards(p))
    {
        drag_image.missed = true;
        sap_surface_clip(&p->screen, (sap_rect){0, 0, 0, 0});
    }
    else if(w)
    {
        /* Clips drawing to the window's content area, in desktop coordinates (D402). */
        sap_rect wr = sap_window_rect((sap_window *)w);
        sap_rect c  = sap_window_content((sap_window *)w);
        sap_surface_clip(&p->screen, (sap_rect){wr.x + c.x, wr.y + c.y, c.w, c.h});
    }
}

void host_draw_clear_window(host_program *p)
{
    p->draw_window = NULL;
    sap_surface_unclip(&p->screen);
}

/* ----- Inter-program messages (D402). */

void host_send_message(host_program *p, void *target, const void *data, int size)
{
    (void)p;

    if(!target || !data || size <= 0) return;

    host_program *owner = (host_program *)sap_window_owner((sap_window *)target);

    if(!owner) return;

    struct host_message *m = calloc(1, sizeof(struct host_message));

    if(!m) return;

    m->data = malloc((size_t)size);

    if(!m->data)
    {
        free(m);
        return;
    }

    memcpy(m->data, data, (size_t)size);
    m->target = (sap_window *)target;
    m->size = size;

    /* The message waits on the program that owns the window, in the order the messages were sent. */
    struct host_message **link = &owner->messages;
    while(*link) link = &(*link)->next;
    *link = m;
}

/** Delivers the messages sent to the current program's windows into its event queue (D402); their data stays
 *  the host's, in the delivered list, until the event that carries it is taken. */
static void deliver_messages(host_program *p)
{
    while(p->messages)
    {
        struct host_message *m = p->messages;

        sap_event e = {0};
        e.kind = SAP_EVENT_MESSAGE;
        e.window = m->target;
        e.data = m->data;
        e.data_size = m->size;
        sap_event_queue_push(p->program_events, &e);

        p->messages  = m->next;
        m->next      = p->delivered;
        p->delivered = m;
    }
}

/* ----- Menus and dialogs. */

void host_menu_bar_set(host_program *p, const void *tree)
{
    menu_pulldown_restore(p);
    p->menu_tree    = (const sap_object *)tree;
    p->menu_bar_set = p->menu_tree != NULL;
    p->open_menu    = -1;
    p->menu_selected = -1;

    /* The accessories join the program's application-name menu (D417). */
    accessories_chain(p);

    draw_menu(p);
}

int host_dialog_run(host_program *p, void *tree)
{
    return dialog_run(p, (sap_object *)tree);
}

/* Draws an alert's icon after the dialog's tree: the decoration hook dialog_draw calls (D402), with the
 * origin of the children's coordinates in @p origin's x and y, which the icon's position is from too. */
static void alert_decor_draw(host_program *p, sap_rect origin, void *ctx)
{
    const alert_icon_decor *d = ctx;

    if(!d || !d->icon) return;

    int x = origin.x + d->x;
    int y = origin.y + d->y;

    alert_draw_icon(canvas(p), &p->default_font, d->icon, x, y, d->size);
}

int host_dialog_alert(host_program *p, int icon, const char *text, const char *buttons, int default_button)
{
    /* Builds a simple dialog tree from the text and buttons, then runs it. The text wraps to the
     * screen and the box sizes to it, so no line runs off the box or the screen, and the icon draws
     * at the left of the text (D402). */

    int scale = p->screen.scale > 1 ? p->screen.scale : 1;
    int sap_w = p->screen_width / scale;
    int lh    = p->default_font.height;

    /* The icon: a square a little taller than a line, at the left of the text. */
    int icon_size = (icon >= ALERT_ICON_NOTE && icon <= ALERT_ICON_STOP) ? lh + 10 : 0;
    int text_x    = 16 + (icon_size ? icon_size + 12 : 0);

    /* The box stays within the screen's margins; the text wraps to what remains, with room for the
     * "..." a cut line draws. */
    int max_box = sap_w - 32;

    if(max_box < 160) max_box = 160;

    int wrap_w = max_box - text_x - 16 - 24;

    if(wrap_w < 40) wrap_w = 40;

    /* Per call, not shared: two coroutines can be in alerts at once (D253). */
    alert_line wrapped[ALERT_MAX_LINES];

    int count = alert_wrap(text, alert_measure_font, &p->default_font, wrap_w, ALERT_MAX_LINES, wrapped);

    if(count == 0) /* An empty text still gets one empty line, so the box has its shape. */
    {
        wrapped[0] = (alert_line){0, 0, 0};
        count      = 1;
    }

    int button_count = 1;

    for(const char *s = buttons; *s; s++)
        if(*s == '|') button_count++;

    enum { MAX_BUTTONS = 8 };

    if(button_count > MAX_BUTTONS) button_count = MAX_BUTTONS;

    /* The buttons' labels, and the size they share (D437): the standard one, wider when the longest
     * label needs the room, taller when the font does. */
    char btn_text[MAX_BUTTONS][32];
    int  bw = SAP_BUTTON_MIN_W, bh = lh + 4;

    if(bh < SAP_BUTTON_MIN_H) bh = SAP_BUTTON_MIN_H;

    {
        const char *start = buttons;
        int         btn   = 0;

        for(const char *s = buttons; btn < button_count; s++)
        {
            if(*s != '|' && *s != 0) continue;

            size_t len = (size_t)(s - start);
            if(len >= sizeof(btn_text[0])) len = sizeof(btn_text[0]) - 1;
            memcpy(btn_text[btn], start, len);
            btn_text[btn][len] = 0;

            int need = sap_label_width(&p->default_font, btn_text[btn]) + 2 * SAP_BUTTON_PAD;

            if(need > bw) bw = need;

            btn++;
            if(*s == 0) break;
            start = s + 1;
        }
    }

    /* The box widths to the longest line and the 4 pixels that keep it clear of the panel's right edge
     * (D441), or to the button row when that is wider; only a row wider
     * than the screen allows has its buttons shrunk to fit. The row ends SAP_BUTTON_MARGIN pixels
     * before the right border and starts no further left than the children's origin. */
    int width = alert_longest(wrapped, count, text, alert_measure_font, &p->default_font) + text_x + 20;
    int total = button_count * (bw + SAP_BUTTON_GAP) - SAP_BUTTON_GAP;

    if(width < 160) width = 160;
    if(width < total + 19) width = total + 19;
    if(width > max_box) width = max_box;

    if(total > SAP_DIALOG_RIGHT(width))
    {
        bw = (SAP_DIALOG_RIGHT(width) + SAP_BUTTON_GAP) / button_count - SAP_BUTTON_GAP;
        if(bw < 40) bw = 40;
        total = button_count * (bw + SAP_BUTTON_GAP) - SAP_BUTTON_GAP;
    }

    /* The vertical layout, in the tree's coordinates (children draw inside the content box at its
     * origin + 8 across and + 4 down): a 4-pixel gap, the text block, a 10-pixel gap, the buttons,
     * and SAP_BUTTON_MARGIN pixels of paper below them. An alert has no title, so the box is the
     * content alone. */
    int top   = 4;
    int block = count * lh;

    if(icon_size > block) block = icon_size;

    int buttons_y = top + block + 10;
    int height    = buttons_y + bh + 15;

    /* Per call, not shared: two coroutines can be in alerts at once (D253). */
    sap_object root, lines_obj[ALERT_MAX_LINES], btns[MAX_BUTTONS];

    /* The lines' texts, each whole with room for "..." and its terminator: a line is as long as the width lets it. */
    size_t text_bytes = 0;

    for(int line = 0; line < count; line++) text_bytes += wrapped[line].len + 4;

    char *line_buffer = malloc(text_bytes ? text_bytes : 1);

    if(!line_buffer) return -1;

    char *line_text = line_buffer;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.w    = width;
    root.h    = height;

    sap_object *prev = NULL;

    for(int line = 0; line < count; line++)
    {
        size_t len = wrapped[line].len;

        memcpy(line_text, text + wrapped[line].off, len);
        line_text[len] = 0;

        /* A cut line draws "..." after its text. */
        if(wrapped[line].more) memcpy(line_text + len, "...", 4);

        memset(&lines_obj[line], 0, sizeof(lines_obj[line]));
        lines_obj[line].kind = SAP_OBJ_TEXT;
        lines_obj[line].x    = text_x;
        lines_obj[line].y    = top + line * lh;
        lines_obj[line].h    = lh;
        /* D433: set the wrap/clip width, else the D420 text drawing clips
           the line to a zero-width rectangle and no alert ever draws text. */
        lines_obj[line].w    = width - 16 - text_x;
        lines_obj[line].text = line_text;
        line_text += len + 4;

        lines_obj[line].next = NULL;
        if(prev) prev->next = &lines_obj[line]; else root.child = &lines_obj[line];
        root.last = &lines_obj[line];
        prev = &lines_obj[line];
    }

    {
        /* Right-aligned, as ViewMAX 2 puts a dialog's buttons (D433): the row ends SAP_BUTTON_MARGIN
         * pixels of paper before the box's right border (D437). */
        int bx = SAP_DIALOG_RIGHT(width) - total;

        if(bx < 0) bx = 0;

        for(int btn = 0; btn < button_count; btn++)
        {
            memset(&btns[btn], 0, sizeof(btns[btn]));
            btns[btn].kind  = SAP_OBJ_BUTTON;
            btns[btn].flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
            if(btn == default_button) btns[btn].flags |= SAP_OBJ_FLAG_DEFAULT;
            btns[btn].x     = bx + btn * (bw + SAP_BUTTON_GAP);
            btns[btn].y     = buttons_y;
            btns[btn].w     = bw;
            btns[btn].h     = bh;
            btns[btn].text  = btn_text[btn];
            btns[btn].value = (uintptr_t)btn;

            btns[btn].next = NULL;
            if(prev) prev->next = &btns[btn]; else root.child = &btns[btn];
            root.last = &btns[btn];
            prev = &btns[btn];
        }
    }

    /* The icon draws after the tree, centred on the text block, through the dialog's decoration.
     *  Per call, not shared (D253). */
    alert_icon_decor decor;

    decor.icon        = icon_size ? icon : 0;
    decor.x           = 16;
    decor.y           = top + (block - icon_size) / 2;
    decor.size        = icon_size;
    decor.line_height = lh;

    p->dialog_decor     = alert_decor_draw;
    p->dialog_decor_ctx = &decor;

    int result = dialog_run(p, &root);

    p->dialog_decor     = NULL;
    p->dialog_decor_ctx = NULL;

    free(line_buffer);
    return result;
}

/* ----- The file selector (D402). */

/** The most bytes the selector's list text holds: every entry's name and its separator. */
#define SELECTOR_LIST_BYTES (SELECTOR_MAX_ENTRIES * (SELECTOR_NAME_MAX + 1))

/** Links @p obj into its parent's child list, after @p prev (NULL for first). */
static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev)
        prev->next = obj;
    else
        parent->child = obj;

    parent->last = obj;
}

/** Whether @p path is a directory that exists; a root is taken to. */
static bool selector_directory_exists(const char *path)
{
    if(selector_path_is_root(path)) return true;

    dos64_find_data data;
    int64_t         search = dos64_find_first(path, DOS64_ATTR_DIRECTORY, &data);

    if(search < 0) return false;

    dos64_find_close(search);

    return (data.info.attributes & DOS64_ATTR_DIRECTORY) != 0;
}

/**
 * The host's file selector (D402): a modal dialog, as GEM's, with a directory field, the
 * directory's entries in a list (directories first, then the files that match the pattern), and
 * OK and Cancel buttons. Choosing a directory navigates into it; choosing a file copies its full
 * path into @p out_path and returns 1; Cancel, Escape, or an empty OK return 0. A path typed in
 * the field and confirmed with OK navigates or chooses, whichever it names; when @p save is set, one
 * that names nothing yet, in a directory that exists, is chosen too, as the name of a file to make
 * (D461). The dialog's objects
 * are static, as host_dialog_alert's: the stack is too small for them, and the dialog is modal,
 * so no two selectors run at once.
 */
static int file_selector(host_program *p, const char *title, const char *dir, const char *pattern, char *out_path,
                         int out_size, bool save)
{
    if(!p || !out_path || out_size <= 0) return 0;

    selector_entry *entries  = malloc(sizeof(selector_entry) * SELECTOR_MAX_ENTRIES);
    char           *list_text = malloc(SELECTOR_LIST_BYTES);

    if(!entries || !list_text)
    {
        free(entries);
        free(list_text);
        return 0;
    }

    char current[512];
    selector_normalize((dir && *dir) ? dir : "C:\\", current, sizeof(current));

    /* What the list shows: the program's pattern, until the user types one of their own. */
    char filter[SELECTOR_NAME_MAX];
    snprintf(filter, sizeof(filter), "%s", pattern ? pattern : "");

    int result = 0;
    int lh     = p->default_font.height > 0 ? p->default_font.height : 16;

    /* The dialog's objects, rebuilt on each navigation. Per call, not shared: two coroutines can be in
     *  selectors at once (D253). */
    sap_object root, label_dir, field_obj, label_files, list_obj, btn_cancel, btn_ok;
    sap_field  field;
    sap_list   list_state;
    char       field_before[sizeof(field.text)];
    int        length_before;

    for(;;)
    {
        /* The entries: the parent directory first, when there is one, then the directory's. */
        char parent[512];
        int  first = selector_parent(current, parent, sizeof(parent)) ? 1 : 0;
        int  count = first;

        if(first)
        {
            snprintf(entries[0].name, SELECTOR_NAME_MAX, "..");
            entries[0].is_dir = true;
        }

        count += selector_scan(current, filter, entries + first, SELECTOR_MAX_ENTRIES - first);
        selector_sort(entries + first, count - first);

        /* The list's text: the names, separated by newlines, with none after the last. */
        size_t off = 0;
        list_text[0] = 0;

        for(int i = 0; i < count && off + SELECTOR_NAME_MAX + 1 < SELECTOR_LIST_BYTES; i++)
        {
            if(i > 0) list_text[off++] = '\n';

            size_t len = strlen(entries[i].name);
            memcpy(list_text + off, entries[i].name, len);
            off += len;
            list_text[off] = 0;
        }

        memset(&list_state, 0, sizeof(list_state)); /* line_h, paint and paint_data included (D413). */
        list_state.top      = 0;
        list_state.selected = -1;

        sap_field_set(&field, current, 79);

        /* The layout follows the font's line height; the box is the content area, the title strip
         * above it, and the children draw at its origin + 8 across and + 4 down. */
        const int box_w = 403, box_h = 250;
        int       list_y = 3 * lh + 10;
        int       btn_h  = lh + 4 < SAP_BUTTON_MIN_H ? SAP_BUTTON_MIN_H : lh + 4;
        int       btn_y  = SAP_DIALOG_BOTTOM(box_h) - btn_h;
        int       list_h = btn_y - 10 - list_y;

        memset(&root, 0, sizeof(root));
        root.kind = SAP_OBJ_BOX;
        root.text = (title && *title) ? title : save ? "Save a file" : "Select a file";
        root.w    = box_w;
        root.h    = box_h;

        sap_object *prev = NULL;

        memset(&label_dir, 0, sizeof(label_dir));
        label_dir.kind = SAP_OBJ_TEXT;
        label_dir.x = 0; label_dir.y = 0; label_dir.w = 384; label_dir.h = lh;
        label_dir.text = "Directory:";
        link_child(&root, &label_dir, prev); prev = &label_dir;

        memset(&field_obj, 0, sizeof(field_obj));
        field_obj.kind  = SAP_OBJ_FIELD;
        field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
        field_obj.x = 0; field_obj.y = lh + 2; field_obj.w = 384; field_obj.h = lh + 4;
        field_obj.value = (uintptr_t)&field;
        link_child(&root, &field_obj, prev); prev = &field_obj;

        memset(&label_files, 0, sizeof(label_files));
        label_files.kind = SAP_OBJ_TEXT;
        label_files.x = 0; label_files.y = 2 * lh + 8; label_files.w = 384; label_files.h = lh;
        label_files.text = "Files:";
        link_child(&root, &label_files, prev); prev = &label_files;

        memset(&list_obj, 0, sizeof(list_obj));
        list_obj.kind  = SAP_OBJ_LIST;
        list_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
        list_obj.x = 0; list_obj.y = list_y; list_obj.w = 384; list_obj.h = list_h;
        list_obj.text  = list_text;
        list_obj.value = (uintptr_t)&list_state;
        link_child(&root, &list_obj, prev); prev = &list_obj;

        memset(&btn_cancel, 0, sizeof(btn_cancel));
        btn_cancel.kind  = SAP_OBJ_BUTTON;
        btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
        btn_cancel.text  = "&Cancel";
        btn_cancel.x = SAP_DIALOG_RIGHT(box_w) - 2 * SAP_BUTTON_MIN_W - SAP_BUTTON_GAP;
        btn_cancel.y = btn_y; btn_cancel.w = SAP_BUTTON_MIN_W; btn_cancel.h = btn_h;
        btn_cancel.value = 0;
        link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

        memset(&btn_ok, 0, sizeof(btn_ok));
        btn_ok.kind  = SAP_OBJ_BUTTON;
        btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
        btn_ok.text  = "&OK";
        btn_ok.x = SAP_DIALOG_RIGHT(box_w) - SAP_BUTTON_MIN_W;
        btn_ok.y = btn_y; btn_ok.w = SAP_BUTTON_MIN_W; btn_ok.h = btn_h;
        btn_ok.value = 1;
        link_child(&root, &btn_ok, prev);

        /* The field as it was before the dialog ran, to tell a typed path from the shown directory. */
        memcpy(field_before, field.text, sizeof(field_before));
        length_before = field.length;

        int r = dialog_run(p, &root);

        if(r == 0 || r == -1) break; /* Cancel or Escape. */

        if(r == 1)
        {
            bool edited = field.length != length_before || memcmp(field.text, field_before, sizeof(field_before)) != 0;

            if(edited && field.length > 0)
            {
                /* A typed path: absolute or drive-qualified paths go through unchanged, the rest
                 * join the shown directory. */
                char typed[sizeof(field.text)];
                char full[1024];

                memcpy(typed, field.text, sizeof(typed));
                selector_normalize(typed, typed, sizeof(typed));

                if(selector_path_is_absolute(typed))
                    snprintf(full, sizeof(full), "%s", typed);
                else
                    selector_join(current, typed, full, sizeof(full));

                if(selector_path_is_root(full))
                {
                    selector_normalize(full, current, sizeof(current));
                    continue;
                }

                /* A pattern chooses what the list shows, in its directory; it is never a name to return. */
                char filter_dir[512], typed_filter[SELECTOR_NAME_MAX];

                if(selector_split_filter(full, filter_dir, sizeof(filter_dir), typed_filter, sizeof(typed_filter)))
                {
                    if(selector_directory_exists(filter_dir))
                    {
                        selector_normalize(filter_dir, current, sizeof(current));
                        memcpy(filter, typed_filter, sizeof(filter));
                    }
                    else
                        host_dialog_alert(p, SAP_ICON_NOTE, "No such directory.", "&OK", 0);
                    continue;
                }

                if(strpbrk(full, "*?"))
                {
                    host_dialog_alert(p, SAP_ICON_NOTE, "No such file or directory.", "&OK", 0);
                    continue;
                }

                dos64_find_data data;
                int64_t search = dos64_find_first(full, DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE,
                                                  &data);

                if(search >= 0)
                {
                    dos64_find_close(search);

                    if(data.info.attributes & DOS64_ATTR_DIRECTORY)
                    {
                        selector_normalize(full, current, sizeof(current));
                        continue;
                    }

                    snprintf(out_path, (size_t)out_size, "%s", full);
                    result = 1;
                    break;
                }

                /* Nothing of that name. To the selector for saving it is the name of a file to make, when it is
                 * a name and its directory is there (D461). */
                if(save && selector_names_new_file(full))
                {
                    char folder[1024];

                    if(!selector_parent(full, folder, sizeof(folder)) || selector_directory_exists(folder))
                    {
                        snprintf(out_path, (size_t)out_size, "%s", full);
                        result = 1;
                        break;
                    }

                    host_dialog_alert(p, SAP_ICON_NOTE, "No such directory.", "&OK", 0);
                    continue;
                }

                host_dialog_alert(p, SAP_ICON_NOTE, "No such file or directory.", "&OK", 0);
                continue;
            }

            if(list_state.selected >= 0 && list_state.selected < count)
            {
                selector_entry *e = &entries[list_state.selected];
                char            full[1024];

                if(!strcmp(e->name, ".."))
                {
                    if(selector_parent(current, parent, sizeof(parent)))
                        selector_normalize(parent, current, sizeof(current));
                    continue;
                }

                selector_join(current, e->name, full, sizeof(full));

                if(e->is_dir)
                {
                    selector_normalize(full, current, sizeof(current));
                    continue;
                }

                snprintf(out_path, (size_t)out_size, "%s", full);
                result = 1;
                break;
            }

            continue; /* OK with nothing chosen: the dialog stays. */
        }
    }

    free(entries);
    free(list_text);
    return result;
}

int host_file_selector(host_program *p, const char *title, const char *dir, const char *pattern,
                       char *out_path, int out_size)
{
    return file_selector(p, title, dir, pattern, out_path, out_size, false);
}

int host_file_selector_save(host_program *p, const char *title, const char *dir, const char *pattern,
                            char *out_path, int out_size)
{
    return file_selector(p, title, dir, pattern, out_path, out_size, true);
}

/* ----- Resources (D344): the program's .rsrc and .icon sections, read in place from its loaded image. */

const char *host_resource_string(host_program *p, int table_id, int string_id)
{
    if(!p || !p->image_base) return NULL;

    sap_resource *table = sap_resource_find(p->image_base, SAP_RESTYPE_STRING, table_id);

    return table ? sap_resource_string(table, string_id) : NULL;
}

const void *host_resource_data(host_program *p, int type, int number, size_t *size)
{
    if(size) *size = 0;
    if(!p || !p->image_base) return NULL;

    sap_resource *r = sap_resource_find(p->image_base, (sap_resource_type)type, number);

    return r ? sap_resource_data(r, size) : NULL;
}

void *host_resource_font(host_program *p, int resource_id)
{
    if(!p || !p->image_base) return NULL;

    /* A font resource is a TrueType file, loaded at the em size the host's default font draws at (D344).
     *  The font references the resource's bytes, which stay mapped while the program runs. */
    sap_resource *r = sap_resource_find(p->image_base, SAP_RESTYPE_FONT, resource_id);

    if(!r) return NULL;

    size_t size = 0;
    const void *data = sap_resource_data(r, &size);

    if(!data || size == 0) return NULL;

    float em = p->default_font_em > 0 ? p->default_font_em : DEFAULT_FONT_EM;
    sap_ttf_font *ttf = sap_ttf_init(data, size, em);

    if(!ttf) return NULL;

    struct host_rfont *rf = calloc(1, sizeof(*rf));

    if(!rf)
    {
        sap_ttf_free(ttf);
        return NULL;
    }

    rf->ttf = ttf;
    rf->font = (sap_font){SAP_FONT_TRUETYPE, sap_ttf_line_height(ttf), NULL, ttf};
    rf->next = p->resource_fonts;
    p->resource_fonts = rf;

    return &rf->font;
}

void host_resource_font_free(host_program *p, void *f)
{
    if(!p || !f) return;

    struct host_rfont **link = &p->resource_fonts;

    while(*link)
    {
        if(&(*link)->font == f)
        {
            struct host_rfont *dead = *link;
            *link = dead->next;
            sap_ttf_free(dead->ttf);
            free(dead);
            return;
        }
        link = &(*link)->next;
    }
}

void *host_resource_image(host_program *p, int resource_id)
{
    if(!p || !p->image_base) return NULL;

    /* An image resource is a PNG file, decoded at its own size (D344). */
    sap_resource *r = sap_resource_find(p->image_base, SAP_RESTYPE_IMAGE, resource_id);

    if(!r) return NULL;

    size_t size = 0;
    const void *data = sap_resource_data(r, &size);

    if(!data || size == 0) return NULL;

    unsigned char *rgba = NULL;
    int w = 0, h = 0;

    if(!sap_png_decode(data, size, 0, 0, &rgba, &w, &h)) return NULL;

    return keep_bitmap(p, host_bitmap_colour(w, h, rgba));
}

/** Decodes an icon of a program's .icon section (D344) into a fresh RGBA buffer the caller frees, at the
 *  size asked through the same choice host_resource_icon() makes: a PNG of the exact size, an SVG
 *  rasterized at it, the nearest PNG scaled. Returns NULL when the program has no such icon. */
static uint8_t *decode_icon_rgba(host_program *p, int icon_id, int width, int height, int *out_w, int *out_h)
{
    if(!p || !p->image_base || width <= 0 || height <= 0) return NULL;

    size_t section_size = 0;
    const void *section = sap_icon_section(p->image_base, &section_size);

    if(!section) return NULL;

    const sap_icon_entry *entry = NULL;
    sap_icon_choice choice = sap_icon_choose(section, section_size, icon_id, width, height, &entry);

    if(choice == SAP_ICON_CHOICE_NONE || !entry) return NULL;

    /* The entry's data lies in the section at its offset; both are checked against the section (D344). */
    if(entry->offset > section_size || entry->size > section_size - entry->offset) return NULL;

    const uint8_t *data = (const uint8_t *)section + entry->offset;
    size_t size = entry->size;

    unsigned char *rgba = NULL;
    int w = 0, h = 0;

    switch(choice)
    {
        case SAP_ICON_CHOICE_PNG_EXACT:
            if(!sap_png_decode(data, size, 0, 0, &rgba, &w, &h)) return NULL;
            break;

        case SAP_ICON_CHOICE_SVG:
            if(!sap_svg_rasterize((const char *)data, size, width, height, &rgba)) return NULL;
            w = width;
            h = height;
            break;

        case SAP_ICON_CHOICE_PNG_SCALED:
            if(!sap_png_decode(data, size, width, height, &rgba, &w, &h)) return NULL;
            break;

        default:
            return NULL;
    }

    *out_w = w;
    *out_h = h;

    return rgba;
}

void *host_resource_icon(host_program *p, int icon_id, int width, int height)
{
    int      w = 0, h = 0;
    uint8_t *rgba = decode_icon_rgba(p, icon_id, width, height, &w, &h);

    if(!rgba) return NULL;

    return keep_bitmap(p, host_bitmap_colour(w, h, rgba));
}

/* ----- Accessories (D343). */

/** Runs an accessory .ACC by path. Defined in main.c, which owns the loading. */
extern int app_run(const char *path, const char *sapphire_dir, int scale, void *screen_pixels, int width,
                   int height, int pitch, int format, uint8_t red_shift, uint8_t green_shift, uint8_t blue_shift);

void host_run_accessory(host_program *p, const char *path)
{
    /* Modeless, as host_exec() (D423): the accessory floats over the desktop with the rest of the windows,
     *  and waiting for it here froze the program that launched it while it ran. */
    (void)host_exec(p, path);
}

int host_exec_wait(host_program *p, const char *path)
{
    if(!p || !path || !*path) return -1;

    /* A bare name (no drive, no backslash) resolves in the caller's Sapphire directory (D343). */
    char full[1024];
    const char *load = path;

    if(!strchr(path, ':') && !strchr(path, '\\'))
    {
        int n = snprintf(full, sizeof(full), "%s\\%s", p->sapphire_dir, path);

        if(n < 0 || n >= (int)sizeof(full)) return -1;

        load = full;
    }

    host_display display = {p->screen_pixels, p->screen_width, p->screen_height, p->screen_pitch,
                            p->format == SAP_PIXEL_RGBA ? 0 : 1,
                            p->screen.red_shift, p->screen.green_shift, p->screen.blue_shift};

    host_program *acc = app_start(load, p->sapphire_dir, p->screen.scale, &display);

    if(!acc) return -1;

    /* Waits for it on this coroutine: the reaper leaves it to this one. While blocked here this program
     * cannot process events, so the router sends them past it to the new one (D253). No in-tree caller has
     * used it since accessories went modeless (D423); it stays for a program that deliberately wants a
     * modal run. */
    acc->join_waited = true;
    p->waiting_for   = acc;
    thrd_join(acc->thread, NULL);
    p->waiting_for   = NULL;
    app_reap_one(acc);

    return 0;
}

/** The text screen SAPPHIRE was started from, a dos64_video_state, which DOS programs get back; NULL when unknown. */
static dos64_video_state *text_screen;

/** What that screen held, read before the first DOS program clears it, with its size; NULL until then. */
static uint16_t *text_cells;
static size_t    text_cell_count;

void host_set_text_screen(void *state) { text_screen = state; }

void host_restore_text_screen(void)
{
    if(!text_screen) return;

    dos64_video_save_restore(text_screen, 0);

    if(text_cells) dos64_video_write_cells(0, 0, text_cells, text_cell_count);

    free(text_cells);
    text_cells = NULL;
}

/** Gives the display to a DOS program: the text screen SAPPHIRE was started from, cleared (D448). */
static void screen_to_text(void)
{
    if(!text_screen || dos64_video_save_restore(text_screen, 0) < 0)
        dos64_video_set_mode(DOS64_VIDEO_TEXT_80X25, 0);
    else if(!text_cells)
    {
        dos64_video_mode mode;

        if(dos64_video_get_mode(&mode) >= 0)
        {
            text_cell_count = (size_t)mode.columns * mode.rows;
            text_cells      = malloc(text_cell_count * sizeof(*text_cells));
        }

        if(text_cells && dos64_video_read_cells(0, 0, text_cells, text_cell_count) < 0)
        {
            free(text_cells);
            text_cells = NULL;
        }
    }

    const dos64_rect all = {0, 0, 0xFFFF, 0xFFFF};

    dos64_video_scroll(&all, 0, (unsigned)dos64_console_attribute(-1));
    dos64_video_set_page(0);
    dos64_video_set_cursor(0, 0, 0);
}

/** Takes the display back after a DOS program (D448). Leaving the graphics mode took the screen's memory out of
 *  the address space, so it is mapped again, maybe elsewhere, and every program's screen follows it. False when
 *  the mode cannot be set again. */
static bool screen_to_graphics(void)
{
    dos64_video_map map;

    if(!programs) return true;

    bool rgba = programs->format == SAP_PIXEL_RGBA;

    if(dos64_video_set_mode(rgba ? DOS64_VIDEO_NATIVE : DOS64_VIDEO_VESA_640X480, 0) < 0 ||
       dos64_video_map_screen(&map) < 0 || map.width != programs->screen_width ||
       map.height != programs->screen_height || map.bits_per_pixel != (rgba ? 32 : 8))
        return false;

    for(host_program *q = programs; q; q = q->next)
    {
        q->screen_pixels = map.address;
        q->screen_pitch  = (int)map.pitch;
        q->screen.pixels = map.address;
        q->screen.pitch  = (int)map.pitch;
    }

    return true;
}

/** Runs a DOS program at the command line, as MAXVIEW's DOS commands do (D411): the program has the whole
 *  display, in text mode, and the mouse as it finds it at the prompt (D448), and the keyboard leaves key event
 *  mode while it runs, so the program reads the type-ahead buffer and its keys and its Ctrl+C work as ever. When
 *  it ends, @p prompt, unless it is NULL, is shown until a key is pressed, and Sapphire takes all of it back,
 *  emptying what the program left typed ahead. The session's fibers are cooperative (D084), so none draws or
 *  polls the input while this one is inside the exec. Returns the program's exit code or a negated DOS64_E_*
 *  error. */
int64_t host_exec_dos(host_program *p, const char *path, const char *command_line, const char *prompt)
{
    drag_settle();

    int64_t size  = dos64_mouse_state_size();
    void   *mouse = size > 0 ? malloc((size_t)size) : NULL;

    if(mouse && dos64_mouse_save(mouse) < 0)
    {
        free(mouse);
        mouse = NULL;
    }

    dos64_mouse_hide();
    pointer.drawn = false;  /* It goes with the picture. */

    screen_to_text();
    dos64_keyboard_raw(DOS64_KEYBOARD_MODE_NORMAL);

    int64_t result = dos64_exec(path, command_line, NULL, 0);

    if(result >= 0 && prompt)
    {
        printf("\n%s", prompt);
        fflush(stdout);

        /* An extended key is two reads, the first of them 0. */
        if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);
    }

    if(!screen_to_graphics())
    {
        screen_to_text();
        fprintf(stderr, "SAPPHIRE: the graphics mode cannot be set again.\n");
        exit(1);
    }

    /* After the mode, which the mouse's ranges follow: the program may have reset or hidden the mouse. */
    if(!mouse || dos64_mouse_restore(mouse) < 0)
    {
        dos64_mouse_soft_reset();
        dos64_mouse_show();
    }

    free(mouse);
    host_input_keys();
    draw_desktop(p);

    return result;
}

int host_exec(host_program *p, const char *path)
{
    if(!p || !path || !*path) return -1;

    /* A bare name (no drive, no backslash) resolves in the caller's Sapphire directory (D343). */
    char full[1024];
    const char *load = path;

    if(!strchr(path, ':') && !strchr(path, '\\'))
    {
        int n = snprintf(full, sizeof(full), "%s\\%s", p->sapphire_dir, path);

        if(n < 0 || n >= (int)sizeof(full)) return -1;

        load = full;
    }

    host_display display = {p->screen_pixels, p->screen_width, p->screen_height, p->screen_pitch,
                            p->format == SAP_PIXEL_RGBA ? 0 : 1,
                            p->screen.red_shift, p->screen.green_shift, p->screen.blue_shift};

    /* Starts it and returns: the new coroutine runs from its next turn (D253), the reaper cleans it up
     * when it ends and asks the rest to redraw what it covered (D402). */
    return app_start(load, p->sapphire_dir, p->screen.scale, &display) ? 0 : -1;
}

void host_desktop_redraw(host_program *p)
{
    if(p) draw_desktop(p);
}

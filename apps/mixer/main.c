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
 * @file main.c
 * @brief MIXER.EXE: the sound cards' volumes, the devices that play and record, and their tests (D170).
 *
 *     MIXER [/LOAD] [/B]
 *
 * Without /LOAD, a full screen with four tabs: Mixer, a slider for the system volume and one for each of a card's
 * volume controls; Devices, the device that plays and the one that records, which streams and beeps use unless they
 * name another; Test, a tone played on an output, left then right, and three seconds recorded from an input, with its
 * levels, then played back; and VDM, the sound cards the VDM emulates for DOS programs, in VDM.INI (D173). The
 * volumes and devices apply at once; F2 keeps them in MIXER.INI, beside MIXER.EXE, which /LOAD sets again, as
 * AUTOEXEC.BAT does at start-up, and writes the VDM's settings, which the next DOS program takes. /B uses the
 * monochrome colours.
 */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <tui/dos64.h>

#include "mixer.h"

#define DEVICES   8   ///< Device indexes asked about: more than the kernel has.
#define SYSTEM    -1  ///< A slider's device for the system volume.
#define TEST_RATE 44100
#define STEP      2  ///< Up and Down move a slider this much; Page Up and Page Down ten.

typedef struct
{
    int                     index;  ///< The kernel's.
    dos64_audio_device_info info;
    uint8_t                 volume[MIXER_CONTROLS][2];
} device;

/** A slider of the Mixer tab: the system volume, or a device's control. */
typedef struct
{
    int      device;  ///< In devices[], or SYSTEM.
    unsigned control;
} slider;

enum
{
    TAB_MIXER,
    TAB_DEVICES,
    TAB_TEST,
    TAB_VDM,
    TABS
};

static const char *const tab_labels[TABS] = {"&Mixer", "&Devices", "&Test", "&VDM"};

#define SOUNDFONTS VDM_CHOICES  ///< Sound fonts the VDM tab offers at most.

static struct
{
    device         devices[DEVICES];
    unsigned       count;
    uint8_t        system[2];
    bool           linked[DEVICES + 1][MIXER_CONTROLS];    ///< Left and right move together; the last row is SYSTEM's.
    uint8_t        muted[DEVICES + 1][MIXER_CONTROLS][2];  ///< What M puts back, or 0 when not muted by M.
    mixer_settings settings;  ///< MIXER.INI as read, so that cards not there now stay in it.
    char           ini_path[260];
    bool           changed;
    vdm_value      vdm[VDM_SETTINGS];  ///< VDM.INI's settings, as read and as chosen since.
    char           vdm_path[260];
    bool           vdm_changed;
    int            vdm_row;
    char           soundfonts[SOUNDFONTS][64];

    tui_screen screen;
    int        tab;
    int        card;       ///< The device the Mixer tab shows.
    int        focus;      ///< Mixer: the slider, or -1 for the card's name; Devices and Test: 0 output, 1 input.
    int        side;       ///< Mixer, unlinked: 0 left, 1 right.
    int        cursor[2];  ///< Devices and Test: each list's device, in the list.
    slider     sliders[1 + MIXER_CONTROLS];
    unsigned   slider_count;
} m;

/// The devices.

static uint8_t *volume_of(const slider *s)
{ return s->device == SYSTEM ? m.system : m.devices[s->device].volume[s->control]; }

static bool *linked_of(const slider *s) { return &m.linked[s->device == SYSTEM ? DEVICES : s->device][s->control]; }

static uint8_t *muted_of(const slider *s) { return m.muted[s->device == SYSTEM ? DEVICES : s->device][s->control]; }

static void read_devices(void)
{
    m.count = 0;

    for(unsigned i = 0; i < DEVICES; i++)
    {
        device *d = &m.devices[m.count];

        if(dos64_audio_info(i, &d->info) < 0) continue;

        d->index = (int)i;

        for(unsigned c = 0; c < MIXER_CONTROLS; c++)
        {
            int64_t v = (d->info.volumes & (1u << c)) ? dos64_audio_get_volume(i, c) : -1;

            d->volume[c][0] = v < 0 ? 0 : (uint8_t)(v & 0xFF);
            d->volume[c][1] = v < 0 ? 0 : (uint8_t)((v >> 8) & 0xFF);
        }

        m.count++;
    }

    int64_t v = dos64_audio_get_volume(DOS64_AUDIO_SYSTEM, DOS64_AUDIO_VOLUME_MASTER);

    m.system[0] = v < 0 ? 100 : (uint8_t)(v & 0xFF);
    m.system[1] = v < 0 ? 100 : (uint8_t)((v >> 8) & 0xFF);
}

static void apply(const slider *s)
{
    const uint8_t *v = volume_of(s);

    if(s->device == SYSTEM)
        dos64_audio_set_volume(DOS64_AUDIO_SYSTEM, DOS64_AUDIO_VOLUME_MASTER, v[0], v[1]);
    else
        dos64_audio_set_volume((unsigned)m.devices[s->device].index, s->control, v[0], v[1]);

    m.changed = true;
}

/** The device in devices[] of the kernel's default output or input, or -1. */
static int default_device(int which)
{
    int64_t index = dos64_audio_get_default((unsigned)which);

    for(unsigned i = 0; i < m.count; i++)
        if(m.devices[i].index == index) return (int)i;

    return -1;
}

/** The devices of a Devices or Test list: every device for the output's, those that record for the input's. */
static unsigned list_of(int which, int *items)
{
    unsigned n = 0;

    for(unsigned i = 0; i < m.count; i++)
        if(which == 0 || m.devices[i].info.input) items[n++] = (int)i;

    return n;
}

/// MIXER.INI.

/** MIXER.INI's path: beside MIXER.EXE, or in \DOS64 on the drive the shell came from. */
static void ini_location(const char *program)
{
    const char *slash = strrchr(program, '\\');

    if(slash)
    {
        snprintf(m.ini_path, sizeof(m.ini_path), "%.*s\\MIXER.INI", (int)(slash - program), program);
        return;
    }

    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(m.ini_path, sizeof(m.ini_path), "%c:\\DOS64\\MIXER.INI", drive);
}

/** VDM.INI's path: in the VDM directory beside MIXER.EXE, as both are in \DOS64. */
static void vdm_location(void)
{
    const char *slash = strrchr(m.ini_path, '\\');

    snprintf(m.vdm_path, sizeof(m.vdm_path), "%.*s\\VDM\\VDM.INI", slash ? (int)(slash - m.ini_path) : 0, m.ini_path);
}

/** Reads a whole file of at most @p size bytes into @p text: its length, or -1 when it cannot be read. */
static long read_file(const char *path, char *text, size_t size)
{
    FILE *file = fopen(path, "rb");

    if(!file) return -1;

    size_t length = fread(text, 1, size, file);

    fclose(file);
    return (long)length;
}

/** The sound fonts in the VDM's soundfonts directory, as the choices of the sound font setting. */
static void find_soundfonts(void)
{
    vdm_setting *s     = &vdm_settings[VDM_SOUNDFONT];
    const char  *slash = strrchr(m.vdm_path, '\\');
    unsigned     count = 0;

    for(int pass = 0; pass < 2; pass++)
    {
        char            pattern[300];
        dos64_find_data data;

        snprintf(pattern, sizeof(pattern), "%.*s\\soundfonts\\*.%s", slash ? (int)(slash - m.vdm_path) : 0, m.vdm_path,
                 pass ? "sf3" : "sf2");

        int64_t search = dos64_find_first(pattern, 0, &data);

        for(bool more = search >= 0; more && count < SOUNDFONTS; more = dos64_find_next(search, &data) >= 0)
        {
            snprintf(m.soundfonts[count], sizeof(m.soundfonts[count]), "%s", data.name);
            vdm_soundfonts[count].value = vdm_soundfonts[count].label = m.soundfonts[count];
            count++;
        }

        if(search >= 0) dos64_find_close(search);
    }

    // Without any, the one VDM.INI names by default stays the choice.
    if(count) s->count = count;
}

/** Reads VDM.INI's settings into m.vdm. */
static void read_vdm(void)
{
    static char text[32768];
    long        length = read_file(m.vdm_path, text, sizeof(text));

    vdm_settings_read(text, length < 0 ? 0 : (size_t)length, m.vdm);
    m.vdm_changed = false;
}

/** Writes the VDM's settings changed into VDM.INI: false when it cannot be written. */
static bool save_vdm(void)
{
    static char text[32768], out[40000];
    long        length = read_file(m.vdm_path, text, sizeof(text));
    size_t      n      = vdm_settings_write(text, length < 0 ? 0 : (size_t)length, m.vdm, out, sizeof(out));
    FILE       *file   = n ? fopen(m.vdm_path, "wb") : NULL;

    if(!file) return false;

    bool ok = fwrite(out, 1, n, file) == n;

    ok = fclose(file) == 0 && ok;

    if(ok)
    {
        m.vdm_changed = false;

        for(unsigned i = 0; i < VDM_SETTINGS; i++) m.vdm[i].changed = false;
    }

    return ok;
}

/** Reads MIXER.INI into m.settings: false when there is none. */
static bool read_ini(void)
{
    static char text[16384];
    FILE       *file = fopen(m.ini_path, "rb");

    mixer_settings_init(&m.settings);

    if(!file) return false;

    size_t length = fread(text, 1, sizeof(text), file);

    fclose(file);
    mixer_settings_parse(text, length, &m.settings);
    return true;
}

/** The card of MIXER.INI each device is: card_of[i] for devices[i], or -1. */
static void match(int *card_of)
{
    const char *names[DEVICES];

    for(unsigned i = 0; i < m.count; i++) names[i] = m.devices[i].info.name;

    mixer_settings_match(&m.settings, names, m.count, card_of);
}

/** Sets what MIXER.INI says: /LOAD. */
static int load(void)
{
    if(!read_ini()) return 0;

    read_devices();

    int card_of[DEVICES];

    match(card_of);
    dos64_audio_set_volume(DOS64_AUDIO_SYSTEM, DOS64_AUDIO_VOLUME_MASTER, m.settings.system[0], m.settings.system[1]);

    for(unsigned i = 0; i < m.count; i++)
    {
        if(card_of[i] < 0) continue;

        const mixer_card *c = &m.settings.cards[card_of[i]];

        for(unsigned k = 0; k < MIXER_CONTROLS; k++)
            if(c->has[k] && (m.devices[i].info.volumes & (1u << k)))
                dos64_audio_set_volume((unsigned)m.devices[i].index, k, c->volume[k][0], c->volume[k][1]);

        if(card_of[i] == m.settings.output)
            dos64_audio_set_default(DOS64_AUDIO_DEFAULT_OUTPUT, (unsigned)m.devices[i].index);

        if(card_of[i] == m.settings.input && m.devices[i].info.input)
            dos64_audio_set_default(DOS64_AUDIO_DEFAULT_INPUT, (unsigned)m.devices[i].index);
    }

    return 0;
}

/** Writes the volumes and devices as they are now to MIXER.INI, keeping the cards it names that are not here. */
static bool save(void)
{
    mixer_settings s = m.settings;
    int            card_of[DEVICES];

    match(card_of);
    s.system[0] = m.system[0];
    s.system[1] = m.system[1];
    s.output = s.input = -1;

    int output = default_device(DOS64_AUDIO_DEFAULT_OUTPUT), input = default_device(DOS64_AUDIO_DEFAULT_INPUT);

    // A device matched to a card the file has no section for, by its place, keeps that card: new ones come after.
    for(unsigned i = 0; i < m.count; i++)
        if(card_of[i] >= (int)s.count) s.count = (unsigned)card_of[i] + 1;

    for(unsigned i = 0; i < m.count; i++)
    {
        int c = card_of[i];

        if(c < 0 && s.count < MIXER_CARDS) c = (int)s.count++;

        if(c < 0) continue;

        mixer_card *card = &s.cards[c];

        memset(card, 0, sizeof(*card));
        snprintf(card->name, sizeof(card->name), "%s", m.devices[i].info.name);

        for(unsigned k = 0; k < MIXER_CONTROLS; k++)
            if(m.devices[i].info.volumes & (1u << k))
            {
                card->has[k]       = true;
                card->volume[k][0] = m.devices[i].volume[k][0];
                card->volume[k][1] = m.devices[i].volume[k][1];
            }

        // With one card, it plays and records whatever the file says.
        if(m.count > 1 && (int)i == output) s.output = c;

        if(m.count > 1 && (int)i == input) s.input = c;
    }

    static char text[16384];
    size_t      length = mixer_settings_write(&s, text, sizeof(text));
    FILE       *file   = length ? fopen(m.ini_path, "wb") : NULL;

    if(!file) return false;

    bool ok = fwrite(text, 1, length, file) == length;

    ok = fclose(file) == 0 && ok;

    if(ok)
    {
        m.settings = s;
        m.changed  = false;
    }

    return ok;
}

/// Drawing.

static const tui_theme *theme(void) { return m.screen.theme; }

/** The panel the tabs draw in, inside its frame. */
static tui_rect panel(void) { return (tui_rect){2, 3, (int)m.screen.rows - 4, (int)m.screen.columns - 6}; }

static void draw_tabs(void)
{
    const tui_theme *t      = theme();
    int              column = 2;

    tui_fill(&m.screen, (tui_rect){0, 0, 1, (int)m.screen.columns}, ' ', t->menu_bar);

    for(int i = 0; i < TABS; i++)
    {
        bool selected = i == m.tab;
        int  width    = tui_label_width(tab_labels[i]) + 2;

        tui_fill(&m.screen, (tui_rect){0, column, 1, width}, ' ', selected ? t->menu_selected : t->menu_bar);
        tui_label(&m.screen, 0, column + 1, tab_labels[i], selected ? t->menu_selected : t->menu_bar,
                  selected ? t->menu_selected_hotkey : t->menu_hotkey);
        column += width + 1;
    }

    tui_text(&m.screen, 0, (int)m.screen.columns - 13, 12, "DOS64 Mixer", t->menu_bar, false);
}

/** A tab's column on the tab bar, for the mouse: the tab there, or -1. */
static int tab_at(int column)
{
    int at = 2;

    for(int i = 0; i < TABS; i++)
    {
        int width = tui_label_width(tab_labels[i]) + 2;

        if(column >= at && column < at + width) return i;

        at += width + 1;
    }

    return -1;
}

/// The Mixer tab.

#define SLIDER_WIDTH 12

static void build_sliders(void)
{
    m.slider_count              = 0;
    m.sliders[m.slider_count++] = (slider){SYSTEM, DOS64_AUDIO_VOLUME_MASTER};

    if(m.card < 0 || m.card >= (int)m.count) return;

    for(unsigned c = 0; c < MIXER_CONTROLS; c++)
        if(m.devices[m.card].info.volumes & (1u << c)) m.sliders[m.slider_count++] = (slider){m.card, c};

    if(m.focus >= (int)m.slider_count) m.focus = (int)m.slider_count - 1;
}

/** The rows the sliders' bars take. */
static void bar_rows(int *top, int *bottom)
{
    tui_rect p = panel();

    *top    = p.row + 4;
    *bottom = p.row + p.rows - 6;
}

static int bar_height(void)
{
    int top, bottom;

    bar_rows(&top, &bottom);
    return bottom - top + 1;
}

static void draw_bar(int column, uint8_t value, bool focused)
{
    const tui_theme *t = theme();
    int              top, bottom, height = bar_height(), filled = (value * height + 50) / 100;

    bar_rows(&top, &bottom);

    for(int r = 0; r < height; r++)
    {
        bool    on = height - r <= filled;
        uint8_t ch = tui_line(&m.screen, on ? 0xDB : 0xB0), a = on ? t->progress_done : t->progress;

        tui_put(&m.screen, top + r, column, ch, a);
        tui_put(&m.screen, top + r, column + 1, ch, a);
    }

    (void)focused;
}

static void draw_mixer(void)
{
    const tui_theme *t = theme();
    tui_rect         p = panel();
    int              top, bottom;
    char             text[96];

    bar_rows(&top, &bottom);

    if(!m.count)
        snprintf(text, sizeof(text), "No sound card: load its driver, such as HDA.SYS or AC97.SYS.");
    else
        snprintf(text, sizeof(text), m.count > 1 ? "Card: %c %s %c" : "Card: %c%s%c", m.count > 1 ? '<' : ' ',
                 m.devices[m.card].info.name, m.count > 1 ? '>' : ' ');

    tui_text(&m.screen, p.row + 1, p.column + 2, p.columns - 4, text, m.focus < 0 ? t->list_selected : t->dialog,
             false);

    for(unsigned i = 0; i < m.slider_count; i++)
    {
        const slider  *s      = &m.sliders[i];
        const uint8_t *v      = volume_of(s);
        int            x      = p.column + 2 + (int)i * SLIDER_WIDTH + (i ? 2 : 0);
        bool           focus  = (int)i == m.focus;
        bool           linked = *linked_of(s);

        draw_bar(x + 2, v[0], focus);
        draw_bar(x + 6, v[1], focus);

        // L and R under the bars: the one Up and Down move, unlinked, stands out.
        tui_put(&m.screen, bottom + 1, x + 2, 'L', focus && (linked || m.side == 0) ? t->list_selected : t->dialog);
        tui_put(&m.screen, bottom + 1, x + 6, 'R', focus && (linked || m.side == 1) ? t->list_selected : t->dialog);

        const char *name = s->device == SYSTEM ? "System" : mixer_control_names[s->control];

        snprintf(text, sizeof(text), "%-*s", SLIDER_WIDTH - 2, name);
        tui_text(&m.screen, bottom + 2, x, SLIDER_WIDTH - 2, text, focus ? t->list_selected : t->dialog, true);
        snprintf(text, sizeof(text), "%3u %3u", v[0], v[1]);
        tui_text(&m.screen, bottom + 3, x + 1, 8, text, t->dialog, true);
        tui_text(&m.screen, bottom + 4, x + 1, 8,
                 muted_of(s)[0] || muted_of(s)[1] ? " muted"
                 : linked                         ? ""
                                                  : "unlinked",
                 t->dialog, true);
    }

    // The system volume is over every card's: a line sets it apart.
    if(m.slider_count > 1)
        for(int r = top; r <= bottom + 4; r++)
            tui_put(&m.screen, r, p.column + 2 + SLIDER_WIDTH, tui_line(&m.screen, 0xB3), t->dialog);
}

/** Moves the focused slider's value (or the side Up and Down move) by @p delta, or to @p to when not negative. */
static void change(int delta, int to)
{
    if(m.focus < 0) return;

    slider  *s = &m.sliders[m.focus];
    uint8_t *v = volume_of(s);

    for(int side = 0; side < 2; side++)
    {
        if(!*linked_of(s) && side != m.side) continue;

        int value = to >= 0 ? to : v[side] + delta;

        v[side] = (uint8_t)(value < 0 ? 0 : value > 100 ? 100 : value);
    }

    muted_of(s)[0] = muted_of(s)[1] = 0;
    apply(s);
}

static void toggle_mute(void)
{
    if(m.focus < 0) return;

    slider  *s = &m.sliders[m.focus];
    uint8_t *v = volume_of(s), *saved = muted_of(s);

    if(saved[0] || saved[1])
    {
        v[0]     = saved[0];
        v[1]     = saved[1];
        saved[0] = saved[1] = 0;
    }
    else
    {
        saved[0] = v[0] ? v[0] : 1;
        saved[1] = v[1] ? v[1] : 1;
        v[0] = v[1] = 0;
    }

    apply(s);
}

static void mixer_key(uint16_t key)
{
    switch(key)
    {
        case TUI_KEY_LEFT:
        case TUI_KEY_RIGHT:
        {
            int way = key == TUI_KEY_LEFT ? -1 : 1;

            if(m.focus < 0)
            {
                if(m.count > 1)
                {
                    m.card = (m.card + way + (int)m.count) % (int)m.count;
                    build_sliders();
                }

                return;
            }

            // Unlinked, the arrows go through each side first.
            if(!*linked_of(&m.sliders[m.focus]) && m.side == (way > 0 ? 0 : 1))
            {
                m.side += way;
                return;
            }

            int next = m.focus + way;

            if(next >= 0 && next < (int)m.slider_count)
            {
                m.focus = next;
                m.side  = way > 0 ? 0 : 1;
            }

            return;
        }
        case '\t':
            m.focus = m.focus + 1 < (int)m.slider_count ? m.focus + 1 : (m.count ? -1 : 0);
            m.side  = 0;
            return;
        case TUI_KEY_BACKTAB:
            m.focus = m.focus > (m.count ? -1 : 0) ? m.focus - 1 : (int)m.slider_count - 1;
            m.side  = 0;
            return;
        case TUI_KEY_UP:
            change(STEP, -1);
            return;
        case TUI_KEY_DOWN:
            change(-STEP, -1);
            return;
        case TUI_KEY_PAGE_UP:
            change(10, -1);
            return;
        case TUI_KEY_PAGE_DOWN:
            change(-10, -1);
            return;
        case TUI_KEY_HOME:
            change(0, 100);
            return;
        case TUI_KEY_END:
            change(0, 0);
            return;
        case ' ':
            if(m.focus >= 0) *linked_of(&m.sliders[m.focus]) ^= true;

            m.side = 0;
            return;
        case 'm':
        case 'M':
            toggle_mute();
            return;
    }
}

/** The mouse on the Mixer tab: a press or a drag on a bar sets it there; the wheel moves the slider under it. */
static void mixer_mouse(const tui_event *e)
{
    tui_rect p = panel();
    int      top, bottom;

    bar_rows(&top, &bottom);

    if(e->pressed && e->row == p.row + 1)
    {
        m.focus = -1;
        return;
    }

    for(unsigned i = 0; i < m.slider_count; i++)
    {
        int x = p.column + 2 + (int)i * SLIDER_WIDTH + (i ? 2 : 0);

        if(e->column < x || e->column >= x + SLIDER_WIDTH - 2) continue;

        if(e->wheel)
        {
            m.focus = (int)i;
            change(-e->wheel * STEP, -1);
            return;
        }

        if(!(e->buttons & TUI_MOUSE_LEFT) || e->row < top || e->row > bottom) return;

        int side = e->column >= x + 6 ? 1 : e->column >= x + 2 && e->column < x + 4 ? 0 : -1;

        if(side < 0) return;

        m.focus = (int)i;
        m.side  = side;
        change(0, (bottom - e->row + 1) * 100 / bar_height());
        return;
    }
}

/// The Devices and Test tabs: a list of outputs and one of inputs.

static void draw_list(int which, const char *title, int column, int width, int chosen)
{
    const tui_theme *t = theme();
    tui_rect         p = panel();
    int              items[DEVICES];
    unsigned         n = list_of(which, items);
    char             text[96];

    tui_text(&m.screen, p.row + 1, column, width, title, t->dialog, true);

    if(!n)
        tui_text(&m.screen, p.row + 3, column, width, which ? "No device records." : "No sound card.", t->dialog, true);

    for(unsigned i = 0; i < n; i++)
    {
        bool cursor = (int)i == m.cursor[which];

        snprintf(text, sizeof(text), "%s %u. %s",
                 chosen < 0           ? " "
                 : items[i] == chosen ? "(\x07)"
                                      : "( )",
                 (unsigned)m.devices[items[i]].index, m.devices[items[i]].info.name);
        tui_text(&m.screen, p.row + 3 + (int)i, column, width, chosen < 0 ? text + 2 : text,
                 cursor && m.focus == which ? t->list_selected : t->dialog, true);
    }
}

/** The details of the device under the focused list's cursor. */
static void draw_details(int row)
{
    tui_rect p = panel();
    int      items[DEVICES];
    unsigned n = list_of(m.focus, items);
    char     text[160];

    if(m.cursor[m.focus] >= (int)n) return;

    const device *d    = &m.devices[items[m.cursor[m.focus]]];
    int           used = snprintf(text, sizeof(text), "%u Hz, %s; volumes:", d->info.rate,
                                  d->info.input ? "plays and records" : "plays");

    for(unsigned c = 0; c < MIXER_CONTROLS; c++)
        if(d->info.volumes & (1u << c))
            used += snprintf(text + used, sizeof(text) - (size_t)used, " %s", mixer_control_names[c]);

    snprintf(text + used, sizeof(text) - (size_t)used, "; %u stream%s open", d->info.streams,
             d->info.streams == 1 ? "" : "s");
    tui_text(&m.screen, row, p.column + 2, p.columns - 4, text, theme()->dialog, true);
}

static void draw_devices(void)
{
    tui_rect p    = panel();
    int      half = (p.columns - 4) / 2;

    draw_list(0, "Plays on:", p.column + 2, half - 2, default_device(DOS64_AUDIO_DEFAULT_OUTPUT));
    draw_list(1, "Records from:", p.column + 2 + half, half - 2, default_device(DOS64_AUDIO_DEFAULT_INPUT));
    draw_details(p.row + 4 + DEVICES / 2 + 2);
    tui_text(&m.screen, p.row + p.rows - 2, p.column + 2, p.columns - 4,
             "Programs and beeps play and record on these, unless they name another device.", theme()->dialog, true);
}

static void list_key(uint16_t key, bool *chosen)
{
    int      items[DEVICES];
    unsigned n = list_of(m.focus, items);

    *chosen = false;

    switch(key)
    {
        case '\t':
        case TUI_KEY_BACKTAB:
        case TUI_KEY_LEFT:
        case TUI_KEY_RIGHT:
            m.focus ^= 1;
            return;
        case TUI_KEY_UP:
            if(m.cursor[m.focus] > 0) m.cursor[m.focus]--;
            return;
        case TUI_KEY_DOWN:
            if(m.cursor[m.focus] + 1 < (int)n) m.cursor[m.focus]++;
            return;
        case ' ':
        case '\r':
            *chosen = m.cursor[m.focus] < (int)n;
            return;
    }
}

/** The device under the focused list's cursor, in devices[], or -1. */
static int cursor_device(void)
{
    int      items[DEVICES];
    unsigned n = list_of(m.focus, items);

    return m.cursor[m.focus] < (int)n ? items[m.cursor[m.focus]] : -1;
}

/** A click on a list's item: the focus and the cursor there, and true. */
static bool list_mouse(const tui_event *e)
{
    tui_rect p    = panel();
    int      half = (p.columns - 4) / 2, items[DEVICES];

    if(!e->pressed || e->row < p.row + 3) return false;

    int which = e->column >= p.column + 2 + half ? 1 : 0, at = e->row - p.row - 3;

    if(at >= (int)list_of(which, items)) return false;

    m.focus         = which;
    m.cursor[which] = at;
    return true;
}

static void choose_default(void)
{
    int d = cursor_device();

    if(d < 0) return;

    dos64_audio_set_default(m.focus ? DOS64_AUDIO_DEFAULT_INPUT : DOS64_AUDIO_DEFAULT_OUTPUT,
                            (unsigned)m.devices[d].index);
    m.changed = true;
}

/// The Test tab.

static void draw_test(void)
{
    tui_rect p    = panel();
    int      half = (p.columns - 4) / 2;

    draw_list(0, "Play a tone on:", p.column + 2, half - 2, -1);
    draw_list(1, "Record from:", p.column + 2 + half, half - 2, -1);
    tui_text(&m.screen, p.row + p.rows - 2, p.column + 2, p.columns - 4,
             "Enter: a tone left then right, or 3 s recorded and played back.", theme()->dialog, true);
}

/** The test's line and bar, below the lists. */
static void test_line(const char *text, int row_offset, uint64_t value, uint64_t maximum)
{
    const tui_theme *t   = theme();
    tui_rect         p   = panel();
    int              row = p.row + 4 + DEVICES / 2 + 1 + row_offset, width = p.columns - 26;

    tui_text(&m.screen, row, p.column + 2, 18, text, t->dialog, true);

    uint64_t done = maximum ? value * (uint64_t)width / maximum : 0;

    for(int i = 0; i < width; i++)
        tui_put(&m.screen, row, p.column + 22 + i, tui_line(&m.screen, (uint64_t)i < done ? 0xDB : 0xB0),
                (uint64_t)i < done ? t->progress_done : t->progress);
}

/** Whether Esc was pressed, for the tests, which take no other key. */
static bool test_stopped(void)
{
    tui_event e;

    while(tui_event_next(&m.screen, &e, false))
        if(e.kind == TUI_EVENT_KEY && e.key == 27) return true;

    return false;
}

/** Plays @p frames 16-bit stereo frames of @p samples on @p device, with a bar labelled @p what: false if stopped. */
static bool play(int device, const int16_t *samples, uint32_t frames, const char *what)
{
    dos64_audio_format format = {TEST_RATE, 2, 16, 0, 0};
    int64_t            stream = dos64_audio_open(device, &format);

    if(stream < 0)
    {
        tui_message(&m.screen, "Test", "The device cannot play now.", "OK", true);
        return false;
    }

    dos64_audio_set_option(stream, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    uint32_t done    = 0;
    bool     stopped = false;

    while(done < frames && !(stopped = test_stopped()))
    {
        int64_t n = dos64_audio_write(stream, samples + 2 * done, (frames - done) * 4u);

        if(n < 0) break;

        done += (uint32_t)n / 4;
        test_line(what, 0, done, frames);
        tui_flush(&m.screen);
        dos64_sleep(20);
    }

    dos64_audio_close(stream, stopped ? 0 : DOS64_AUDIO_CLOSE_DRAIN);
    return !stopped;
}

static void test_output(int d)
{
    uint32_t frames  = TEST_RATE * 2;
    int16_t *samples = malloc(frames * 4);

    if(!samples) return;

    // A second on the left, then one on the right.
    for(uint32_t f = 0; f < frames; f++)
    {
        int16_t v          = (int16_t)(12000 * sin(2 * M_PI * 440 * f / TEST_RATE));
        samples[2 * f]     = f < TEST_RATE ? v : 0;
        samples[2 * f + 1] = f < TEST_RATE ? 0 : v;
    }

    play(m.devices[d].index, samples, frames, "Left, then right");
    free(samples);
}

static void test_input(int d)
{
    uint32_t           frames = TEST_RATE * 3, done = 0;
    int16_t           *samples = malloc(frames * 4);
    dos64_audio_format format  = {TEST_RATE, 2, 16, DOS64_AUDIO_INPUT, 0};
    int64_t            stream  = samples ? dos64_audio_open(m.devices[d].index, &format) : -1;
    bool               stopped = false;

    if(stream < 0)
    {
        free(samples);
        tui_message(&m.screen, "Test", "The device cannot record now.", "OK", true);
        return;
    }

    dos64_audio_set_option(stream, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    // Each side's level: the loudest sample of what came since, and a bar that falls back slowly.
    unsigned level[2] = {0, 0};
    int64_t  since    = dos64_ticks();
    bool     silent   = false;

    while(done < frames && !(stopped = test_stopped()))
    {
        int64_t n = dos64_audio_read(stream, samples + 2 * done, (frames - done) * 4u);

        if(n < 0) break;

        // A device that sends nothing for two seconds records nothing.
        if(n > 0)
            since = dos64_ticks();
        else if(dos64_ticks() - since > 2000)
        {
            silent = true;
            break;
        }

        for(uint32_t f = done; f < done + (uint32_t)n / 4; f++)
            for(int side = 0; side < 2; side++)
            {
                unsigned v = (unsigned)abs(samples[2 * f + side]);

                if(v > level[side]) level[side] = v;
            }

        done += (uint32_t)n / 4;
        test_line("Recording", 0, done, frames);
        test_line("Left level", 1, level[0], 32768);
        test_line("Right level", 2, level[1], 32768);
        tui_flush(&m.screen);
        level[0] = level[0] * 3 / 4;
        level[1] = level[1] * 3 / 4;
        dos64_sleep(50);
    }

    dos64_audio_close(stream, 0);

    if(silent)
        tui_message(&m.screen, "Test", "The device sends nothing to record.", "OK", true);
    else if(!stopped && done)
        play(-1, samples, done, "Playing it back");

    free(samples);
}

/// The VDM tab.

#define VDM_VALUE_COLUMN 24

static void draw_vdm(void)
{
    const tui_theme *t = theme();
    tui_rect         p = panel();
    char             text[96];

    for(unsigned i = 0; i < VDM_SETTINGS; i++)
    {
        const vdm_setting *s       = &vdm_settings[i];
        const vdm_value   *v       = &m.vdm[i];
        bool               focused = (int)i == m.vdm_row;
        int                row     = p.row + 1 + (int)i;

        snprintf(text, sizeof(text), "%s", v->chosen >= 0 ? s->choices[v->chosen].label : v->other);
        tui_text(&m.screen, row, p.column + 2, VDM_VALUE_COLUMN - 2, s->label, t->dialog, true);
        tui_text(&m.screen, row, p.column + VDM_VALUE_COLUMN, 2, focused ? "< " : "  ", t->dialog, true);
        tui_text(&m.screen, row, p.column + VDM_VALUE_COLUMN + 2, 34, text, focused ? t->list_selected : t->dialog,
                 true);
        tui_text(&m.screen, row, p.column + VDM_VALUE_COLUMN + 36, 2, focused ? " >" : "  ", t->dialog, true);
    }

    tui_text(&m.screen, p.row + p.rows - 3, p.column + 2, p.columns - 4,
             "DOS programs started after F2 saves take these settings; a program's", t->dialog, true);
    tui_text(&m.screen, p.row + p.rows - 2, p.column + 2, p.columns - 4,
             "NAME.VDM beside it, or \\DOS64\\VDM\\PROGRAMS\\NAME.INI, overrides them.", t->dialog, true);
}

/** Moves the focused setting to its next or previous choice. */
static void vdm_change(int way)
{
    const vdm_setting *s = &vdm_settings[m.vdm_row];
    vdm_value         *v = &m.vdm[m.vdm_row];

    // Another value goes to the first choice, or the last.
    if(v->chosen < 0)
        v->chosen = way > 0 ? 0 : (int)s->count - 1;
    else
        v->chosen = (v->chosen + way + (int)s->count) % (int)s->count;

    v->changed    = true;
    m.vdm_changed = true;
}

static void vdm_key(uint16_t key)
{
    switch(key)
    {
        case TUI_KEY_UP:
        case TUI_KEY_BACKTAB:
            m.vdm_row = (m.vdm_row + VDM_SETTINGS - 1) % VDM_SETTINGS;
            return;
        case TUI_KEY_DOWN:
        case '\t':
            m.vdm_row = (m.vdm_row + 1) % VDM_SETTINGS;
            return;
        case TUI_KEY_HOME:
            m.vdm_row = 0;
            return;
        case TUI_KEY_END:
            m.vdm_row = VDM_SETTINGS - 1;
            return;
        case TUI_KEY_LEFT:
            vdm_change(-1);
            return;
        case TUI_KEY_RIGHT:
        case ' ':
        case '\r':
            vdm_change(1);
            return;
    }
}

/** A click on a setting chooses it; on its value, the next choice too, or the previous one on the left arrow. */
static void vdm_mouse(const tui_event *e)
{
    tui_rect p   = panel();
    int      row = e->row - p.row - 1;

    if(!e->pressed || row < 0 || row >= VDM_SETTINGS) return;

    m.vdm_row = row;

    if(e->column >= p.column + VDM_VALUE_COLUMN && e->column < p.column + VDM_VALUE_COLUMN + 38)
        vdm_change(e->column < p.column + VDM_VALUE_COLUMN + 2 ? -1 : 1);
}

/// The screen.

static void draw(void)
{
    const tui_theme *t = theme();
    tui_rect         p = panel();

    draw_tabs();
    tui_fill(&m.screen, (tui_rect){1, 0, (int)m.screen.rows - 2, (int)m.screen.columns}, ' ', t->desktop);
    tui_fill(&m.screen, p, ' ', t->dialog);
    tui_frame(&m.screen, p, t->dialog, false, tab_labels[m.tab] + 1, t->dialog_title);
    tui_shadow(&m.screen, p);

    if(m.tab == TAB_MIXER)
        draw_mixer();
    else if(m.tab == TAB_DEVICES)
        draw_devices();
    else if(m.tab == TAB_TEST)
        draw_test();
    else
        draw_vdm();

    tui_cursor(&m.screen, 0, 0, false);
    tui_status(&m.screen, m.tab == TAB_MIXER     ? "&F1=Help  F2=Save  Esc=Exit  Arrows=Volume  Space=Link  M=Mute"
                          : m.tab == TAB_DEVICES ? "&F1=Help  F2=Save  Esc=Exit  Tab=Other list  Enter=Choose"
                          : m.tab == TAB_TEST    ? "&F1=Help  F2=Save  Esc=Exit  Tab=Other list  Enter=Test"
                                                 : "&F1=Help  F2=Save  Esc=Exit  Up, Down=Setting  Left, Right=Choice");
    tui_flush(&m.screen);
}

static void switch_tab(int tab)
{
    m.tab   = tab;
    m.focus = tab == TAB_MIXER ? (m.count ? 1 : 0) : 0;
    m.side  = 0;

    if(tab == TAB_MIXER) build_sliders();
}

static void help(void)
{
    tui_message(&m.screen, "MIXER",
                "Alt with a tab's letter, or a click on it, shows the tab.\n"
                "\n"
                "Mixer: Left and Right go through the sliders, Up and Down\n"
                "move one by 2, Page Up and Page Down by 10, Home and End to\n"
                "100 and 0. Space unlinks the left and right sides, M mutes.\n"
                "Tab reaches the card's name, where Left and Right change it.\n"
                "\n"
                "Devices: Enter or Space makes the device the one programs\n"
                "and beeps play or record on. Test: Enter tests it.\n"
                "VDM: Up and Down choose a setting of the sound cards the\n"
                "VDM emulates, Left and Right its value.\n"
                "\n"
                "Volumes and devices apply at once. F2 saves them in\n"
                "MIXER.INI, which MIXER /LOAD sets again, as AUTOEXEC.BAT\n"
                "can at start-up, and the VDM's settings in VDM.INI.",
                "OK", false);
}

/** Asks whether to save before leaving: false to stay. */
/** Saves MIXER.INI and, when its settings changed, VDM.INI, saying which cannot be written: false then. */
static bool save_all(void)
{
    if(!save())
    {
        tui_message(&m.screen, "MIXER", "MIXER.INI cannot be written.", "OK", true);
        return false;
    }

    if(m.vdm_changed && !save_vdm())
    {
        tui_message(&m.screen, "MIXER", "VDM.INI cannot be written.", "OK", true);
        return false;
    }

    return true;
}

static bool may_leave(void)
{
    if(!m.changed && !m.vdm_changed) return true;

    int answer = tui_message(&m.screen, "MIXER", "Save the settings?", "&Yes|&No|Cancel", false);

    if(answer == 2) return false;

    return answer != 0 || save_all();
}

static int run(bool mono)
{
    if(!tui_dos64_open(&m.screen, mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("MIXER: the screen cannot be used\n");
        return 1;
    }

    read_ini();
    read_devices();
    vdm_location();
    find_soundfonts();
    read_vdm();

    for(int d = 0; d <= DEVICES; d++)
        for(int c = 0; c < MIXER_CONTROLS; c++) m.linked[d][c] = true;

    m.card = 0;
    switch_tab(TAB_MIXER);

    for(;;)
    {
        tui_event e;

        draw();

        if(!tui_event_next(&m.screen, &e, true)) continue;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            if(e.pressed && e.row == 0 && tab_at(e.column) >= 0)
                switch_tab(tab_at(e.column));
            else if(m.tab == TAB_MIXER)
                mixer_mouse(&e);
            else if(m.tab == TAB_VDM)
                vdm_mouse(&e);
            else if(list_mouse(&e))
            {
                if(m.tab == TAB_DEVICES)
                    choose_default();
                else if(e.double_click)
                    m.focus ? test_input(cursor_device()) : test_output(cursor_device());
            }

            continue;
        }

        if(e.kind != TUI_EVENT_KEY) continue;

        if(e.modifiers & TUI_MOD_ALT)
        {
            for(int i = 0; i < TABS; i++)
                if(e.key == (uint16_t)tui_label_hotkey(tab_labels[i])) switch_tab(i);

            if(e.key == 'X' && may_leave()) break;

            continue;
        }

        if(e.key == 27)
        {
            if(may_leave()) break;

            continue;
        }

        if(e.key == TUI_KEY_F1)
            help();
        else if(e.key == TUI_KEY_F1 + 1)
            save_all();
        else if(m.tab == TAB_MIXER)
            mixer_key(e.key);
        else if(m.tab == TAB_VDM)
            vdm_key(e.key);
        else
        {
            bool chosen;

            list_key(e.key, &chosen);

            if(chosen && m.tab == TAB_DEVICES)
                choose_default();
            else if(chosen)
                m.focus ? test_input(cursor_device()) : test_output(cursor_device());

            read_devices();
        }
    }

    tui_dos64_close(&m.screen);
    return 0;
}

int main(int argc, char **argv)
{
    bool do_load = false, mono = false;

    for(int i = 1; i < argc; i++)
    {
        if(!dos64_stricmp(argv[i], "/LOAD"))
            do_load = true;
        else if(!dos64_stricmp(argv[i], "/B"))
            mono = true;
        else
        {
            if(strcmp(argv[i], "/?")) printf("Invalid switch - %s\n\n", argv[i]);

            printf("Sets the sound cards' volumes and the devices that play and record.\n\n"
                   "MIXER [/LOAD] [/B]\n\n"
                   "  /LOAD  Sets the volumes and devices that MIXER.INI keeps, without the screen.\n"
                   "  /B     Uses the colours of a monochrome screen.\n");
            return strcmp(argv[i], "/?") ? 1 : 0;
        }
    }

    ini_location(argc ? argv[0] : "");
    return do_load ? load() : run(mono);
}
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
 * @file wifi_ui.c
 * @brief NET SCAN's dialog: the networks heard, to join one, with lib/tui.
 *
 * NET SCAN scans with a progress window that Esc stops, then lists the networks heard, one line per name, the
 * strongest first, the one joined marked with '*', and under the list the selected network's access point and what
 * Enter does with it. Enter (Join) joins it: an open network at once, a WPA2 or WPA3 one after its passphrase, asked
 * for in a field that shows a '*' for each character and wiped once the 802.11 layer has it; a network of a security
 * DOS64 does not do, or that hides its name, is not joined, and a message says why. A progress window shows the join's
 * phases until DHCP gives an address, and Esc stops it; a failure is told in plain words, with Retry, or Retype for a
 * wrong passphrase. A join that connected asks whether to join the network again when DOS64 starts, which Yes saves
 * in NET.CFG with its passphrase, unless NET.CFG has it already. F5 (Rescan) scans again, Leave leaves the network
 * joined, F1 (Help) tells the keys, Esc (Cancel) ends. The dialog takes the screen as it is and puts it back; a join
 * that connected ends it, and is told on the console.
 */

#include <stdio.h>
#include <string.h>

#include <tui/dos64.h>
#include <tui/tui.h>

#include "net.h"

/** The dialog's width: the list's lines, its frame, and the dialog's. */
#define DIALOG_COLUMNS (WIFI_LINE_WIDTH + 5)

/** The rows of the dialog that are not the list's. */
#define DIALOG_OTHER_ROWS 8

/** The width of a message's lines, which the message box frames within 80 columns. */
#define MESSAGE_WIDTH 66

enum
{
    ID_JOIN = 1,
    ID_RESCAN,
    ID_LEAVE,
    ID_HELP,
    ID_CANCEL,
};

/** What the dialog shows. */
typedef struct
{
    unsigned                    index;
    const dos64_wifi_interface *info;
    wifi_entry                  entries[WIFI_NETWORKS_MAX];
    char                        lines[WIFI_NETWORKS_MAX][WIFI_LINE_WIDTH + 1];
    const char                 *items[WIFI_NETWORKS_MAX];
    unsigned                    count;
    dos64_wifi_state            state;
    bool                        joined;        ///< The interface has joined a network, or is joining one.
    uint32_t                    address;       ///< The joined network's address, once DHCP gave it.
    bool                        scan_refused;  ///< The last scan was not done, as a network was joined.
    const tui_control          *list;          ///< The list, while the dialog runs.
} wifi_view;

static tui_screen screen;
static wifi_view  view;

/** @p text for a label: each '&' doubled, so that none marks a letter. */
static void escape(const char *text, char *out, size_t size)
{
    size_t n = 0;

    for(; *text && n + 2 < size; text++)
    {
        if(*text == '&') out[n++] = '&';

        out[n++] = *text;
    }

    out[n] = '\0';
}

/** @p text broken between words into lines of at most @p width characters, for a message box. */
static void wrap(const char *text, char *out, size_t size, size_t width)
{
    size_t n = 0, column = 0;

    while(*text && n + 2 < size)
    {
        if(*text == '\n')
        {
            out[n++] = *text++;
            column   = 0;
            continue;
        }

        // A word that does not fit on the line goes to the next.
        size_t word = strcspn(text, " \n");

        if(*text == ' ' && column && column + 1 + strcspn(text + 1, " \n") > width)
        {
            out[n++] = '\n';
            column   = 0;
            text++;
            continue;
        }

        size_t take = word ? word : 1;

        if(n + take + 1 >= size) take = size - n - 2;

        memcpy(out + n, text, take);
        n += take;
        column += take;
        text += take;
    }

    out[n] = '\0';
}

static void message(const char *title, const char *text, bool error)
{
    char wrapped[512];

    wrap(text, wrapped, sizeof(wrapped), MESSAGE_WIDTH);
    tui_message(&screen, title, wrapped, "OK", error);
}

/** Reads the connection and the networks heard, and makes the list's lines. */
static void refresh(wifi_view *v)
{
    // Small squares and dots: whole blocks would join the bars of the lines above and below into one shape.
    uint8_t lit = tui_line(&screen, 0xFE), unlit = tui_line(&screen, 0xFA);

    v->joined  = wifi_joined(v->index, &v->state);
    v->address = v->joined ? wifi_address(&v->state) : 0;
    v->count   = wifi_heard(v->index, v->entries, WIFI_NETWORKS_MAX);

    for(unsigned i = 0; i < v->count; i++)
    {
        bool joined = v->joined && wifi_is_named(&v->entries[i], v->state.ssid, v->state.ssid_length);

        wifi_line(&v->entries[i], joined, (char)lit, (char)unlit, v->lines[i], sizeof(v->lines[i]));
        v->items[i] = v->lines[i];
    }
}

/** The progress window of a scan. */
typedef struct
{
    tui_dialog  *dialog;
    tui_control *bar;
} scan_window;

/** Shows how long the scan has taken; true to stop waiting for it, on Esc. */
static bool scan_stop(void *context, unsigned waited_ms)
{
    scan_window *w = context;
    tui_event    e;

    w->bar->value = waited_ms < w->bar->maximum ? waited_ms : w->bar->maximum;
    tui_dialog_draw(&screen, w->dialog);
    tui_flush(&screen);

    while(tui_event_next(&screen, &e, false))
        if(e.kind == TUI_EVENT_KEY && (e.key == 27 || e.key == '\r' || e.key == ' ')) return true;

    return false;
}

/** Scans, with a progress window; a scan refused while a network is joined is noted. */
static void scan(wifi_view *v)
{
    char what[64];

    snprintf(what, sizeof(what), "Scanning with %s, %s...", v->info->name, v->info->driver);

    // About 200 ms a channel, as the 802.11 layer dwells on each; the bar stays full past that.
    uint64_t expected = (uint64_t)v->info->channel_count * 200;

    if(expected < 2000) expected = 2000;

    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .width = 44, .label = what},
        {.kind = TUI_PROGRESS, .row = 3, .column = 2, .width = 44, .maximum = expected},
        {.kind = TUI_BUTTON, .row = 5, .column = 20, .label = "Stop", .id = 0, .is_cancel = true},
    };
    tui_dialog  dialog = {.title    = "Wi-Fi Networks",
                          .row      = -1,
                          .column   = -1,
                          .rows     = 8,
                          .columns  = 50,
                          .controls = controls,
                          .count    = 3,
                          .focus    = 2};
    scan_window window = {&dialog, &controls[1]};

    tui_status(&screen, "&Esc=Stop scanning");

    uint16_t *saved = tui_dialog_show(&screen, &dialog);
    int64_t   r     = wifi_scan_wait(v->index, scan_stop, &window);

    tui_dialog_hide(&screen, &dialog, saved);
    v->scan_refused = r == -DOS64_E_NOT_READY;

    if(r < 0 && !v->scan_refused)
    {
        char text[96];

        snprintf(text, sizeof(text), "%s cannot scan: error %lld.", v->info->name, (long long)-r);
        message("Wi-Fi Networks", text, true);
    }
}

/** The two lines under the list: the selected network's access point, and what Enter does with it. */
static void paint_hint(tui_screen *s, int row, int column, int width, int height, void *context)
{
    const wifi_view *v         = context;
    uint8_t          a         = s->theme->dialog;
    char             first[96] = "", second[96] = "";

    tui_fill(s, (tui_rect){row, column, height, width}, ' ', a);

    if(!v->count || !v->list || v->list->selected < 0 || v->list->selected >= (int)v->count)
        snprintf(first, sizeof(first), "%s",
                 v->scan_refused ? "The card cannot scan while it has joined a network: Leave it first."
                                 : "No network was heard. Rescan (F5) scans again.");
    else
    {
        const wifi_entry         *e        = &v->entries[v->list->selected];
        const dos64_wifi_network *n        = &e->network;
        char                      more[24] = "";
        unsigned                  security = n->security;

        if(e->access_points > 1) snprintf(more, sizeof(more), ", strongest of %u", e->access_points);

        snprintf(first, sizeof(first), "Access point %02X:%02X:%02X:%02X:%02X:%02X, channel %u of %s%s%s%s",
                 n->bssid[0], n->bssid[1], n->bssid[2], n->bssid[3], n->bssid[4], n->bssid[5], n->channel,
                 wifi_band(n->mhz), n->he ? ", 802.11ax" : "",
                 n->flags & DOS64_WIFI_NETWORK_REPORTED ? ", reported by a neighbour" : "", more);

        if(!n->ssid_length)
            snprintf(second, sizeof(second), "It hides its name, which DOS64 cannot ask for yet: it cannot join it.");
        else if(v->joined && wifi_is_named(e, v->state.ssid, v->state.ssid_length))
            snprintf(second, sizeof(second), "%s",
                     v->state.state == DOS64_WIFI_STATE_CONNECTED ? "Joined. Leave leaves it."
                                                                  : "Being joined. Leave stops it.");
        else if(!wifi_joinable(security))
            snprintf(second, sizeof(second), "%s is not supported yet: open, WPA2 and WPA3 networks are.",
                     wifi_security_name(security));
        else if(security)
            snprintf(second, sizeof(second), "Enter asks for its passphrase, then joins it.");
        else
            snprintf(second, sizeof(second), "An open network: Enter joins it at once.");
    }

    tui_text(s, row, column, width, first, a, true);

    if(height > 1) tui_text(s, row + 1, column, width, second, a, true);
}

/** Runs the list: the button or key chosen, with the network selected in @p selected and the first shown in @p top. */
static int run_list(wifi_view *v, int *selected, int *top)
{
    int  height = (int)screen.rows - 3 - DIALOG_OTHER_ROWS;
    char info[96], joined[160], name[33], escaped[80], heading[96], address[16];

    if(height < 4) height = 4;

    snprintf(info, sizeof(info), "%s, %s: %u network%s heard%s.", v->info->name, v->info->driver, v->count,
             v->count == 1 ? "" : "s", v->scan_refused ? " lately" : "");

    wifi_name(v->state.ssid, v->state.ssid_length, name);
    escape(name, escaped, sizeof(escaped));

    if(!v->joined)
        snprintf(joined, sizeof(joined), "Not joined to a network.");
    else if(v->state.state != DOS64_WIFI_STATE_CONNECTED)
        snprintf(joined, sizeof(joined), "Joining %s...", escaped);
    else if(v->address)
    {
        wifi_ipv4(v->address, address);
        snprintf(joined, sizeof(joined), "Joined %s (%s), address %s.", escaped, wifi_security_name(v->state.security),
                 address);
    }
    else
        snprintf(joined, sizeof(joined), "Joined %s (%s), waiting for an address from DHCP.", escaped,
                 wifi_security_name(v->state.security));

    wifi_heading(heading, sizeof(heading), 2, true);

    int buttons = height + 5, left = (DIALOG_COLUMNS - 2 - 53) / 2;

    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 0, .column = 1, .width = DIALOG_COLUMNS - 4, .label = info},
        {.kind = TUI_LABEL, .row = 1, .column = 1, .width = DIALOG_COLUMNS - 4, .label = joined},
        {.kind     = TUI_LIST,
         .row      = 3,
         .column   = 0,
         .width    = DIALOG_COLUMNS - 2,
         .height   = height,
         .label    = heading,
         .items    = v->items,
         .count    = v->count,
         .selected = *selected,
         .top      = *top},
        {.kind    = TUI_CANVAS,
         .row     = 3 + height,
         .column  = 1,
         .width   = DIALOG_COLUMNS - 4,
         .height  = 2,
         .paint   = paint_hint,
         .context = v},
        {.kind       = TUI_BUTTON,
         .row        = buttons,
         .column     = left,
         .label      = "&Join",
         .id         = ID_JOIN,
         .is_default = true,
         .disabled   = !v->count},
        {.kind = TUI_BUTTON, .row = buttons, .column = left + 10, .label = "&Rescan", .id = ID_RESCAN},
        {.kind     = TUI_BUTTON,
         .row      = buttons,
         .column   = left + 22,
         .label    = "&Leave",
         .id       = ID_LEAVE,
         .disabled = !v->joined},
        {.kind = TUI_BUTTON, .row = buttons, .column = left + 33, .label = "&Help", .id = ID_HELP},
        {.kind      = TUI_BUTTON,
         .row       = buttons,
         .column    = left + 43,
         .label     = "Cancel",
         .id        = ID_CANCEL,
         .is_cancel = true},
    };
    static const tui_dialog_key keys[] = {
        {    TUI_KEY_F1,   ID_HELP, 0},
        {TUI_KEY_F1 + 4, ID_RESCAN, 0}
    };
    tui_dialog dialog = {.title     = "Wi-Fi Networks",
                         .row       = -1,
                         .column    = -1,
                         .rows      = height + DIALOG_OTHER_ROWS,
                         .columns   = DIALOG_COLUMNS,
                         .controls  = controls,
                         .count     = sizeof(controls) / sizeof(controls[0]),
                         .focus     = 2,
                         .keys      = keys,
                         .key_count = 2};

    // Space for the list's lines, and the dialog's shadow, on a screen narrower than 80 columns.
    if((int)screen.columns < DIALOG_COLUMNS + 2) dialog.column = 0;

    tui_status(&screen, "&F1=Help  &Enter=Join  &F5=Rescan  &Esc=Cancel");

    v->list = &controls[2];

    int r = tui_dialog_run(&screen, &dialog);

    // The windows a choice opens, the passphrase's, the join's and the messages, open over the list, not over the
    // console the dialog put back.
    if(r != ID_CANCEL && r != TUI_DIALOG_ESCAPE)
    {
        tui_dialog_draw(&screen, &dialog);
        tui_flush(&screen);
    }

    v->list   = NULL;
    *selected = controls[2].selected;
    *top      = controls[2].top;
    return r;
}

static void help(void)
{
    tui_message(&screen, "Wi-Fi Networks Help",
                "Choose a network with the arrows, and press Enter to join it.\n"
                "An open network is joined at once; for a WPA2 network, NET asks\n"
                "for its passphrase, which it never shows. Once joined, Yes keeps\n"
                "the network and its passphrase in NET.CFG, for DOS64 to join it\n"
                "when it starts; NET FORGET takes it out again.\n"
                "\n"
                "DOS64 does not join WEP, WPA, WPA3-only or Enterprise networks\n"
                "yet, nor networks that hide their name.\n"
                "\n"
                "F5 (Rescan) scans again; while it has joined a network, the card\n"
                "cannot scan: Leave (Alt+L) leaves the network first.\n"
                "Esc ends. NET JOIN and NET LEAVE join and leave from the command\n"
                "line, and NET SCAN /LIST lists the networks as a table.",
                "OK", false);
}

/** Asks for a network's passphrase, until its @p security takes it: false when cancelled, @p passphrase wiped. */
static bool ask_passphrase(const char *name, unsigned security, char *passphrase, size_t size)
{
    char escaped[80];

    escape(name, escaped, sizeof(escaped));
    passphrase[0] = '\0';

    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Type the passphrase of the network"},
        {.kind = TUI_LABEL, .row = 2, .column = 2, .width = 52, .label = escaped},
        {.kind = TUI_LABEL, .row = 4, .column = 2, .label = "&Passphrase:"},
        {.kind = TUI_FIELD, .row = 4, .column = 15, .width = 39, .text = passphrase, .size = size, .secret = true},
        {.kind = TUI_LABEL, .row = 5, .column = 15, .label = wifi_passphrase_rule(security)},
        {.kind = TUI_BUTTON, .row = 7, .column = 16, .label = "OK", .width = 10, .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 7, .column = 30, .label = "Cancel", .width = 10, .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = "Passphrase",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 10,
                         .columns  = 58,
                         .controls = controls,
                         .count    = sizeof(controls) / sizeof(controls[0]),
                         .focus    = 3};

    for(;;)
    {
        tui_status(&screen, "&Enter=Join  &Esc=Cancel");

        if(tui_dialog_run(&screen, &dialog) != 1)
        {
            wifi_wipe(passphrase, size);
            return false;
        }

        if(wifi_passphrase_fits(passphrase, security)) return true;

        char rule[80];

        snprintf(rule, sizeof(rule), "A passphrase of this network has %s", wifi_passphrase_rule(security));
        message("Passphrase", rule, true);
        dialog.focus           = 3;
        controls[3].select_all = true;
    }
}

/** Follows a join in a progress window until it ends, or Esc stops it: the phase it ended in. */
static wifi_phase follow_join(wifi_view *v, wifi_joining *join, const char *name)
{
    char what[96], escaped[80], phase_text[64] = "";

    escape(name, escaped, sizeof(escaped));
    snprintf(what, sizeof(what), "Joining %s with %s.", escaped, v->info->name);

    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .width = 52, .label = what},
        {.kind = TUI_LABEL, .row = 3, .column = 2, .width = 52, .label = phase_text},
        {.kind = TUI_PROGRESS, .row = 5, .column = 2, .width = 52, .maximum = WIFI_PHASE_DONE},
        {.kind = TUI_BUTTON, .row = 7, .column = 24, .label = "Stop", .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = "Joining",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 10,
                         .columns  = 58,
                         .controls = controls,
                         .count    = sizeof(controls) / sizeof(controls[0]),
                         .focus    = 3};

    tui_status(&screen, "&Esc=Stop joining");

    uint16_t  *saved = tui_dialog_show(&screen, &dialog);
    wifi_phase phase;

    for(;;)
    {
        phase = wifi_join_step(join);

        if(phase >= WIFI_PHASE_DONE) break;

        snprintf(phase_text, sizeof(phase_text), "%s", wifi_phase_text(phase));
        controls[2].value = (uint64_t)phase + 1;
        tui_dialog_draw(&screen, &dialog);
        tui_flush(&screen);

        tui_event e;
        bool      stop = false;

        while(tui_event_next(&screen, &e, false))
            if(e.kind == TUI_EVENT_KEY && (e.key == 27 || e.key == '\r' || e.key == ' ')) stop = true;

        if(stop)
        {
            dos64_wifi_leave(v->index);
            phase = WIFI_PHASE_STOPPED;
            break;
        }

        dos64_sleep(100);
    }

    tui_dialog_hide(&screen, &dialog, saved);
    tui_status(&screen, "&Enter=Choose  &Esc=Cancel");
    return phase;
}

/**
 * Joins @p entry, asking for its passphrase, following the join, and telling how it ended, with the chance to try
 * again. True when it connected, with what to tell on the console in @p done.
 */
static bool join_network(wifi_view *v, const wifi_entry *entry, char *done, size_t size)
{
    const dos64_wifi_network *n = &entry->network;
    char                      name[33], text[256];

    wifi_name(n->ssid, n->ssid_length, name);

    if(!n->ssid_length)
    {
        message("Join", "This network hides its name, which DOS64 cannot ask for yet: it cannot be joined.", true);
        return false;
    }

    if(!wifi_joinable(n->security))
    {
        snprintf(text, sizeof(text),
                 "%s uses %s, which DOS64 cannot join yet: it joins open, WPA2, WPA2/WPA3 and WPA3 networks.", name,
                 wifi_security_name(n->security));
        message("Join", text, true);
        return false;
    }

    if(v->joined && v->state.state == DOS64_WIFI_STATE_CONNECTED &&
       wifi_is_named(entry, v->state.ssid, v->state.ssid_length))
    {
        snprintf(text, sizeof(text), "%s is the network joined.", name);
        message("Join", text, false);
        return false;
    }

    char passphrase[WIFI_PASSPHRASE_SIZE], kept[WIFI_PASSPHRASE_SIZE];

    for(;;)
    {
        passphrase[0] = '\0';

        if(n->security && !ask_passphrase(name, n->security, passphrase, sizeof(passphrase))) return false;

        // A copy, to save the network in NET.CFG once joined: the join wipes the passphrase.
        memcpy(kept, passphrase, sizeof(kept));

        wifi_joining join;
        int64_t      r = wifi_join_begin(&join, v->index, n->ssid, n->ssid_length, passphrase, sizeof(passphrase));

        if(r < 0)
        {
            wifi_wipe(kept, sizeof(kept));
            snprintf(text, sizeof(text), "%s cannot join %s: error %lld.", v->info->name, name, (long long)-r);
            message("Join", text, true);
            return false;
        }

        wifi_phase phase = follow_join(v, &join, name);
        char       why[160], address[16];

        if(phase == WIFI_PHASE_DONE || phase == WIFI_PHASE_NO_ADDRESS)
        {
            bool saved = wifi_is_saved(v->index, v->info, n->ssid, n->ssid_length, kept);
            char wrapped[512];

            if(phase == WIFI_PHASE_DONE)
            {
                wifi_ipv4(join.address, address);
                snprintf(text, sizeof(text), "Joined %s.\nDHCP gave the address %s.", name, address);
                snprintf(done, size, "%s joined %s: its address is %s.", v->info->name, name, address);
            }
            else
            {
                snprintf(text, sizeof(text),
                         "Joined %s, but DHCP gave no address in %u seconds: IPCONFIG shows it once it comes.", name,
                         WIFI_DHCP_MS / 1000);
                snprintf(done, size, "%s joined %s, but DHCP gave no address in %u seconds.", v->info->name, name,
                         WIFI_DHCP_MS / 1000);
            }

            wrap(text, wrapped, sizeof(wrapped), MESSAGE_WIDTH);

            if(saved)
            {
                tui_message(&screen, "Join", wrapped, "OK", false);
                wifi_wipe(kept, sizeof(kept));
                return true;
            }

            // Saved with its passphrase, it is joined when DOS64 starts and when the card is added.
            size_t at = strlen(wrapped);

            snprintf(wrapped + at, sizeof(wrapped) - at, "\n\nJoin %s again when DOS64 starts?", name);

            if(tui_message(&screen, "Join", wrapped, "&Yes|&No", false) == 0)
            {
                char result[256];

                if(wifi_save(v->index, v->info, n->ssid, n->ssid_length, kept, result, sizeof(result)))
                {
                    at = strlen(done);
                    snprintf(done + at, size - at, " %s", result);
                }
                else
                    message("Join", result, true);
            }

            wifi_wipe(kept, sizeof(kept));
            return true;
        }

        wifi_wipe(kept, sizeof(kept));

        if(phase == WIFI_PHASE_STOPPED) return false;

        if(phase == WIFI_PHASE_TIMED_OUT)
            snprintf(why, sizeof(why), "It did not connect in %u seconds.", WIFI_JOIN_MS / 1000);
        else
            wifi_failure_text(join.state.failure, join.state.status, join.state.reason, why, sizeof(why));

        char wrapped[320];
        bool retype = phase == WIFI_PHASE_FAILED && (join.state.failure == DOS64_WIFI_FAIL_WRONG_PASSPHRASE ||
                                                     join.state.failure == DOS64_WIFI_FAIL_HANDSHAKE);

        snprintf(text, sizeof(text), "%s could not be joined.\n%s", name, why);
        wrap(text, wrapped, sizeof(wrapped), MESSAGE_WIDTH);

        if(phase == WIFI_PHASE_FAILED && join.state.failure == DOS64_WIFI_FAIL_UNSUPPORTED)
        {
            tui_message(&screen, "Join", wrapped, "OK", true);
            return false;
        }

        if(tui_message(&screen, "Join", wrapped, retype ? "&Retype|Cancel" : "&Retry|Cancel", true) != 0) return false;
    }
}

int wifi_dialog(unsigned index, const dos64_wifi_interface *info)
{
    wifi_view *v           = &view;
    char       done[400]   = "", keep[32];
    unsigned   keep_length = 0;
    int        selected = 0, top = 0;

    memset(v, 0, sizeof(*v));
    v->index = index;
    v->info  = info;

    if(!tui_dos64_open(&screen, NULL)) return -1;

    if(wifi_joined(index, &v->state))
        v->scan_refused = true;
    else
        scan(v);

    for(bool running = true; running;)
    {
        refresh(v);

        // The network selected stays so across scans, by its name.
        int k = keep_length ? wifi_find(v->entries, v->count, keep, keep_length) : -1;

        if(k >= 0) selected = k;

        if(selected >= (int)v->count) selected = 0;

        int chosen = run_list(v, &selected, &top);

        keep_length = 0;

        if(selected >= 0 && selected < (int)v->count)
        {
            keep_length = v->entries[selected].network.ssid_length;
            memcpy(keep, v->entries[selected].network.ssid, keep_length);
        }

        switch(chosen)
        {
            case ID_JOIN:
                if(selected >= 0 && selected < (int)v->count)
                {
                    wifi_entry entry = v->entries[selected];

                    running = !join_network(v, &entry, done, sizeof(done));
                }
                break;
            case ID_RESCAN:
                if(wifi_joined(index, &v->state))
                    message("Rescan",
                            "While it has joined a network, the card cannot scan for others: Leave the network first.",
                            false);
                else
                    scan(v);
                break;
            case ID_LEAVE:
                dos64_wifi_leave(index);
                v->scan_refused = false;
                scan(v);
                break;
            case ID_HELP:
                help();
                break;
            default:
                running = false;
                break;
        }
    }

    tui_dos64_close(&screen);

    if(done[0]) print_wrapped(done);

    return 0;
}
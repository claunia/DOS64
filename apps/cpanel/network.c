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
 * @file network.c
 * @brief CPANEL's Network category: the cards' addresses in NET.CFG's Protocol TCPIP sections, the Wi-Fi networks,
 * the SMB.IFS client and the SERVER file server (D409).
 *
 * The cards are those whose drivers CONFIG.SYS loads, at most four as NET.CFG has four Protocol TCPIP sections,
 * detected at the dialog's open, so the set cannot change while the tabs are visited. Each card's tab chooses DHCP
 * or a fixed address with its mask, router and DNS servers; when any card's settings change every card gets a
 * section of its own, named by Bind, and the options of a section this category does not ask for are kept. With
 * every card on DHCP and nothing else, NET.CFG needs no section. The Wi-Fi tab edits the networks of NET.CFG's
 * first Wi-Fi section without Bind through lib/wificfg, in their order, which is the order they are tried in; its
 * passphrase field is secret, a star per character as CONFIGURE shows (D431), and is cleared as soon as the
 * network is added. The client is SMB.IFS's IFS= line of CONFIG.SYS, which takes the place of an old DEVICE= line
 * of SMB.SYS; the server is SERVER in AUTOEXEC.BAT. OK validates only what it writes, and the old files are kept
 * as NET.BAK, CONFIG.BAK and AUTOEXEC.BAK.
 */

#include "network.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_network_state network_state;

/// DOS64's network card drivers, as NETDRIVERS lists them (D409).
static const char *const network_drivers[] = {
    "3C905",  "ASIX",   "AX88179", "E1000",  "E1000E",  "EEPRO100", "IGB",     "IPHETH",  "IWX",
    "NE2000", "PCNET",  "RHINE",   "ROCKER", "RTL8125", "RTL8139",  "RTL8152", "RTL8168", "RTL8XXXU",
    "RTW88",  "SR9700", "TG3",     "TULIP",  "USBNET",  "VIRTIO",   "VMXNET3", "WD8003",  "XENNET"};

/// The Wi-Fi drivers among them.
static const char *const wifi_drivers[] = {"IWX", "RTL8XXXU", "RTW88"};

/// NET.CFG's sections.

/** A line's first two words, and the rest of it as a third, up to a comment: their number, 0 for a comment. */
static size_t line_words(const char *line, char words[3][40])
{
    char   copy[200];
    size_t n = 0;

    snprintf(copy, sizeof(copy), "%s", line);
    copy[strcspn(copy, ";")] = 0;

    const char *p = copy;

    while(*p == ' ' || *p == '\t') p++;

    if(*p == '#') return 0;

    while(*p && n < 3)
    {
        size_t length = strcspn(p, " \t");

        snprintf(words[n++], 40, "%.*s", (int)length, p);
        p += length;

        while(*p == ' ' || *p == '\t') p++;
    }

    // The third word is the rest of the line, as a value with blanks.
    if(n == 3 && *p) snprintf(words[2] + strlen(words[2]), 40 - strlen(words[2]), " %s", p);

    return n;
}

/** Whether line @p i starts a section: it is not blank, a comment, or indented. */
static bool section_start(const config_text *text, size_t i)
{
    const char *line = text->lines[i];
    char        words[3][40];

    return line[0] && line[0] != ' ' && line[0] != '\t' && line_words(line, words) > 0;
}

static bool protocol_tcpip(const config_text *text, size_t i)
{
    char words[3][40];

    return section_start(text, i) && line_words(text->lines[i], words) == 2 && !dos64_stricmp(words[0], "Protocol") &&
           !dos64_stricmp(words[1], "TCPIP");
}

/** The line after section @p start's last. */
static size_t section_end(const config_text *text, size_t start)
{
    size_t end = start + 1;

    while(end < text->count && !section_start(text, end)) end++;

    return end;
}

/** The driver a Protocol TCPIP section's BIND names, for its first card, in @p driver; "" without BIND. */
static void section_bind(const config_text *text, size_t start, char *driver, size_t size)
{
    driver[0] = 0;

    for(size_t i = start + 1; i < section_end(text, start); i++)
    {
        char words[3][40];

        if(line_words(text->lines[i], words) >= 2 && !dos64_stricmp(words[0], "Bind") &&
           (line_words(text->lines[i], words) == 2 || !strcmp(words[2], "#1")))
            snprintf(driver, size, "%s", words[1]);
    }
}

/** Card @p k's settings from the section at @p start. */
static void read_section(cp_network_state *state, const config_text *text, size_t start, unsigned k)
{
    cp_net_card *card = &state->cards[k];

    for(size_t i = start + 1; i < section_end(text, start); i++)
    {
        char   words[3][40];
        size_t n = line_words(text->lines[i], words);

        if(n < 2) continue;

        if(n == 3) snprintf(words[1] + strlen(words[1]), 40 - strlen(words[1]), " %s", words[2]);

        if(!dos64_stricmp(words[0], "IP_Address"))
        {
            card->fixed = dos64_stricmp(words[1], "DHCP") != 0;

            if(card->fixed) snprintf(card->address, sizeof(card->address), "%s", words[1]);
        }
        else if(!dos64_stricmp(words[0], "IP_Netmask"))
            snprintf(card->netmask, sizeof(card->netmask), "%s", words[1]);
        else if(!dos64_stricmp(words[0], "IP_Router") || !dos64_stricmp(words[0], "IP_Gateway"))
            snprintf(card->router, sizeof(card->router), "%s", words[1]);
        else if(!dos64_stricmp(words[0], "DNS_Server"))
        {
            size_t used = strlen(card->dns);

            snprintf(card->dns + used, sizeof(card->dns) - used, "%s%s", used ? " " : "", words[1]);
        }
        else if(dos64_stricmp(words[0], "Bind") && state->extra_count[k] < CP_NET_EXTRAS)
        {
            const char *line = text->lines[i];

            while(*line == ' ' || *line == '\t') line++;

            snprintf(state->extras[k][state->extra_count[k]++], sizeof(state->extras[0][0]), "%s", line);
        }
    }
}

/** The section BIND names @p name in, or -1. */
static long bound_section(const config_text *text, const char *name)
{
    for(size_t i = 0; i < text->count; i++)
    {
        char driver[40];

        if(!protocol_tcpip(text, i)) continue;

        section_bind(text, i, driver, sizeof(driver));

        if(!dos64_stricmp(driver, name)) return (long)i;
    }

    return -1;
}

/** The line of AUTOEXEC.BAT that is NET START SERVER, or -1. */
static long net_start_server(const config_text *text)
{
    for(size_t i = 0; i < text->count; i++)
    {
        char        words[3][40];
        const char *line = text->lines[i];

        while(*line == ' ' || *line == '\t' || *line == '@') line++;

        if(line_words(line, words) == 3 && !dos64_stricmp(words[0], "NET") && !dos64_stricmp(words[1], "START") &&
           !dos64_stricmp(words[2], "SERVER"))
            return (long)i;
    }

    return -1;
}

/** Fills one field from its value; the field takes at most @p max characters, as its value holds. */
static void fill_field(sap_field *field, const char *value, int max)
{
    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%s", value);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = max;
}

void cp_network_read_settings(cp_network_state *state)
{
    memset(state->names, 0, sizeof(state->names));
    memset(state->cards, 0, sizeof(state->cards));
    memset(state->extras, 0, sizeof(state->extras));
    memset(state->extra_count, 0, sizeof(state->extra_count));
    state->count = 0;

    // The drivers CONFIG.SYS loads, in NETDRIVERS' order, at most four.
    for(size_t i = 0; i < sizeof(network_drivers) / sizeof(network_drivers[0]) && state->count < CP_NET_CARDS; i++)
        if(config_find_device(&state->config.original, network_drivers[i]) >= 0)
            snprintf(state->names[state->count++], sizeof(state->names[0]), "%s", network_drivers[i]);

    // Each card's section: the one Bind names, or the sections without Bind in order, as DOS64 takes them.
    unsigned unbound = 0;

    for(unsigned k = 0; k < state->count; k++)
    {
        long section = bound_section(&state->netcfg.original, state->names[k]);

        if(section >= 0)
        {
            read_section(state, &state->netcfg.original, (size_t)section, k);
            continue;
        }

        unsigned place = 0;

        for(size_t i = 0; i < state->netcfg.original.count; i++)
        {
            char driver[40];

            if(!protocol_tcpip(&state->netcfg.original, i)) continue;

            section_bind(&state->netcfg.original, i, driver, sizeof(driver));

            if(!driver[0] && place++ == unbound)
            {
                read_section(state, &state->netcfg.original, i, k);
                break;
            }
        }

        unbound++;
    }

    for(unsigned k = 0; k < state->count; k++) state->was[k] = state->cards[k];

    state->has_wifi = false;

    for(size_t i = 0; i < sizeof(wifi_drivers) / sizeof(wifi_drivers[0]); i++)
        if(config_find_device(&state->config.original, wifi_drivers[i]) >= 0) state->has_wifi = true;

    state->client =
        config_find_ifs(&state->config.original, "SMB") >= 0 || config_find_device(&state->config.original, "SMB") >= 0;
    state->was_client = state->client;

    // SERVER, or NET START SERVER, starts the SMB server.
    state->server     = config_find_command(&state->autoexec.original, "SERVER") >= 0 ||
                        net_start_server(&state->autoexec.original) >= 0;
    state->was_server = state->server;

    // The Wi-Fi networks of the first section without Bind, the one every Wi-Fi card joins.
    size_t length;
    char  *netcfg = config_text_write(&state->netcfg.original, &length);

    state->wifi_count = netcfg ? wificfg_list(netcfg, length, NULL, 0, state->wifi, CP_NET_WIFI) : 0;

    if(state->wifi_count > CP_NET_WIFI) state->wifi_count = CP_NET_WIFI;

    if(netcfg)
    {
        memset(netcfg, 0, length);
        free(netcfg);
    }

    state->wifi_changed  = false;
    state->wifi_selected = state->wifi_count ? 0 : -1;

    for(unsigned k = 0; k < state->count; k++)
    {
        fill_field(&state->fields[k][0], state->cards[k].address, (int)sizeof(state->cards[k].address) - 1);
        fill_field(&state->fields[k][1], state->cards[k].netmask, (int)sizeof(state->cards[k].netmask) - 1);
        fill_field(&state->fields[k][2], state->cards[k].router, (int)sizeof(state->cards[k].router) - 1);
        fill_field(&state->fields[k][3], state->cards[k].dns, (int)sizeof(state->cards[k].dns) - 1);
    }

    state->wifi_name[0] = state->wifi_pass[0] = 0;
    fill_field(&state->wifi_name_field, "", WIFICFG_SSID_MAX);
    fill_field(&state->wifi_pass_field, "", WIFICFG_PASSPHRASE_MAX);
}

bool cp_network_open_files(cp_network_state *state, const char *netcfg, const char *netcfg_backup, const char *config,
                           const char *config_backup, const char *autoexec, const char *autoexec_backup,
                           const char *directory)
{
    cp_network_close(state);

    snprintf(state->directory, sizeof(state->directory), "%s", directory);

    bool netcfg_ok   = cp_settings_text_open(&state->netcfg, netcfg, netcfg_backup);
    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);
    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);

    return netcfg_ok && config_ok && autoexec_ok;
}

void cp_network_close(cp_network_state *state)
{
    cp_settings_text_close(&state->netcfg);
    cp_settings_text_close(&state->config);
    cp_settings_text_close(&state->autoexec);
    memset(state, 0, sizeof(*state));
}

void cp_network_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char directory[300], netcfg[300], netcfg_backup[300], config[300], config_backup[300], autoexec[300],
        autoexec_backup[300];

    snprintf(directory, sizeof(directory), "%c:\\DOS64", boot);
    snprintf(netcfg, sizeof(netcfg), "%s\\NET.CFG", directory);
    snprintf(netcfg_backup, sizeof(netcfg_backup), "%s\\NET.BAK", directory);
    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);

    if(!cp_network_open_files(&network_state, netcfg, netcfg_backup, config, config_backup, autoexec, autoexec_backup,
                              directory))
        return;

    cp_network_read_settings(&network_state);
}

/// The tabs.

static int build_note(sap_object *objs, int y, int note_id)
{
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 460, 22, CP_STR(note_id), 0, 0);
    return 4;
}

static int build_card(cp_network_state *state, unsigned k, sap_object *objs, int y)
{
    if(k >= state->count) return build_note(objs, y, CP_STR_NET_NO_CARD);

    cp_net_card *card = &state->cards[k];

    // The mask's usual value, as CONFIGURE's address page gives it.
    if(card->fixed && !card->netmask[0])
    {
        snprintf(card->netmask, sizeof(card->netmask), "255.255.255.0");
        fill_field(&state->fields[k][1], card->netmask, (int)sizeof(card->netmask) - 1);
    }

    static const int labels[] = {CP_STR_NET_ADDRESS, CP_STR_NET_NETMASK, CP_STR_NET_ROUTER, CP_STR_NET_DNS};

    snprintf(state->card_label, sizeof(state->card_label), CP_STR(CP_STR_NET_CARD_LABEL), state->names[k]);

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, state->card_label, 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_RADIO, 0, y + 92, 440, 22, CP_STR(CP_STR_NET_DHCP), 0,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_RADIO_GROUP);
    cpanel_set_object(&objs[5], SAP_OBJ_RADIO, 0, y + 118, 440, 22, CP_STR(CP_STR_NET_FIXED), 0,
                      SAP_OBJ_FLAG_SELECTABLE);

    if(card->fixed)
        objs[5].state = SAP_OBJ_STATE_CHECKED;
    else
        objs[4].state = SAP_OBJ_STATE_CHECKED;

    for(int i = 0; i < 4; i++)
    {
        cpanel_set_object(&objs[6 + i * 2], SAP_OBJ_TEXT, 0, y + 146 + i * 28, 150, 22, CP_STR(labels[i]), 0, 0);
        cpanel_set_object(&objs[7 + i * 2], SAP_OBJ_FIELD, 160, y + 146 + i * 28, 280, 22, NULL,
                          (uintptr_t)&state->fields[k][i], SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    }

    return 14;
}

/** The Wi-Fi list's labels: the networks in their order, with a passphrase or open. */
static void wifi_labels(cp_network_state *state)
{
    size_t used = 0;

    state->wifi_list_text[0] = 0;

    for(unsigned k = 0; k < state->wifi_count; k++)
    {
        char name[33];

        for(unsigned i = 0; i < state->wifi[k].ssid_length; i++)
            name[i] =
                state->wifi[k].ssid[i] >= 0x20 && state->wifi[k].ssid[i] <= 0x7E ? (char)state->wifi[k].ssid[i] : '?';

        name[state->wifi[k].ssid_length] = '\0';

        snprintf(state->wifi_labels[k], sizeof(state->wifi_labels[0]), "%2u. %-32s %s", k + 1, name,
                 state->wifi[k].passphrase_length ? CP_STR(CP_STR_NET_PASSPHRASE) : CP_STR(CP_STR_NET_OPEN));

        int written = snprintf(state->wifi_list_text + used, sizeof(state->wifi_list_text) - used, "%s%s",
                               used ? "\n" : "", state->wifi_labels[k]);

        if(written > 0 && (size_t)written < sizeof(state->wifi_list_text) - used) used += (size_t)written;
    }
}

static int build_wifi(cp_network_state *state, sap_object *objs, int y)
{
    if(!state->has_wifi) return build_note(objs, y, CP_STR_NET_NO_WIFI);

    wifi_labels(state);

    if(state->wifi_selected >= (int)state->wifi_count)
        state->wifi_selected = state->wifi_count ? (int)state->wifi_count - 1 : -1;

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_NET_WIFI_LABEL), 0, 0);

    state->wifi_list.selected = state->wifi_selected;
    state->wifi_list.top      = state->wifi_selected > 4 ? state->wifi_selected - 4 : 0;

    cpanel_set_object(&objs[4], SAP_OBJ_LIST, 0, y + 88, 440, 100, state->wifi_list_text, (uintptr_t)&state->wifi_list,
                      SAP_OBJ_FLAG_SELECTABLE);
    cpanel_set_object(&objs[5], SAP_OBJ_BUTTON, 0, y + 194, CP_BUTTON_W, CP_BUTTON_H, CP_STR(CP_STR_NET_REMOVE),
                      CP_NET_CMD_REMOVE, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[6], SAP_OBJ_BUTTON, CP_BUTTON_W + CP_BUTTON_GAP, y + 194, CP_BUTTON_W, CP_BUTTON_H,
                      CP_STR(CP_STR_NET_UP), CP_NET_CMD_UP, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[7], SAP_OBJ_BUTTON, 2 * (CP_BUTTON_W + CP_BUTTON_GAP), y + 194, CP_BUTTON_W, CP_BUTTON_H,
                      CP_STR(CP_STR_NET_DOWN), CP_NET_CMD_DOWN, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[8], SAP_OBJ_TEXT, 0, y + 222, 110, 22, CP_STR(CP_STR_NET_WIFI_NAME), 0, 0);
    cpanel_set_object(&objs[9], SAP_OBJ_FIELD, 115, y + 222, 325, 22, NULL, (uintptr_t)&state->wifi_name_field,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    cpanel_set_object(&objs[10], SAP_OBJ_TEXT, 0, y + 248, 110, 22, CP_STR(CP_STR_NET_WIFI_PASS), 0, 0);
    cpanel_set_object(&objs[11], SAP_OBJ_FIELD, 115, y + 248, 243, 22, NULL, (uintptr_t)&state->wifi_pass_field,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE | SAP_OBJ_FLAG_SECRET);
    cpanel_set_object(&objs[12], SAP_OBJ_BUTTON, 440 - CP_BUTTON_W, y + 248, CP_BUTTON_W, CP_BUTTON_H,
                      CP_STR(CP_STR_NET_ADD), CP_NET_CMD_ADD, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);

    return 13;
}

static int build_choice(cp_network_state *state, int tab, sap_object *objs, int y)
{
    if(!state->count) return build_note(objs, y, CP_STR_NET_NO_CARD);

    unsigned selected = tab == CP_NET_TAB_CLIENT ? state->client : state->server;
    int      label_id = tab == CP_NET_TAB_CLIENT ? CP_STR_NET_CLIENT_LABEL : CP_STR_NET_SERVER_LABEL;
    int      yes_id   = tab == CP_NET_TAB_CLIENT ? CP_STR_NET_CLIENT_YES : CP_STR_NET_SERVER_YES;

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(label_id), 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_RADIO, 0, y + 92, 440, 22, CP_STR(CP_STR_NET_NO), 0,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_RADIO_GROUP);
    cpanel_set_object(&objs[5], SAP_OBJ_RADIO, 0, y + 118, 440, 22, CP_STR(yes_id), 0, SAP_OBJ_FLAG_SELECTABLE);

    objs[selected ? 5 : 4].state = SAP_OBJ_STATE_CHECKED;

    return 6;
}

int cp_network_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 14 || tab < CP_NET_TAB_CARD1 || tab > CP_NET_TAB_SERVER) return -1;

    cp_network_state *state = &network_state;

    static const int lines[7][3] = {
        {  CP_STR_NET_CARD_LINE1,   CP_STR_NET_CARD_LINE2,   CP_STR_NET_CARD_LINE3},
        {  CP_STR_NET_CARD_LINE1,   CP_STR_NET_CARD_LINE2,   CP_STR_NET_CARD_LINE3},
        {  CP_STR_NET_CARD_LINE1,   CP_STR_NET_CARD_LINE2,   CP_STR_NET_CARD_LINE3},
        {  CP_STR_NET_CARD_LINE1,   CP_STR_NET_CARD_LINE2,   CP_STR_NET_CARD_LINE3},
        {  CP_STR_NET_WIFI_LINE1,   CP_STR_NET_WIFI_LINE2,   CP_STR_NET_WIFI_LINE3},
        {CP_STR_NET_CLIENT_LINE1, CP_STR_NET_CLIENT_LINE2, CP_STR_NET_CLIENT_LINE3},
        {CP_STR_NET_SERVER_LINE1, CP_STR_NET_SERVER_LINE2, CP_STR_NET_SERVER_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    switch(tab)
    {
        case CP_NET_TAB_CARD1:
        case CP_NET_TAB_CARD2:
        case CP_NET_TAB_CARD3:
        case CP_NET_TAB_CARD4:
            return build_card(state, (unsigned)(tab - CP_NET_TAB_CARD1), objs, y);

        case CP_NET_TAB_WIFI:
            return build_wifi(state, objs, y);

        default:
            return build_choice(state, tab, objs, y);
    }
}

/** Copies a host-edited field into its value, when the tab shows the field. */
static void sync_field(const sap_object *objs, int count, const sap_field *field, char *value, size_t value_size)
{
    for(int i = 0; i < count; i++)
        if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)field)
        {
            snprintf(value, value_size, "%s", field->text);
            return;
        }
}

void cp_network_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    cp_network_state *state = &network_state;

    switch(tab)
    {
        case CP_NET_TAB_CARD1:
        case CP_NET_TAB_CARD2:
        case CP_NET_TAB_CARD3:
        case CP_NET_TAB_CARD4:
        {
            unsigned k = (unsigned)(tab - CP_NET_TAB_CARD1);

            if(k >= state->count) return;

            for(int i = 4; i < count && i < 6; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                    state->cards[k].fixed = (unsigned)(i - 4);

            sync_field(objs, count, &state->fields[k][0], state->cards[k].address, sizeof(state->cards[k].address));
            sync_field(objs, count, &state->fields[k][1], state->cards[k].netmask, sizeof(state->cards[k].netmask));
            sync_field(objs, count, &state->fields[k][2], state->cards[k].router, sizeof(state->cards[k].router));
            sync_field(objs, count, &state->fields[k][3], state->cards[k].dns, sizeof(state->cards[k].dns));
            return;
        }

        case CP_NET_TAB_WIFI:
            for(int i = 0; i < count; i++)
                if(objs[i].kind == SAP_OBJ_LIST && objs[i].value == (uintptr_t)&state->wifi_list)
                {
                    const sap_list *list = (const sap_list *)objs[i].value;

                    if(list->selected >= 0 && (unsigned)list->selected < state->wifi_count)
                        state->wifi_selected = list->selected;
                }

            sync_field(objs, count, &state->wifi_name_field, state->wifi_name, sizeof(state->wifi_name));
            sync_field(objs, count, &state->wifi_pass_field, state->wifi_pass, sizeof(state->wifi_pass));
            return;

        default:
            for(int i = 4; i < count && i < 6; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                {
                    if(tab == CP_NET_TAB_CLIENT)
                        state->client = (unsigned)(i - 4);
                    else
                        state->server = (unsigned)(i - 4);
                }

            return;
    }
}

/** The Wi-Fi tab's buttons: remove, move and add networks. */
static void wifi_command(sap_handle *h, cp_network_state *state, int command)
{
    int k = state->wifi_selected;

    switch(command)
    {
        case CP_NET_CMD_REMOVE:
            if(k >= 0 && k < (int)state->wifi_count)
            {
                memmove(&state->wifi[k], &state->wifi[k + 1],
                        (state->wifi_count - (unsigned)k - 1) * sizeof(state->wifi[0]));
                memset(&state->wifi[--state->wifi_count], 0, sizeof(state->wifi[0]));

                if(state->wifi_selected >= (int)state->wifi_count)
                    state->wifi_selected = state->wifi_count ? (int)state->wifi_count - 1 : -1;

                state->wifi_changed = true;
            }

            return;

        case CP_NET_CMD_UP:
        case CP_NET_CMD_DOWN:
            if(k >= 0 && k < (int)state->wifi_count &&
               (command == CP_NET_CMD_UP ? k > 0 : k + 1 < (int)state->wifi_count))
            {
                int             other = command == CP_NET_CMD_UP ? k - 1 : k + 1;
                wificfg_network swap  = state->wifi[k];

                state->wifi[k]       = state->wifi[other];
                state->wifi[other]   = swap;
                state->wifi_selected = other;
                state->wifi_changed  = true;
                memset(&swap, 0, sizeof(swap));
            }

            return;

        default:
        {
            // Add, in the place of the network of its name or at the end.
            size_t name = strlen(state->wifi_name), passphrase = strlen(state->wifi_pass);

            if(!name || name > WIFICFG_SSID_MAX || !wificfg_writable(state->wifi_name, name))
                snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_WIFI_NAME_INVALID));
            else if(passphrase > WIFICFG_PASSPHRASE_MAX ||
                    (passphrase && !wificfg_writable(state->wifi_pass, passphrase)))
                snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_WIFI_PASS_INVALID));
            else
            {
                wificfg_network network = {0};
                unsigned        at      = state->wifi_count;

                memcpy(network.ssid, state->wifi_name, name);
                network.ssid_length = (uint8_t)name;
                memcpy(network.passphrase, state->wifi_pass, passphrase);
                network.passphrase_length = (uint8_t)passphrase;

                for(unsigned i = 0; i < state->wifi_count; i++)
                    if(state->wifi[i].ssid_length == network.ssid_length &&
                       !memcmp(state->wifi[i].ssid, state->wifi_name, name))
                        at = i;

                if(at < CP_NET_WIFI)
                {
                    state->wifi[at] = network;

                    if(at == state->wifi_count) state->wifi_count++;

                    state->wifi_selected = (int)at;
                    state->wifi_changed  = true;
                }
                else
                    snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_WIFI_FULL));

                memset(&network, 0, sizeof(network));
            }

            if(state->alert[0])
            {
                sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
                state->alert[0] = 0;
            }

            // The passphrase is not kept on screen longer than it needs to be.
            state->wifi_name[0] = state->wifi_pass[0] = 0;
            memset(state->wifi_pass, 0, sizeof(state->wifi_pass));
            fill_field(&state->wifi_name_field, "", WIFICFG_SSID_MAX);
            fill_field(&state->wifi_pass_field, "", WIFICFG_PASSPHRASE_MAX);
            return;
        }
    }
}

void cp_network_command(sap_handle *h, const cpanel_category *cat, int tab, int command)
{
    (void)cat;

    if(tab == CP_NET_TAB_WIFI && command >= CP_NET_CMD_REMOVE && command <= CP_NET_CMD_ADD)
        wifi_command(h, &network_state, command);
}

/// Writing.

static bool ipv4(const char *text)
{
    unsigned parts = 0;

    while(parts < 4)
    {
        char         *end;
        unsigned long part = strtoul(text, &end, 10);

        if(end == text || part > 255 || !isdigit((unsigned char)*text)) return false;

        parts++;
        text = end;

        if(parts < 4 && *text++ != '.') return false;
    }

    return !*text;
}

static bool same_card(const cp_net_card *a, const cp_net_card *b)
{
    return a->fixed == b->fixed && (!a->fixed || (!strcmp(a->address, b->address) && !strcmp(a->netmask, b->netmask) &&
                                                  !strcmp(a->router, b->router) && !strcmp(a->dns, b->dns)));
}

/** A fixed card's fields, as CONFIGURE's address page validates them; the reason is left in @p state's alert. */
static bool valid_card(cp_network_state *state, const cp_net_card *card)
{
    if(!ipv4(card->address) || !strcmp(card->address, "0.0.0.0") || !strcmp(card->address, "255.255.255.255"))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_ADDRESS_INVALID));
    else if(!ipv4(card->netmask))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_NETMASK_INVALID));
    else if(card->router[0] && !ipv4(card->router))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_ROUTER_INVALID));
    else
    {
        char     dns[80];
        unsigned count = 0;

        snprintf(dns, sizeof(dns), "%s", card->dns);

        for(char *server = strtok(dns, " ,"); server; server = strtok(NULL, " ,"), count++)
            if(!ipv4(server) || count == 3)
            {
                snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_NET_DNS_INVALID));
                return false;
            }

        return true;
    }

    return false;
}

static int fail(sap_handle *h, cp_network_state *state)
{
    sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
    state->alert[0] = 0;
    return 1;
}

static void add_line(config_text *text, const char *format, const char *value)
{
    char line[120];

    snprintf(line, sizeof(line), format, value);
    config_text_append(text, line);
}

/** Every card's Protocol TCPIP section, in the place of those NET.CFG had. */
static void apply_cards(cp_network_state *state)
{
    bool changed = false, needed = false;

    for(unsigned k = 0; k < state->count; k++) changed = changed || !same_card(&state->cards[k], &state->was[k]);

    if(!changed) return;

    for(unsigned k = 0; k < state->count; k++) needed = needed || state->cards[k].fixed || state->extra_count[k];

    config_text *text = &state->netcfg.text;

    for(size_t i = 0; i < text->count;)
        if(protocol_tcpip(text, i))
            config_text_remove(text, i, section_end(text, i));
        else
            i++;

    // Blank lines the sections left at the end go.
    while(text->count && !text->lines[text->count - 1][0]) config_text_remove(text, text->count - 1, text->count);

    if(!needed) return;

    for(unsigned k = 0; k < state->count; k++)
    {
        const cp_net_card *card = &state->cards[k];

        if(text->count) config_text_append(text, "");

        config_text_append(text, "Protocol TCPIP");
        add_line(text, "    Bind %s", state->names[k]);

        if(!card->fixed)
            config_text_append(text, "    IP_Address DHCP");
        else
        {
            char dns[sizeof(card->dns)];

            add_line(text, "    IP_Address %s", card->address);
            add_line(text, "    IP_Netmask %s", card->netmask);

            if(card->router[0]) add_line(text, "    IP_Router %s", card->router);

            snprintf(dns, sizeof(dns), "%s", card->dns);

            for(char *server = strtok(dns, " ,"); server; server = strtok(NULL, " ,"))
                add_line(text, "    DNS_Server %s", server);
        }

        for(unsigned e = 0; e < state->extra_count[k]; e++) add_line(text, "    %s", state->extras[k][e]);
    }
}

/** The Wi-Fi networks, when they changed, in the place of those of NET.CFG's section for every card. */
static void apply_wifi(cp_network_state *state)
{
    if(!state->wifi_changed) return;

    config_text *text = &state->netcfg.text;
    size_t       length, result_length;
    char        *before = config_text_write(text, &length);
    char *after = before ? wificfg_set_networks(before, length, state->wifi, state->wifi_count, &result_length) : NULL;
    config_text edited;

    if(after && config_text_read(&edited, after, result_length))
    {
        config_text_free(text);
        *text = edited;
    }

    if(before) memset(before, 0, length);

    if(after) memset(after, 0, result_length);

    free(before);
    free(after);
}

/** SMB.IFS's IFS= line, which takes the place of SMB.SYS's DEVICE= line of the DOS64s before file system drivers. */
static void apply_client(cp_network_state *state)
{
    config_text *config = &state->config.text;

    if(!state->client)
    {
        if(state->was_client)
        {
            config_remove_ifs(config, "SMB");
            config_remove_device(config, "SMB");
        }

        return;
    }

    config_remove_device(config, "SMB");

    if(config_find_ifs(config, "SMB") >= 0) return;

    char line[300];

    snprintf(line, sizeof(line), "IFS=%s\\SMB.IFS", state->directory);
    config_set_ifs(config, "SMB", line);
}

/** SERVER in AUTOEXEC.BAT, or taken out with NET START SERVER. */
static void apply_server(cp_network_state *state)
{
    if(state->server == state->was_server) return;

    config_text *autoexec = &state->autoexec.text;

    if(state->server)
        config_set_command(autoexec, "SERVER", "SERVER /Q");
    else
    {
        long line;

        config_remove_command(autoexec, "SERVER");

        while((line = net_start_server(autoexec)) >= 0) config_text_remove(autoexec, (size_t)line, (size_t)line + 1);
    }
}

int cp_network_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_network_state *state = &network_state;

    state->alert[0] = 0;

    // Only what is written is validated: an unedited card's settings are not re-checked.
    for(unsigned k = 0; k < state->count; k++)
        if(state->cards[k].fixed && !same_card(&state->cards[k], &state->was[k]) &&
           !valid_card(state, &state->cards[k]))
            return fail(h, state);

    apply_cards(state);
    apply_wifi(state);
    apply_client(state);
    apply_server(state);

    if(!cp_settings_text_write(&state->netcfg)) return -1;
    if(!cp_settings_text_write(&state->config)) return -1;
    if(!cp_settings_text_write(&state->autoexec)) return -1;

    return 0;
}
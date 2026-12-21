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
 * @file network.c
 * @brief CONFIGURE's Network category, when a network card's driver is chosen: each card's address, DHCP or fixed, in
 * \DOS64\NET.CFG's Protocol TCPIP sections; with a Wi-Fi card's driver, the Wi-Fi networks NET.CFG saves for DOS64 to
 * join (D296); the network client, SMB.SYS, in CONFIG.SYS after the cards' drivers; and the SMB server, SERVER, in
 * AUTOEXEC.BAT.
 *
 * One card a driver chosen, at most four, as NET.CFG has four Protocol TCPIP sections. Once NET.CFG has one, a card
 * that none configures has no address, so when any card's address changes every card gets a section of its own,
 * named by BIND; options of a card's section CONFIGURE does not ask for, as Host_Name, are kept. With every card on
 * DHCP and nothing else, NET.CFG needs none, DHCP being what every card does without it.
 *
 * The Wi-Fi networks are those of NET.CFG's first Wi-Fi section without Bind, the one every Wi-Fi card joins: listed in
 * their order, which is the order they are tried in, added with their passphrase, typed in a field that shows stars,
 * removed, and moved up and down. Sections bound to one card are kept as they are; lib/wificfg edits the text.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <wificfg/wificfg.h>

#include "configure.h"

#define CARDS  4
#define SLOTS  32
#define EXTRAS 8
#define WIFI   16  ///< The Wi-Fi networks the page keeps, as many as NET.CFG's sections have.

typedef struct
{
    unsigned fixed;  ///< 0 DHCP, 1 a fixed address.
    char     address[16], netmask[16], router[16], dns[52];
} card_settings;

static struct
{
    // A slot for each network driver met, chosen now or before: its card's settings stay when it is cleared.
    const char   *names[SLOTS];
    card_settings cards[SLOTS], was[SLOTS];
    char          extras[SLOTS][EXTRAS][80];  ///< The other options of each card's section, as written.
    unsigned      extra_count[SLOTS];
    unsigned      slot_count;

    unsigned order[CARDS];  ///< The cards of the drivers chosen now: their slots.
    unsigned count;
    unsigned was_order[CARDS], was_count;

    unsigned client, was_client;  ///< Whether CONFIG.SYS loads SMB.SYS, the network client.
    unsigned server, was_server;

    // The Wi-Fi networks of NET.CFG's section for every card, in their order.
    wificfg_network wifi[WIFI];
    unsigned        wifi_count;
    bool            wifi_changed;
    int             wifi_selected;
    char            wifi_labels[WIFI][72];
    char           *wifi_items[WIFI];
} c;

/// NET.CFG.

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
static void read_section(const config_text *text, size_t start, unsigned k)
{
    card_settings *card = &c.cards[k];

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
        else if(dos64_stricmp(words[0], "Bind") && c.extra_count[k] < EXTRAS)
        {
            const char *line = text->lines[i];

            while(*line == ' ' || *line == '\t') line++;

            snprintf(c.extras[k][c.extra_count[k]++], sizeof(c.extras[0][0]), "%s", line);
        }
    }
}

/** The slot of driver @p name, a new one when it has none: -1 when there is no room. */
static int slot(const char *name)
{
    for(unsigned i = 0; i < c.slot_count; i++)
        if(!dos64_stricmp(c.names[i], name)) return (int)i;

    if(c.slot_count == SLOTS) return -1;

    c.names[c.slot_count] = name;
    return (int)c.slot_count++;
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

/** The cards of the drivers chosen now, in the Hardware category: a driver met for the first time reads its section. */
static void refresh(void)
{
    const char *names[CARDS];
    unsigned    count = configure_network_drivers(names, CARDS);

    c.count = 0;

    for(unsigned k = 0; k < count; k++)
    {
        bool known = false;

        for(unsigned i = 0; i < c.slot_count; i++)
            if(!dos64_stricmp(c.names[i], names[k])) known = true;

        int at = slot(names[k]);

        if(at < 0) continue;

        if(!known)
        {
            long section = bound_section(configure_original(FILE_NETCFG), names[k]);

            if(section >= 0) read_section(configure_original(FILE_NETCFG), (size_t)section, (unsigned)at);

            c.was[at] = c.cards[at];
        }

        c.order[c.count++] = (unsigned)at;
    }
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

static void read(void)
{
    const config_text *text = configure_original(FILE_NETCFG);
    const char        *names[CARDS];
    unsigned           count = configure_network_drivers(names, CARDS), unbound = 0;

    // The drivers CONFIG.SYS loads now: the sections BIND names, then the others in order for the cards none names,
    // as DOS64 takes them.
    for(unsigned k = 0; k < count; k++)
    {
        int  at      = slot(names[k]);
        long section = bound_section(text, names[k]);

        if(at < 0) continue;

        if(section >= 0)
        {
            read_section(text, (size_t)section, (unsigned)at);
            continue;
        }

        unsigned place = 0;

        for(size_t i = 0; i < text->count; i++)
        {
            char driver[40];

            if(!protocol_tcpip(text, i)) continue;

            section_bind(text, i, driver, sizeof(driver));

            if(!driver[0] && place++ == unbound)
            {
                read_section(text, i, (unsigned)at);
                break;
            }
        }

        unbound++;
    }

    for(unsigned i = 0; i < c.slot_count; i++) c.was[i] = c.cards[i];

    refresh();
    memcpy(c.was_order, c.order, sizeof(c.order));
    c.was_count = c.count;

    c.client     = config_find_device(configure_original(FILE_CONFIG), "SMB") >= 0;
    c.was_client = c.client;

    // SERVER, or NET START SERVER, starts the SMB server.
    const config_text *autoexec = configure_original(FILE_AUTOEXEC);

    c.server     = config_find_command(autoexec, "SERVER") >= 0 || net_start_server(autoexec) >= 0;
    c.was_server = c.server;

    size_t length;
    char  *netcfg = config_text_write(text, &length);

    c.wifi_count = netcfg ? wificfg_list(netcfg, length, NULL, 0, c.wifi, WIFI) : 0;

    if(c.wifi_count > WIFI) c.wifi_count = WIFI;

    if(netcfg)
    {
        memset(netcfg, 0, length);
        free(netcfg);
    }
}

/// The pages.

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

static bool valid_settings(char **values, char *why, size_t size)
{
    if(!ipv4(values[0]) || !strcmp(values[0], "0.0.0.0") || !strcmp(values[0], "255.255.255.255"))
        snprintf(why, size, "The address must be four numbers from 0 to 255, as 192.168.1.20.");
    else if(!ipv4(values[1]))
        snprintf(why, size, "The subnet mask must be four numbers from 0 to 255, as 255.255.255.0.");
    else if(values[2][0] && !ipv4(values[2]))
        snprintf(why, size, "The router must be an address, as 192.168.1.1, or nothing for none.");
    else
    {
        char     dns[80];
        unsigned count = 0;

        snprintf(dns, sizeof(dns), "%s", values[3]);

        for(char *server = strtok(dns, " ,"); server; server = strtok(NULL, " ,"), count++)
            if(!ipv4(server) || count == 3)
            {
                snprintf(why, size, "The DNS servers must be up to three addresses, separated by blanks.");
                return false;
            }

        return true;
    }

    return false;
}

static int card_page(unsigned k, bool first)
{
    static const char *const choices[] = {"&DHCP: the network's DHCP server gives it (the default)",
                                          "A &fixed address, typed on the next page"};
    char                     text[80];

    snprintf(text, sizeof(text), "The address of %s.SYS's card:", c.names[c.order[k]]);

    return configure_choice_page(
        "Network card",
        "Each network card needs an IP address on its network. Most networks have a DHCP server, a router at home "
        "or the office's, that lends one, with the subnet mask, the router and the DNS servers: nothing needs to be "
        "set. A network without one, or a computer others must find at the same address, needs a fixed address, "
        "which the network's administrator gives. \\DOS64\\NET.CFG keeps it; IPCONFIG shows what each card has.",
        text, choices, 2, &c.cards[c.order[k]].fixed, first);
}

static int address_page(unsigned k, bool first)
{
    static const char *const labels[] = {"&IP address:", "Subnet &mask:", "&Router (gateway):", "&DNS servers:"};
    card_settings           *card     = &c.cards[c.order[k]];
    char                    *values[] = {card->address, card->netmask, card->router, card->dns};
    char                     explanation[400];

    if(!card->netmask[0]) strcpy(card->netmask, "255.255.255.0");

    snprintf(explanation, sizeof(explanation),
             "%s.SYS's card's fixed address, and its network's: the subnet mask says which addresses are on the same "
             "network, 255.255.255.0 for most; the router takes what goes to other networks, the Internet; the DNS "
             "servers, up to three separated by blanks, turn names into addresses. The router and the DNS servers "
             "may be left empty.",
             c.names[c.order[k]]);

    return configure_fields_page("Network card's address", explanation, labels, values, sizeof(card->dns), 4,
                                 valid_settings, false, first);
}

static bool has_card(unsigned k)
{
    refresh();
    return k < c.count;
}

static bool fixed(unsigned k) { return has_card(k) && c.cards[c.order[k]].fixed; }

#define CARD_PAGES(k)                                                           \
    static int  card_page_##k(bool first) { return card_page(k, first); }       \
    static int  address_page_##k(bool first) { return address_page(k, first); } \
    static bool has_card_##k(void) { return has_card(k); }                      \
    static bool fixed_##k(void) { return fixed(k); }

CARD_PAGES(0)
CARD_PAGES(1)
CARD_PAGES(2)
CARD_PAGES(3)

/// The Wi-Fi networks.

enum
{
    WIFI_ADD = 100,
    WIFI_REMOVE,
    WIFI_UP,
    WIFI_DOWN,
};

static void wifi_labels(void)
{
    for(unsigned k = 0; k < c.wifi_count; k++)
    {
        char name[33];

        for(unsigned i = 0; i < c.wifi[k].ssid_length; i++)
            name[i] = c.wifi[k].ssid[i] >= 0x20 && c.wifi[k].ssid[i] <= 0x7E ? (char)c.wifi[k].ssid[i] : '?';

        name[c.wifi[k].ssid_length] = '\0';
        // 4 + 32 + 1 + 12 cells: the list shows 54, inside its frame.
        snprintf(c.wifi_labels[k], sizeof(c.wifi_labels[k]), "%2u. %-32s %s", k + 1, name,
                 c.wifi[k].passphrase_length ? "passphrase" : "open network");
        c.wifi_items[k] = c.wifi_labels[k];
    }
}

static bool valid_wifi(char **values, char *why, size_t size)
{
    size_t name = strlen(values[0]), passphrase = strlen(values[1]);

    if(!name || name > WIFICFG_SSID_MAX || !wificfg_writable(values[0], name))
        snprintf(why, size, "The network's name has 1 to 32 characters, as NET SCAN shows it, and no control one.");
    else if(passphrase > WIFICFG_PASSPHRASE_MAX || (passphrase && !wificfg_writable(values[1], passphrase)))
        snprintf(why, size, "The passphrase has up to 64 characters: 8 to 63, or 64 hexadecimal digits, for WPA2.");
    else
        return true;

    return false;
}

/** Asks for a network's name and passphrase: saves it, in the place of the one of its name or at the end. */
static void add_wifi(void)
{
    char name[WIFICFG_SSID_MAX + 2] = "", passphrase[WIFICFG_PASSPHRASE_MAX + 2] = "";

    for(;;)
    {
        tui_control controls[20];
        unsigned    n    = 0;
        int         rows = 1 + configure_explain(controls, &n, 1,
                                                 "The network's name, as NET SCAN lists it, and its passphrase, "
                                                 "which the field shows as stars: none for an open network.");

        controls[n++]  = (tui_control){.kind = TUI_LABEL, .row = rows + 1, .column = 2, .label = "&Network name:"};
        unsigned field = n;
        controls[n++]  = (tui_control){.kind       = TUI_FIELD,
                                       .row        = rows + 1,
                                       .column     = 20,
                                       .width      = 34,
                                       .text       = name,
                                       .size       = sizeof(name),
                                       .select_all = true};
        controls[n++]  = (tui_control){.kind = TUI_LABEL, .row = rows + 3, .column = 2, .label = "&Passphrase:"};
        controls[n++]  = (tui_control){.kind   = TUI_FIELD,
                                       .row    = rows + 3,
                                       .column = 20,
                                       .width  = 34,
                                       .text   = passphrase,
                                       .size   = sizeof(passphrase),
                                       .secret = true};
        controls[n++]  = (tui_control){
            .kind = TUI_BUTTON, .row = rows + 5, .column = 18, .label = "OK", .id = 1, .is_default = true};
        controls[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = rows + 5, .column = 32, .label = "Cancel", .id = 0, .is_cancel = true};

        int   r        = configure_run("Add a Wi-Fi network", controls, n, rows + 8, (int)field);
        char *values[] = {name, passphrase}, why[120];

        if(r != 1) break;

        if(!valid_wifi(values, why, sizeof(why)))
        {
            tui_message(&configure.screen, "Add a Wi-Fi network", why, "OK", true);
            continue;
        }

        wificfg_network network = {0};
        unsigned        at      = c.wifi_count;

        memcpy(network.ssid, name, strlen(name));
        network.ssid_length = (uint8_t)strlen(name);
        memcpy(network.passphrase, passphrase, strlen(passphrase));
        network.passphrase_length = (uint8_t)strlen(passphrase);

        for(unsigned k = 0; k < c.wifi_count; k++)
            if(c.wifi[k].ssid_length == network.ssid_length && !memcmp(c.wifi[k].ssid, name, network.ssid_length))
                at = k;

        if(at < WIFI)
        {
            c.wifi[at] = network;

            if(at == c.wifi_count) c.wifi_count++;

            c.wifi_selected = (int)at;
            c.wifi_changed  = true;
        }
        else
            tui_message(&configure.screen, "Add a Wi-Fi network", "NET.CFG keeps up to 16 Wi-Fi networks.", "OK", true);

        memset(&network, 0, sizeof(network));
        break;
    }

    memset(passphrase, 0, sizeof(passphrase));
}

static int wifi_page(bool first)
{
    for(;;)
    {
        tui_control controls[24];
        unsigned    n        = 0;
        int         explains = configure_explain(
            controls, &n, 1,
            "The Wi-Fi networks DOS64 joins by itself, when it starts and whenever a Wi-Fi card is added: after a "
            "scan, the first of this list that is in range, then the next when it cannot be joined. NET.CFG keeps "
            "them with their passphrases, as they are typed: keep NET.CFG as you would keep a password. NET JOIN "
            "/SAVE adds one too, and NET FORGET takes one out.");
        int top    = 1 + explains + 1;
        int height = 15 - top;

        if(height < 5) height = 5;

        wifi_labels();

        if(c.wifi_selected >= (int)c.wifi_count) c.wifi_selected = c.wifi_count ? (int)c.wifi_count - 1 : 0;

        controls[n++] =
            (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = "&Networks, tried in order:"};
        unsigned list = n;
        controls[n++] = (tui_control){.kind     = TUI_LIST,
                                      .row      = top + 1,
                                      .column   = 2,
                                      .width    = 56,
                                      .height   = height,
                                      .items    = (const char *const *)c.wifi_items,
                                      .count    = c.wifi_count,
                                      .selected = c.wifi_selected,
                                      .top      = c.wifi_selected > height - 3 ? c.wifi_selected - (height - 3) : 0};
        controls[n++] = (tui_control){
            .kind = TUI_BUTTON, .row = top + 1, .column = 60, .width = 12, .label = "&Add", .id = WIFI_ADD};
        controls[n++] = (tui_control){.kind     = TUI_BUTTON,
                                      .row      = top + 3,
                                      .column   = 60,
                                      .width    = 12,
                                      .label    = "&Remove",
                                      .id       = WIFI_REMOVE,
                                      .disabled = !c.wifi_count};
        controls[n++] = (tui_control){.kind     = TUI_BUTTON,
                                      .row      = top + 5,
                                      .column   = 60,
                                      .width    = 12,
                                      .label    = "&Up",
                                      .id       = WIFI_UP,
                                      .disabled = c.wifi_count < 2};
        controls[n++] = (tui_control){.kind     = TUI_BUTTON,
                                      .row      = top + 7,
                                      .column   = 60,
                                      .width    = 12,
                                      .label    = "Do&wn",
                                      .id       = WIFI_DOWN,
                                      .disabled = c.wifi_count < 2};
        n             = configure_buttons(controls, n, top + height + 2, first, "&Next");

        int r = configure_run("Wi-Fi networks", controls, n, top + height + 5, (int)list);
        int k = controls[list].selected;

        c.wifi_selected = k;

        if(r == WIFI_ADD)
            add_wifi();
        else if(r == WIFI_REMOVE && k >= 0 && k < (int)c.wifi_count)
        {
            memmove(&c.wifi[k], &c.wifi[k + 1], (c.wifi_count - (unsigned)k - 1) * sizeof(c.wifi[0]));
            memset(&c.wifi[--c.wifi_count], 0, sizeof(c.wifi[0]));
            c.wifi_changed = true;
        }
        else if((r == WIFI_UP && k > 0 && k < (int)c.wifi_count) ||
                (r == WIFI_DOWN && k >= 0 && k + 1 < (int)c.wifi_count))
        {
            int             other = r == WIFI_UP ? k - 1 : k + 1;
            wificfg_network swap  = c.wifi[k];

            c.wifi[k]       = c.wifi[other];
            c.wifi[other]   = swap;
            c.wifi_selected = other;
            c.wifi_changed  = true;
            memset(&swap, 0, sizeof(swap));
        }
        else if(r != WIFI_UP && r != WIFI_DOWN && r != WIFI_REMOVE)
            return r;
    }
}

static int client_page(bool first)
{
    static const char *const choices[] = {"&No", "&Yes: SMB.SYS in CONFIG.SYS, after the network cards' drivers"};

    return configure_choice_page(
        "Network client",
        "SMB.SYS, the network client, connects the shares of other computers, Windows, Linux with Samba or another "
        "DOS64's SERVER, as drives: NET USE F: \\\\COMPUTER\\SHARE gives one the letter F:, and NET VIEW lists a "
        "computer's shares. It is loaded from CONFIG.SYS after the network card's driver, as the network must be up "
        "first. Without it, NET says that the network client is not loaded.",
        "Load the network client at start-up:", choices, 2, &c.client, first);
}

static int server_page(bool first)
{
    static const char *const choices[] = {"&No", "&Yes: SERVER in AUTOEXEC.BAT"};

    return configure_choice_page(
        "File server",
        "SERVER shares DOS64's directories with other computers on the network, Windows, Linux with Samba or "
        "another DOS64, by SMB, staying resident while other programs run. NET SHARE gives it the directories to "
        "share and NET USER the accounts that may log on: without accounts no one can. \\DOS64\\SERVER.INI keeps "
        "them.",
        "Start the file server at start-up:", choices, 2, &c.server, first);
}

/// Writing.

static bool same(const card_settings *a, const card_settings *b)
{
    return a->fixed == b->fixed && (!a->fixed || (!strcmp(a->address, b->address) && !strcmp(a->netmask, b->netmask) &&
                                                  !strcmp(a->router, b->router) && !strcmp(a->dns, b->dns)));
}

static void add_line(config_text *text, const char *format, const char *value)
{
    char line[120];

    snprintf(line, sizeof(line), format, value);
    config_text_append(text, line);
}

/** Every card's Protocol TCPIP section, in the place of those NET.CFG had. */
static void apply_cards(void)
{
    bool changed = false, needed = false;

    refresh();

    for(unsigned i = 0; i < c.slot_count; i++) changed = changed || !same(&c.cards[i], &c.was[i]);

    // Cards chosen or cleared need their sections too, once NET.CFG has any.
    changed = changed || c.count != c.was_count || memcmp(c.order, c.was_order, c.count * sizeof(c.order[0]));

    for(unsigned k = 0; k < c.count; k++) needed = needed || c.cards[c.order[k]].fixed || c.extra_count[c.order[k]];

    if(!changed) return;

    config_text *text = configure_text(FILE_NETCFG);

    for(size_t i = 0; i < text->count;)
        if(protocol_tcpip(text, i))
            config_text_remove(text, i, section_end(text, i));
        else
            i++;

    // Blank lines the sections left at the end go.
    while(text->count && !text->lines[text->count - 1][0]) config_text_remove(text, text->count - 1, text->count);

    if(!needed) return;

    for(unsigned k = 0; k < c.count; k++)
    {
        unsigned             at   = c.order[k];
        const card_settings *card = &c.cards[at];

        if(text->count) config_text_append(text, "");

        config_text_append(text, "Protocol TCPIP");
        add_line(text, "    Bind %s", c.names[at]);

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

        for(unsigned e = 0; e < c.extra_count[at]; e++) add_line(text, "    %s", c.extras[at][e]);
    }
}

/** SMB.SYS's line, after every network card's driver, which brings the network up before it. */
static void apply_client(void)
{
    config_text *config = configure_text(FILE_CONFIG);

    if(!c.client)
    {
        if(c.was_client) config_remove_device(config, "SMB");

        return;
    }

    const char *names[SLOTS];
    unsigned    count = configure_network_drivers(names, SLOTS);
    long        smb   = config_find_device(config, "SMB");
    bool        after = smb >= 0;

    for(unsigned k = 0; k < count; k++) after = after && config_find_device(config, names[k]) < smb;

    if(after) return;

    char line[300];

    // Taken out and added again, it goes at the end of the common part, after the drivers.
    snprintf(line, sizeof(line), "DEVICE=%s\\SMB.SYS", configure.directory);
    config_remove_device(config, "SMB");
    config_set_device(config, "SMB", line);
}

/** The Wi-Fi networks, when they changed, in the place of those of NET.CFG's section for every card. */
static void apply_wifi(void)
{
    if(!c.wifi_changed) return;

    config_text *text = configure_text(FILE_NETCFG);
    size_t       length, result_length;
    char        *before = config_text_write(text, &length);
    char        *after  = before ? wificfg_set_networks(before, length, c.wifi, c.wifi_count, &result_length) : NULL;
    config_text  edited;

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

static void apply(void)
{
    apply_cards();
    apply_wifi();
    apply_client();

    if(c.server == c.was_server) return;

    config_text *autoexec = configure_text(FILE_AUTOEXEC);

    if(c.server)
        config_set_command(autoexec, "SERVER", "SERVER /Q");
    else
    {
        long line;

        config_remove_command(autoexec, "SERVER");

        while((line = net_start_server(autoexec)) >= 0) config_text_remove(autoexec, (size_t)line, (size_t)line + 1);
    }
}

static const configure_page pages[] = {
    {          "Network card 1",    card_page_0,        has_card_0},
    {"Network card 1's address", address_page_0,           fixed_0},
    {          "Network card 2",    card_page_1,        has_card_1},
    {"Network card 2's address", address_page_1,           fixed_1},
    {          "Network card 3",    card_page_2,        has_card_2},
    {"Network card 3's address", address_page_2,           fixed_2},
    {          "Network card 4",    card_page_3,        has_card_3},
    {"Network card 4's address", address_page_3,           fixed_3},
    {          "Wi-Fi networks",      wifi_page,    configure_wifi},
    {          "Network client",    client_page, configure_network},
    {             "File server",    server_page, configure_network},
};

const configure_subject configure_network_subject = {"Network", read, apply, pages, sizeof(pages) / sizeof(pages[0])};
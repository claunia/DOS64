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
 * @file hardware.c
 * @brief CONFIGURE's Hardware category: the drivers of CONFIG.SYS, the ISA network cards' settings, TG3.SYS's /NOMSI.
 *
 * The drivers are those of \DOS64 that declare their hardware (D175), as INSTALLHW finds them through lib/hwmatch, each
 * checked when CONFIG.SYS loads it or when the machine has hardware it fits, the latter only once the Drivers page
 * has been seen, so that going through other categories adds no driver; USB devices' drivers are offered too, for
 * devices not plugged in yet. NE2000.SYS and WD8003.SYS can drive ISA cards, which nothing detects: their port,
 * IRQ and memory are asked for. TG3.SYS is asked whether its cards keep off MSI, its own /NOMSI. A driver with
 * settings to ask for needs its pages here (AGENTS.md).
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <hwmatch/hwmatch.h>

#include "configure.h"

#define DRIVERS (HW_DRIVERS + 1)

/** An ISA card's switches, and what else the driver's line has. */
typedef struct
{
    char port[8], irq[4], memory[8];
    char rest[128];
} isa_card;

static struct
{
    hw_catalog catalog;

    char     names[DRIVERS][13];  ///< As "NE2000.SYS".
    char     labels[DRIVERS][80];
    char    *items[DRIVERS];
    bool     checks[DRIVERS], was_checks[DRIVERS];
    bool     fits[DRIVERS];  ///< It fits hardware of the computer.
    bool     visited;        ///< The Drivers page was shown: the drivers that fit are checked then.
    unsigned count;

    isa_card ne2000, was_ne2000, wd8003, was_wd8003;

    unsigned tg3_no_msi, was_tg3_no_msi;  ///< TG3.SYS's interrupts: 0 MSI where the card has it, 1 /NOMSI.
    char     tg3_rest[128];               ///< What else TG3.SYS's line has.
} c;

/// DOS64's network card drivers, as NETDRIVERS lists them: the Time and Network categories need one. A Wi-Fi card is a
/// network card once it has joined a network, which NET.CFG's Protocol TCPIP sections configure too.
static const char *const network_drivers[] = {
    "3C905",  "ASIX",   "AX88179", "E1000",  "E1000E",  "EEPRO100", "IGB",     "IPHETH",  "IWX",
    "NE2000", "PCNET",  "RHINE",   "ROCKER", "RTL8125", "RTL8139",  "RTL8152", "RTL8168", "RTL8XXXU",
    "RTW88",  "SR9700", "TG3",     "TULIP",  "USBNET",  "VIRTIO",   "VMXNET3", "WD8003",  "XENNET"};

/// The Wi-Fi drivers among them: the Network category's Wi-Fi networks page needs one.
static const char *const wifi_drivers[] = {"IWX", "RTL8XXXU", "RTW88"};

/** The driver @p name, without its extension: its index in the list, or -1. */
static int find(const char *name)
{
    for(unsigned i = 0; i < c.count; i++)
    {
        size_t n = strlen(name);

        if(!dos64_strnicmp(c.names[i], name, n) && c.names[i][n] == '.') return (int)i;
    }

    return -1;
}

unsigned configure_network_drivers(const char **names, unsigned max)
{
    unsigned count = 0;

    for(size_t i = 0; i < sizeof(network_drivers) / sizeof(network_drivers[0]) && count < max; i++)
    {
        int d = find(network_drivers[i]);

        if(d >= 0 ? c.checks[d] : config_find_device(configure_original(FILE_CONFIG), network_drivers[i]) >= 0)
            names[count++] = network_drivers[i];
    }

    return count;
}

bool configure_sound(void)
{
    // DOS64's sound card drivers.
    static const char *const sound_drivers[] = {"AC97", "HDA"};

    for(size_t i = 0; i < sizeof(sound_drivers) / sizeof(sound_drivers[0]); i++)
    {
        int d = find(sound_drivers[i]);

        if(d >= 0 ? c.checks[d] : config_find_device(configure_original(FILE_CONFIG), sound_drivers[i]) >= 0)
            return true;
    }

    return false;
}

bool configure_wifi(void)
{
    for(size_t i = 0; i < sizeof(wifi_drivers) / sizeof(wifi_drivers[0]); i++)
    {
        int d = find(wifi_drivers[i]);

        if(d >= 0 ? c.checks[d] : config_find_device(configure_original(FILE_CONFIG), wifi_drivers[i]) >= 0)
            return true;
    }

    return false;
}

bool configure_network(void)
{
    const char *names[1];

    return configure_network_drivers(names, 1) > 0;
}

/** Whether @p token is the switch @p name, as /IO:, /IO= or -IO:: its value, or NULL. */
static const char *switch_value(const char *token, const char *name)
{
    size_t n = strlen(name);

    if((token[0] != '/' && token[0] != '-') || dos64_strnicmp(token + 1, name, n)) return NULL;

    return token[1 + n] == ':' || token[1 + n] == '=' ? token + 2 + n : NULL;
}

/** Splits the arguments of a driver's line into its first ISA card's switches and the rest. */
static void parse_card(const char *driver, isa_card *card)
{
    char arguments[256];
    int  in_card = 0;  ///< 0 before the first /IO:, 1 in its card, 2 after it.

    memset(card, 0, sizeof(*card));

    if(!config_device_arguments(configure_original(FILE_CONFIG), driver, arguments, sizeof(arguments))) return;

    for(char *token = strtok(arguments, " \t"); token; token = strtok(NULL, " \t"))
    {
        const char *value;

        if((value = switch_value(token, "IO")) && in_card < 2)
        {
            if(in_card == 1)
                in_card = 2;
            else
            {
                in_card = 1;
                snprintf(card->port, sizeof(card->port), "%s", value);
                continue;
            }
        }

        if(in_card == 1 && (value = switch_value(token, "IRQ")))
            snprintf(card->irq, sizeof(card->irq), "%s", value);
        else if(in_card == 1 && (value = switch_value(token, "MEM")))
            snprintf(card->memory, sizeof(card->memory), "%s", value);
        else
        {
            size_t used = strlen(card->rest);

            snprintf(card->rest + used, sizeof(card->rest) - used, "%s%s", used ? " " : "", token);
        }
    }
}

/** Reads TG3.SYS's line: whether it has /NOMSI, and what else it has. */
static void parse_tg3(void)
{
    char arguments[256];

    c.tg3_no_msi  = 0;
    c.tg3_rest[0] = '\0';

    if(!config_device_arguments(configure_original(FILE_CONFIG), "TG3", arguments, sizeof(arguments))) return;

    for(char *token = strtok(arguments, " \t"); token; token = strtok(NULL, " \t"))
    {
        size_t used = strlen(c.tg3_rest);

        if((token[0] == '/' || token[0] == '-') && !dos64_stricmp(token + 1, "NOMSI"))
            c.tg3_no_msi = 1;
        else
            snprintf(c.tg3_rest + used, sizeof(c.tg3_rest) - used, "%s%s", used ? " " : "", token);
    }
}

static void read(void)
{
    hw_catalog_read(&c.catalog, configure.directory);

    for(unsigned d = 0; d < c.catalog.driver_count; d++)
    {
        char hardware[72], name[13];
        bool fits = hw_catalog_fits(&c.catalog, d, hardware, sizeof(hardware));

        snprintf(c.names[c.count], sizeof(c.names[0]), "%s", c.catalog.drivers[d].name);
        snprintf(name, sizeof(name), "%.*s", (int)(strchr(c.names[c.count], '.') - c.names[c.count]), c.names[c.count]);

        bool loaded = config_find_device(configure_original(FILE_CONFIG), name) >= 0;

        if(!fits)
            snprintf(hardware, sizeof(hardware), "%s",
                     c.catalog.drivers[d].usb ? "its USB device is not plugged in now" : "no such hardware found");

        snprintf(c.labels[c.count], sizeof(c.labels[0]), "%-13s%s", c.names[c.count], hardware);
        c.was_checks[c.count] = c.checks[c.count] = loaded;
        c.fits[c.count]                           = fits;
        c.count++;
    }

    // WD8003.SYS drives ISA cards alone, so it declares no hardware.
    if(find("WD8003") < 0 && c.count < DRIVERS)
    {
        bool loaded = config_find_device(configure_original(FILE_CONFIG), "WD8003") >= 0;

        snprintf(c.names[c.count], sizeof(c.names[0]), "WD8003.SYS");
        snprintf(c.labels[c.count], sizeof(c.labels[0]), "%-13s%s", "WD8003.SYS", "an ISA card, by its port");
        c.was_checks[c.count] = c.checks[c.count] = loaded;
        c.count++;
    }

    for(unsigned i = 0; i < c.count; i++) c.items[i] = c.labels[i];

    parse_card("NE2000", &c.ne2000);
    parse_card("WD8003", &c.wd8003);
    c.was_ne2000 = c.ne2000;
    c.was_wd8003 = c.wd8003;
    parse_tg3();
    c.was_tg3_no_msi = c.tg3_no_msi;
}

static int drivers_page(bool first)
{
    // The drivers that fit are offered checked, but only added once the page has been seen.
    if(!c.visited)
        for(unsigned i = 0; i < c.count; i++) c.checks[i] |= c.fits[i];

    c.visited = true;

    return configure_check_list_page(
        "Drivers",
        "Drivers make DOS64 work with the computer's hardware: network cards, sound, and other devices. CONFIG.SYS "
        "loads them at start-up with DEVICE=. Checked are those it loads now, and those that fit hardware found in "
        "the computer; a USB device's driver can be checked before the device is plugged in. Space checks a driver "
        "or clears it; INSTALLHW does the same on its own.",
        "Drivers to load:", c.items, c.checks, c.count, first);
}

static bool chosen(const char *name)
{
    int d = find(name);

    return d >= 0 && c.checks[d];
}

static bool ne2000_chosen(void) { return chosen("NE2000"); }

static bool ne2000_isa(void) { return ne2000_chosen() && c.ne2000.port[0]; }

static bool wd8003_chosen(void) { return chosen("WD8003"); }

static bool tg3_chosen(void) { return chosen("TG3"); }

static bool hex_in(const char *value, unsigned long low, unsigned long high, unsigned long *out)
{
    char         *end;
    unsigned long v = strtoul(value, &end, 16);

    if(!*value || *end || v < low || v > high) return false;

    if(out) *out = v;

    return true;
}

static bool valid_port(const char *value, char *why, size_t size, bool required)
{
    if(!*value && !required) return true;

    if(hex_in(value, 0x100, 0x3E0, NULL)) return true;

    snprintf(why, size, "The port must be a hexadecimal number from 100 to 3E0%s.", required ? "" : ", or nothing");
    return false;
}

static bool valid_ne2000_port(const char *value, char *why, size_t size) { return valid_port(value, why, size, false); }

static bool valid_wd8003_port(const char *value, char *why, size_t size) { return valid_port(value, why, size, true); }

static bool valid_irq(const char *value, char *why, size_t size)
{
    char *end;
    long  irq = strtol(value, &end, 10);

    if(!*value || (!*end && irq >= 0 && irq <= 15)) return true;

    snprintf(why, size, "The IRQ must be a number from 0 to 15, or nothing for none.");
    return false;
}

static bool valid_memory(const char *value, char *why, size_t size)
{
    unsigned long address;

    if(!*value) return true;

    // A segment, as D000, or a physical address, as D0000.
    if(hex_in(value, 0, 0xFFFFF, &address))
    {
        if(address <= 0xFFFF) address <<= 4;

        if(address >= 0x80000 && address <= 0xFE000 && !(address & 0x1FFF)) return true;
    }

    snprintf(why, size, "The memory must be from 80000 to FE000, on an 8 KB boundary, as D000 or D0000.");
    return false;
}

static const char irq_explanation[] =
    "The IRQ the card is set to, by its jumpers or its setup program, from 0 to 15. With none, the driver looks at "
    "the card every millisecond, which works but costs time. An IRQ another device has is refused, and the card is "
    "left out.";

static int ne2000_port_page(bool first)
{
    return configure_field_page(
        "NE2000 ISA card",
        "NE2000.SYS finds NE2000 cards on PCI by itself. An ISA card cannot be found: looking for it could upset "
        "other ISA hardware, so its I/O port is given with /IO:, in hexadecimal, as the card's jumpers or its setup "
        "program set it: 300 is the usual one. Leave it empty for PCI cards alone.",
        "I/O port of the ISA card, from 100 to 3E0:", c.ne2000.port, sizeof(c.ne2000.port), valid_ne2000_port, first);
}

static int ne2000_irq_page(bool first)
{
    return configure_field_page("NE2000 ISA card's IRQ", irq_explanation, "IRQ, from 0 to 15:", c.ne2000.irq,
                                sizeof(c.ne2000.irq), valid_irq, first);
}

static int wd8003_port_page(bool first)
{
    return configure_field_page(
        "WD8003 ISA card",
        "WD8003.SYS drives Western Digital's and SMC's WD8003E, an ISA card, which nothing can find: its I/O port is "
        "given with /IO:, in hexadecimal, as the card's jumpers or its setup program set it, 280 or 300 often.",
        "I/O port of the card, from 100 to 3E0:", c.wd8003.port, sizeof(c.wd8003.port), valid_wd8003_port, first);
}

static int wd8003_irq_page(bool first)
{
    return configure_field_page("WD8003 ISA card's IRQ", irq_explanation, "IRQ, from 0 to 15:", c.wd8003.irq,
                                sizeof(c.wd8003.irq), valid_irq, first);
}

static int wd8003_memory_page(bool first)
{
    return configure_field_page(
        "WD8003 ISA card's memory",
        "The WD8003E shares 8 KB of its memory with the computer, where its jumpers or its setup program put it, as "
        "a segment (D000) or an address (D0000), from 80000 to FE000 on an 8 KB boundary. Empty is D0000, the "
        "driver's default.",
        "Shared memory:", c.wd8003.memory, sizeof(c.wd8003.memory), valid_memory, first);
}

static int tg3_page(bool first)
{
    static const char *const choices[] = {"MSI, where the card has it",
                                          "The card's interrupt line, without MSI (/NOMSI)"};

    return configure_choice_page(
        "TG3.SYS's interrupts",
        "Broadcom's BCM5700 to BCM5704 cards have MSI, a way of interrupting without an interrupt line, but do not "
        "always get it right: some lose interrupts with it, and the network then stalls. TG3.SYS uses MSI where the "
        "card has it, unless /NOMSI keeps its cards on their interrupt line. Choose the interrupt line if the card's "
        "network stalls.",
        "TG3.SYS's cards interrupt by:", choices, 2, &c.tg3_no_msi, first);
}

static bool same_card(const isa_card *a, const isa_card *b)
{ return !dos64_stricmp(a->port, b->port) && !strcmp(a->irq, b->irq) && !dos64_stricmp(a->memory, b->memory); }

/** The driver's line: the card's switches first, then what else the line had. */
static void card_line(const char *driver, const isa_card *card, char *line, size_t size)
{
    int n = snprintf(line, size, "DEVICE=%s\\%s.SYS", configure.directory, driver);

    if(card->port[0])
    {
        n += snprintf(line + n, size - (size_t)n, " /IO:%s", card->port);

        if(card->irq[0]) n += snprintf(line + n, size - (size_t)n, " /IRQ:%s", card->irq);

        if(card->memory[0]) n += snprintf(line + n, size - (size_t)n, " /MEM:%s", card->memory);
    }

    if(card->rest[0]) snprintf(line + n, size - (size_t)n, " %s", card->rest);
}

/** Every driver whose check changed loaded or taken out, and the ISA cards' lines when their settings changed. */
static void apply(void)
{
    config_text *config = configure_text(FILE_CONFIG);

    for(unsigned i = 0; i < c.count; i++)
    {
        char name[13], line[300];

        snprintf(name, sizeof(name), "%.*s", (int)(strchr(c.names[i], '.') - c.names[i]), c.names[i]);

        bool ne2000 = !strcmp(name, "NE2000"), wd8003 = !strcmp(name, "WD8003"), tg3 = !strcmp(name, "TG3");
        bool card_changed = (ne2000 && !same_card(&c.ne2000, &c.was_ne2000)) ||
                            (wd8003 && !same_card(&c.wd8003, &c.was_wd8003)) ||
                            (tg3 && c.tg3_no_msi != c.was_tg3_no_msi);

        if(!c.checks[i])
        {
            if(c.was_checks[i]) config_remove_device(config, name);

            continue;
        }

        if(c.was_checks[i] && !card_changed) continue;

        if(ne2000 || wd8003)
            card_line(name, ne2000 ? &c.ne2000 : &c.wd8003, line, sizeof(line));
        else if(tg3)
            snprintf(line, sizeof(line), "DEVICE=%s\\TG3.SYS%s%s%s", configure.directory, c.tg3_no_msi ? " /NOMSI" : "",
                     c.tg3_rest[0] ? " " : "", c.tg3_rest);
        else
            snprintf(line, sizeof(line), "DEVICE=%s\\%s", configure.directory, c.names[i]);

        config_set_device(config, name, line);
    }
}

static const configure_page pages[] = {
    {                 "Drivers",       drivers_page,          NULL},
    {         "NE2000 ISA card",   ne2000_port_page, ne2000_chosen},
    {   "NE2000 ISA card's IRQ",    ne2000_irq_page,    ne2000_isa},
    {         "WD8003 ISA card",   wd8003_port_page, wd8003_chosen},
    {   "WD8003 ISA card's IRQ",    wd8003_irq_page, wd8003_chosen},
    {"WD8003 ISA card's memory", wd8003_memory_page, wd8003_chosen},
    {    "TG3.SYS's interrupts",           tg3_page,    tg3_chosen},
};

const configure_subject configure_hardware = {"Hardware", read, apply, pages, sizeof(pages) / sizeof(pages[0])};
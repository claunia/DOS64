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
 * @file hardware.c
 * @brief CPANEL's Hardware category: CONFIG.SYS's DEVICE= drivers and the ISA network cards' settings (D409).
 *
 * The drivers are those of \DOS64 that declare their hardware (D175), read through lib/hwmatch as CONFIGURE does,
 * each checked when CONFIG.SYS loads it or when the machine has hardware it fits, the latter only once the Drivers
 * tab has been seen, so that going through other tabs adds no driver. Sapphire's lists have no check marks of their
 * own, so each line carries a "[X]" or "[ ]" mark and the Check/clear button flips the selected driver's. NE2000.SYS
 * and WD8003.SYS can drive ISA cards, which nothing detects: their port, IRQ and memory are asked for on their tabs,
 * shown only while the driver is checked. TG3.SYS is asked whether its cards keep off MSI, its own /NOMSI. OK
 * validates only what it writes, and the old CONFIG.SYS is kept as CONFIG.BAK.
 */

#include "hardware.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_hardware_state hardware_state;

/** The driver @p name, without its extension: its index in the list, or -1. */
static int find(const cp_hardware_state *state, const char *name)
{
    for(unsigned i = 0; i < state->count; i++)
    {
        size_t n = strlen(name);

        if(!dos64_strnicmp(state->names[i], name, n) && state->names[i][n] == '.') return (int)i;
    }

    return -1;
}

/** Whether @p token is the switch @p name, as /IO:, /IO= or -IO:: its value, or NULL. */
static const char *switch_value(const char *token, const char *name)
{
    size_t n = strlen(name);

    if((token[0] != '/' && token[0] != '-') || dos64_strnicmp(token + 1, name, n)) return NULL;

    return token[1 + n] == ':' || token[1 + n] == '=' ? token + 2 + n : NULL;
}

/** Splits the arguments of a driver's line into its first ISA card's switches and the rest. */
static void parse_card(const cp_hardware_state *state, const char *driver, cp_isa_card *card)
{
    char arguments[256];
    int  in_card = 0;  ///< 0 before the first /IO:, 1 in its card, 2 after it.

    memset(card, 0, sizeof(*card));

    if(!config_device_arguments(&state->config.original, driver, arguments, sizeof(arguments))) return;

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
static void parse_tg3(cp_hardware_state *state)
{
    char arguments[256];

    state->tg3_no_msi  = 0;
    state->tg3_rest[0] = '\0';

    if(!config_device_arguments(&state->config.original, "TG3", arguments, sizeof(arguments))) return;

    for(char *token = strtok(arguments, " \t"); token; token = strtok(NULL, " \t"))
    {
        size_t used = strlen(state->tg3_rest);

        if((token[0] == '/' || token[0] == '-') && !dos64_stricmp(token + 1, "NOMSI"))
            state->tg3_no_msi = 1;
        else
            snprintf(state->tg3_rest + used, sizeof(state->tg3_rest) - used, "%s%s", used ? " " : "", token);
    }
}

/** Fills one field from its card's value; the field takes at most @p max characters, as its value holds. */
static void fill_field(sap_field *field, const char *value, int max)
{
    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%s", value);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = max;
}

void cp_hardware_read_settings(cp_hardware_state *state)
{
    state->count    = 0;
    state->visited  = false;
    state->selected = -1;

    for(unsigned d = 0; d < state->catalog.driver_count && state->count < CP_HW_DRIVERS; d++)
    {
        char hardware[72];
        bool fits = hw_catalog_fits(&state->catalog, d, hardware, sizeof(hardware));

        snprintf(state->names[state->count], sizeof(state->names[0]), "%s", state->catalog.drivers[d].name);

        char name[13];

        snprintf(name, sizeof(name), "%.*s",
                 (int)(strchr(state->names[state->count], '.') - state->names[state->count]),
                 state->names[state->count]);

        bool loaded = config_find_device(&state->config.original, name) >= 0;

        if(!fits)
            snprintf(hardware, sizeof(hardware), "%s",
                     state->catalog.drivers[d].usb ? CP_STR(CP_STR_HW_USB_ABSENT) : CP_STR(CP_STR_HW_NO_HARDWARE));

        snprintf(state->labels[state->count], sizeof(state->labels[0]), "%-13s%s", state->names[state->count],
                 hardware);
        state->was_checks[state->count] = state->checks[state->count] = loaded;
        state->fits[state->count]                                     = fits;
        state->count++;
    }

    // WD8003.SYS drives ISA cards alone, so it declares no hardware.
    if(find(state, "WD8003") < 0 && state->count < CP_HW_DRIVERS)
    {
        bool loaded = config_find_device(&state->config.original, "WD8003") >= 0;

        snprintf(state->names[state->count], sizeof(state->names[0]), "WD8003.SYS");
        snprintf(state->labels[state->count], sizeof(state->labels[0]), "%-13s%s", "WD8003.SYS",
                 CP_STR(CP_STR_HW_WD8003_LABEL));
        state->was_checks[state->count] = state->checks[state->count] = loaded;
        state->fits[state->count]                                     = false;
        state->count++;
    }

    parse_card(state, "NE2000", &state->ne2000);
    parse_card(state, "WD8003", &state->wd8003);
    state->was_ne2000 = state->ne2000;
    state->was_wd8003 = state->wd8003;
    parse_tg3(state);
    state->was_tg3_no_msi = state->tg3_no_msi;

    fill_field(&state->fields[0], state->ne2000.port, (int)sizeof(state->ne2000.port) - 1);
    fill_field(&state->fields[1], state->ne2000.irq, (int)sizeof(state->ne2000.irq) - 1);
    fill_field(&state->fields[2], state->wd8003.port, (int)sizeof(state->wd8003.port) - 1);
    fill_field(&state->fields[3], state->wd8003.irq, (int)sizeof(state->wd8003.irq) - 1);
    fill_field(&state->fields[4], state->wd8003.memory, (int)sizeof(state->wd8003.memory) - 1);
}

bool cp_hardware_open_files(cp_hardware_state *state, const char *config, const char *config_backup,
                            const char *directory)
{
    cp_hardware_close(state);

    snprintf(state->directory, sizeof(state->directory), "%s", directory);
    return cp_settings_text_open(&state->config, config, config_backup);
}

void cp_hardware_close(cp_hardware_state *state)
{
    cp_settings_text_close(&state->config);
    memset(state, 0, sizeof(*state));
}

void cp_hardware_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char config[300], config_backup[300], directory[300];

    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    snprintf(directory, sizeof(directory), "%c:\\DOS64", boot);

    if(!cp_hardware_open_files(&hardware_state, config, config_backup, directory)) return;

    hw_catalog_read(&hardware_state.catalog, hardware_state.directory);
    cp_hardware_read_settings(&hardware_state);
}

static bool chosen(const cp_hardware_state *state, const char *name)
{
    int d = find(state, name);

    return d >= 0 && state->checks[d];
}

static int build_drivers(cp_hardware_state *state, sap_object *objs, int y)
{
    // The drivers that fit are offered checked, but only once the tab has been seen.
    if(!state->visited)
    {
        for(unsigned i = 0; i < state->count; i++) state->checks[i] |= state->fits[i];

        state->visited = true;
    }

    size_t used = 0;

    for(unsigned i = 0; i < state->count; i++)
    {
        int written =
            snprintf(state->list_text + used, sizeof(state->list_text) - used, "%s%s %s", used ? "\n" : "",
                     state->checks[i] ? CP_STR(CP_STR_HW_MARK_SET) : CP_STR(CP_STR_HW_MARK_CLEAR), state->labels[i]);

        if(written > 0 && (size_t)written < sizeof(state->list_text) - used) used += (size_t)written;
    }

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 220, 22, CP_STR(CP_STR_HW_DRIVERS_LABEL), 0, 0);
    cpanel_set_object(&objs[4], SAP_OBJ_BUTTON, 240, y + 64, CP_BUTTON_FIT(13), CP_BUTTON_H, CP_STR(CP_STR_HW_TOGGLE),
                      CP_CMD_BASE, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);

    state->list.selected = state->selected;
    state->list.top      = state->selected > 5 ? state->selected - 5 : 0;

    cpanel_set_object(&objs[5], SAP_OBJ_LIST, 0, y + 88, 440, 140, state->list_text, (uintptr_t)&state->list,
                      SAP_OBJ_FLAG_SELECTABLE);
    return 6;
}

/** A label and its field, one row of the ISA cards' tabs. */
static void build_row(sap_object *objs, int row, int y, int label_id, sap_field *field)
{
    cpanel_set_object(&objs[3 + row * 2], SAP_OBJ_TEXT, 0, y + 64 + row * 30, 240, 22, CP_STR(label_id), 0, 0);
    cpanel_set_object(&objs[4 + row * 2], SAP_OBJ_FIELD, 250, y + 64 + row * 30, 190, 22, NULL, (uintptr_t)field,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
}

int cp_hardware_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 9 || tab < CP_HW_TAB_DRIVERS || tab > CP_HW_TAB_TG3) return -1;

    cp_hardware_state *state = &hardware_state;

    static const int lines[4][3] = {
        {CP_STR_HW_DRIVERS_LINE1, CP_STR_HW_DRIVERS_LINE2, CP_STR_HW_DRIVERS_LINE3},
        { CP_STR_HW_NE2000_LINE1,  CP_STR_HW_NE2000_LINE2,  CP_STR_HW_NE2000_LINE3},
        { CP_STR_HW_WD8003_LINE1,  CP_STR_HW_WD8003_LINE2,  CP_STR_HW_WD8003_LINE3},
        {    CP_STR_HW_TG3_LINE1,     CP_STR_HW_TG3_LINE2,     CP_STR_HW_TG3_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    switch(tab)
    {
        case CP_HW_TAB_DRIVERS:
            return build_drivers(state, objs, y);

        case CP_HW_TAB_NE2000:
            if(!chosen(state, "NE2000"))
            {
                cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 460, 22, CP_STR(CP_STR_HW_NE2000_NOTE), 0, 0);
                return 4;
            }

            build_row(objs, 0, y, CP_STR_HW_NE2000_PORT_LABEL, &state->fields[0]);
            build_row(objs, 1, y, CP_STR_HW_IRQ_LABEL, &state->fields[1]);
            return 7;

        case CP_HW_TAB_WD8003:
            if(!chosen(state, "WD8003"))
            {
                cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 460, 22, CP_STR(CP_STR_HW_WD8003_NOTE), 0, 0);
                return 4;
            }

            build_row(objs, 0, y, CP_STR_HW_WD8003_PORT_LABEL, &state->fields[2]);
            build_row(objs, 1, y, CP_STR_HW_IRQ_LABEL, &state->fields[3]);
            build_row(objs, 2, y, CP_STR_HW_MEMORY_LABEL, &state->fields[4]);
            return 9;

        default:
            if(!chosen(state, "TG3"))
            {
                cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 460, 22, CP_STR(CP_STR_HW_TG3_NOTE), 0, 0);
                return 4;
            }

            cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_HW_TG3_LABEL), 0, 0);

            for(int i = 0; i < 2; i++)
            {
                static const int labels[] = {CP_STR_HW_TG3_MSI, CP_STR_HW_TG3_NOMSI};

                cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                                  SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

                if((unsigned)i == state->tg3_no_msi) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
            }

            return 6;
    }
}

/** Copies a host-edited field into its card's value, when the tab shows the field. */
static void sync_field(const sap_object *objs, int count, const sap_field *field, char *value, size_t value_size)
{
    for(int i = 0; i < count; i++)
        if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)field)
        {
            snprintf(value, value_size, "%s", field->text);
            return;
        }
}

void cp_hardware_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    cp_hardware_state *state = &hardware_state;

    switch(tab)
    {
        case CP_HW_TAB_DRIVERS:
            for(int i = 0; i < count; i++)
                if(objs[i].kind == SAP_OBJ_LIST && objs[i].value == (uintptr_t)&state->list)
                {
                    const sap_list *list = (const sap_list *)objs[i].value;

                    if(list->selected >= 0 && (unsigned)list->selected < state->count) state->selected = list->selected;

                    return;
                }

            return;

        case CP_HW_TAB_NE2000:
            sync_field(objs, count, &state->fields[0], state->ne2000.port, sizeof(state->ne2000.port));
            sync_field(objs, count, &state->fields[1], state->ne2000.irq, sizeof(state->ne2000.irq));
            return;

        case CP_HW_TAB_WD8003:
            sync_field(objs, count, &state->fields[2], state->wd8003.port, sizeof(state->wd8003.port));
            sync_field(objs, count, &state->fields[3], state->wd8003.irq, sizeof(state->wd8003.irq));
            sync_field(objs, count, &state->fields[4], state->wd8003.memory, sizeof(state->wd8003.memory));
            return;

        default:
            for(int i = 4; i < count; i++)
                if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                    state->tg3_no_msi = (unsigned)(i - 4);

            return;
    }
}

void cp_hardware_command(sap_handle *h, const cpanel_category *cat, int tab, int command)
{
    (void)h;
    (void)cat;

    cp_hardware_state *state = &hardware_state;

    if(command == CP_CMD_BASE && tab == CP_HW_TAB_DRIVERS && state->selected >= 0 &&
       (unsigned)state->selected < state->count)
        state->checks[state->selected] = !state->checks[state->selected];
}

static bool hex_in(const char *value, unsigned long low, unsigned long high, unsigned long *out)
{
    char         *end;
    unsigned long v = strtoul(value, &end, 16);

    if(!*value || *end || v < low || v > high) return false;

    if(out) *out = v;

    return true;
}

static bool valid_port(cp_hardware_state *state, const char *value, bool required)
{
    if(!*value && !required) return true;

    if(hex_in(value, 0x100, 0x3E0, NULL)) return true;

    snprintf(state->alert, sizeof(state->alert), "%s",
             CP_STR(required ? CP_STR_HW_PORT_REQUIRED : CP_STR_HW_PORT_OPTIONAL));
    return false;
}

static bool valid_irq(cp_hardware_state *state, const char *value)
{
    char *end;
    long  irq = strtol(value, &end, 10);

    if(!*value || (!*end && irq >= 0 && irq <= 15)) return true;

    snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_HW_IRQ_INVALID));
    return false;
}

static bool valid_memory(cp_hardware_state *state, const char *value)
{
    unsigned long address;

    if(!*value) return true;

    // A segment, as D000, or a physical address, as D0000.
    if(hex_in(value, 0, 0xFFFFF, &address))
    {
        if(address <= 0xFFFF) address <<= 4;

        if(address >= 0x80000 && address <= 0xFE000 && !(address & 0x1FFF)) return true;
    }

    snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_HW_MEMORY_INVALID));
    return false;
}

static bool same_card(const cp_isa_card *a, const cp_isa_card *b)
{ return !dos64_stricmp(a->port, b->port) && !strcmp(a->irq, b->irq) && !dos64_stricmp(a->memory, b->memory); }

/** The driver's line: the card's switches first, then what else the line had. */
static void card_line(const cp_hardware_state *state, const char *driver, const cp_isa_card *card, char *line,
                      size_t size)
{
    int n = snprintf(line, size, "DEVICE=%s\\%s.SYS", state->directory, driver);

    if(card->port[0])
    {
        n += snprintf(line + n, size - (size_t)n, " /IO:%s", card->port);

        if(card->irq[0]) n += snprintf(line + n, size - (size_t)n, " /IRQ:%s", card->irq);

        if(card->memory[0]) n += snprintf(line + n, size - (size_t)n, " /MEM:%s", card->memory);
    }

    if(card->rest[0]) snprintf(line + n, size - (size_t)n, " %s", card->rest);
}

static int fail(sap_handle *h, cp_hardware_state *state)
{
    sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
    state->alert[0] = 0;
    return 1;
}

int cp_hardware_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_hardware_state *state  = &hardware_state;
    config_text       *config = &state->config.text;

    int  ne = find(state, "NE2000"), wd = find(state, "WD8003");
    bool ne_chosen = ne >= 0 && state->checks[ne], wd_chosen = wd >= 0 && state->checks[wd];
    bool ne_changed = !same_card(&state->ne2000, &state->was_ne2000);
    bool wd_changed = !same_card(&state->wd8003, &state->was_wd8003);

    // Only what is written is validated: an unedited card's settings are not re-checked.
    if(ne_chosen && (!state->was_checks[ne] || ne_changed) &&
       (!valid_port(state, state->ne2000.port, false) || !valid_irq(state, state->ne2000.irq)))
        return fail(h, state);

    if(wd_chosen && (!state->was_checks[wd] || wd_changed) &&
       (!valid_port(state, state->wd8003.port, true) || !valid_irq(state, state->wd8003.irq) ||
        !valid_memory(state, state->wd8003.memory)))
        return fail(h, state);

    // Every driver whose check changed loaded or taken out, and the ISA cards' lines when their settings changed.
    for(unsigned i = 0; i < state->count; i++)
    {
        char name[13], line[300];

        snprintf(name, sizeof(name), "%.*s", (int)(strchr(state->names[i], '.') - state->names[i]), state->names[i]);

        bool ne2000 = !strcmp(name, "NE2000"), wd8003 = !strcmp(name, "WD8003"), tg3 = !strcmp(name, "TG3");
        bool card_changed =
            (ne2000 && ne_changed) || (wd8003 && wd_changed) || (tg3 && state->tg3_no_msi != state->was_tg3_no_msi);

        if(!state->checks[i])
        {
            if(state->was_checks[i]) config_remove_device(config, name);

            continue;
        }

        if(state->was_checks[i] && !card_changed) continue;

        if(ne2000 || wd8003)
            card_line(state, name, ne2000 ? &state->ne2000 : &state->wd8003, line, sizeof(line));
        else if(tg3)
            snprintf(line, sizeof(line), "DEVICE=%s\\TG3.SYS%s%s%s", state->directory,
                     state->tg3_no_msi ? " /NOMSI" : "", state->tg3_rest[0] ? " " : "", state->tg3_rest);
        else
            snprintf(line, sizeof(line), "DEVICE=%s\\%s", state->directory, state->names[i]);

        if(!config_set_device(config, name, line)) return -1;
    }

    if(!cp_settings_text_write(&state->config)) return -1;

    return 0;
}